#include <catch2/catch_get_random_seed.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>

#include "analyzer.hpp"
#include "chunk.hpp"
#include "codegen.hpp"
#include "constant_folding.hpp"
#include "exception.hpp"
#include "lexer.hpp"
#include "logger.hpp"
#include "opcode_spec.hpp"
#include "parser.hpp"
#include "source_manager.hpp"
#include "verifier.hpp"

namespace {

using Random = std::mt19937_64;

int draw_int(Random& rng, int lo, int hi) {
    return std::uniform_int_distribution<int>(lo, hi)(rng);
}

struct VerifierTempFile {
    std::filesystem::path path;

    explicit VerifierTempFile(const std::string& content) {
        static uint64_t counter = 0;
        const auto stamp =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
               ("tiny_vm_ver_" + std::to_string(stamp) + "_" +
                std::to_string(++counter) + ".meow");
        std::ofstream out(path, std::ios::binary);
        out << content;
    }

    ~VerifierTempFile() {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
};

Chunk compile_meow(const std::string& code, bool enable_opt = true) {
    VerifierTempFile file(code);
    Lexer            lexer;
    auto             tokens = lexer.load_file(file.path.string());
    SourceManager    sm(std::move(tokens));
    Logger           logger;
    Parser           parser(sm, logger);
    auto             unit = parser.parse_unit("verifier_test");
    Analyzer         analyzer(sm);
    analyzer.process_unit(&unit);
    if (enable_opt) {
        ConstantFoldingPass opt(sm);
        opt.run(unit);
    }
    CodeGen cg(sm, &analyzer.get_var_usage());
    return cg.gen(&unit);
}

}  // namespace

TEST_CASE("Verifier: OpcodeSpec table roundtrip and metadata invariants",
          "[verifier][opcode]") {
    for (const auto& spec : opcode::kOpcodeSpecs) {
        CHECK(opcode::opcode_to_str(spec.op) == spec.name);
        const auto parsed = opcode::str_to_opcode(spec.name);
        REQUIRE(parsed.has_value());
        CHECK(*parsed == spec.op);
    }
    CHECK_FALSE(opcode::str_to_opcode("NOT_AN_OPCODE").has_value());
    CHECK_FALSE(opcode::find_spec(static_cast<Opcode>(255)) != nullptr);
}

TEST_CASE("Verifier: structural, operand, jump and call boundary checks",
          "[verifier][errors]") {
    using namespace verifier;

    SECTION("Empty bytecode fails") {
        Chunk chunk;
        CHECK_FALSE(BytecodeVerifier::verify(chunk).ok());
        REQUIRE_THROWS_AS(BytecodeVerifier::verify_or_throw(chunk),
                          vm::verification_error);
    }

    SECTION("Unsupported opcode (LOAD) and invalid enum value fail") {
        Chunk c1;
        c1.byte_code.push_func("meow", 0);
        c1.byte_code.push_ins(Opcode::LOAD, 0);
        c1.byte_code.push_ins(Opcode::RET, 0, 1);
        CHECK_FALSE(BytecodeVerifier::verify(c1).ok());

        Chunk c2;
        c2.byte_code.push_func("meow", 0);
        c2.byte_code.push_ins(static_cast<Opcode>(250), 0);
        c2.byte_code.push_ins(Opcode::RET, 0, 1);
        CHECK_FALSE(BytecodeVerifier::verify(c2).ok());
    }

    SECTION("Register and global index out of bounds fail") {
        Chunk c_reg;
        c_reg.byte_code.push_func("meow", 0);
        c_reg.byte_code.push_ins(Opcode::LOAD_CONST, 32, 1);
        c_reg.byte_code.push_ins(Opcode::RET, 0, 1);
        CHECK_FALSE(BytecodeVerifier::verify(c_reg).ok());

        Chunk c_gl;
        c_gl.byte_code.push_func("meow", 0);
        c_gl.byte_code.push_ins(Opcode::LOAD_GL, 0, 0);
        c_gl.byte_code.push_ins(Opcode::RET, 0);
        CHECK_FALSE(BytecodeVerifier::verify(c_gl).ok());
    }

    SECTION("Cross-function jump is rejected") {
        Chunk chunk;
        chunk.byte_code.push_func("helper", 0);
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, 0, 1);
        chunk.byte_code.push_ins(Opcode::RET, 0);

        chunk.byte_code.push_func("meow", 0);
        chunk.byte_code.push_ins(Opcode::JMP, 0, 0, 1);  // lands inside helper
        chunk.byte_code.push_ins(Opcode::RET, 0, 1);

        const auto rep = BytecodeVerifier::verify(chunk);
        REQUIRE_FALSE(rep.ok());
        CHECK(rep.errors.front().message.find("cross-function") !=
              std::string::npos);
    }

    SECTION("CALL to mid-function instruction is rejected") {
        Chunk chunk;
        chunk.byte_code.push_func("helper", 0);
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, 0, 1);
        chunk.byte_code.push_ins(Opcode::RET, 0);

        chunk.byte_code.push_func("meow", 0);
        chunk.byte_code.push_ins(Opcode::CALL, 0, 1);  // pc 1 is not an entry
        chunk.byte_code.push_ins(Opcode::RET, 0);

        const auto rep = BytecodeVerifier::verify(chunk);
        REQUIRE_FALSE(rep.ok());
        CHECK(rep.errors.front().message.find("function entry") !=
              std::string::npos);
    }

    SECTION("Fallthrough past end of function without RET is rejected") {
        Chunk chunk;
        chunk.byte_code.push_func("meow", 0);
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, 0, 42);
        const auto rep = BytecodeVerifier::verify(chunk);
        REQUIRE_FALSE(rep.ok());
        CHECK(rep.errors.front().message.find("falls off") !=
              std::string::npos);
    }

    SECTION("Reachable HALT without RET is rejected") {
        Chunk chunk;
        chunk.byte_code.push_func("meow", 0);
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, 0, 7);
        chunk.byte_code.push_ins(Opcode::HALT);
        CHECK_FALSE(BytecodeVerifier::verify(chunk).ok());
    }
}

TEST_CASE("Verifier: CFG dataflow (arity, ARG balance, uninit regs, dead code)",
          "[verifier][dataflow]") {
    using namespace verifier;

    SECTION("Call arity mismatch is caught statically") {
        Chunk chunk;
        chunk.byte_code.push_func("add", 2);
        chunk.byte_code.push_ins(Opcode::ADD, 0, 0, 1);
        chunk.byte_code.push_ins(Opcode::RET, 0);

        chunk.byte_code.push_func("meow", 0);
        chunk.byte_code.push_ins(Opcode::ARG_CONST, 5);  // only 1 arg for arity 2
        chunk.byte_code.push_ins(Opcode::CALL, 0, 0);
        chunk.byte_code.push_ins(Opcode::RET, 0);

        const auto rep = BytecodeVerifier::verify(chunk);
        REQUIRE_FALSE(rep.ok());
        CHECK(rep.errors.front().message.find("arity") != std::string::npos);
    }

    SECTION("Inconsistent ARG count across CFG merge is caught") {
        Chunk chunk;
        chunk.byte_code.push_func("meow", 0);
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, 0, 1);
        chunk.byte_code.push_ins(Opcode::JMP_IF_FALSE, 0, 0, 3);
        chunk.byte_code.push_ins(Opcode::ARG_CONST, 9);
        chunk.byte_code.push_ins(Opcode::RET, 0);

        const auto rep = BytecodeVerifier::verify(chunk);
        REQUIRE_FALSE(rep.ok());
        CHECK(rep.errors.front().message.find("inconsistent") !=
              std::string::npos);
    }

    SECTION("PRINT without staged ARG and dangling ARG at RET fail") {
        Chunk c_print;
        c_print.byte_code.push_func("meow", 0);
        c_print.byte_code.push_ins(Opcode::PRINT);
        c_print.byte_code.push_ins(Opcode::RET, 0, 1);
        CHECK_FALSE(BytecodeVerifier::verify(c_print).ok());

        Chunk c_ret;
        c_ret.byte_code.push_func("meow", 0);
        c_ret.byte_code.push_ins(Opcode::LOAD_CONST, 0, 1);
        c_ret.byte_code.push_ins(Opcode::ARG, 0);
        c_ret.byte_code.push_ins(Opcode::RET, 0);
        CHECK_FALSE(BytecodeVerifier::verify(c_ret).ok());
    }

    SECTION("Read from uninitialized register (including partial branch init)") {
        Chunk c_direct;
        c_direct.byte_code.push_func("meow", 0);
        c_direct.byte_code.push_ins(Opcode::ADD, 0, 1, 2);
        c_direct.byte_code.push_ins(Opcode::RET, 0);
        const auto r1 = BytecodeVerifier::verify(c_direct);
        REQUIRE_FALSE(r1.ok());
        CHECK(r1.errors.front().message.find("uninitialized") !=
              std::string::npos);

        // r1 initialized only on one branch, read after merge
        Chunk c_branch;
        c_branch.byte_code.push_func("meow", 0);
        c_branch.byte_code.push_ins(Opcode::LOAD_CONST, 0, 1);
        c_branch.byte_code.push_ins(Opcode::JMP_IF_FALSE, 0, 0, 3);
        c_branch.byte_code.push_ins(Opcode::LOAD_CONST, 1, 42);
        c_branch.byte_code.push_ins(Opcode::RET, 1);
        const auto r2 = BytecodeVerifier::verify(c_branch);
        REQUIRE_FALSE(r2.ok());
        CHECK(r2.errors.front().message.find("uninitialized") !=
              std::string::npos);
    }

    SECTION("Unreachable instruction produces warning (or error in strict mode)") {
        Chunk chunk;
        chunk.byte_code.push_func("meow", 0);
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, 0, 5);
        chunk.byte_code.push_ins(Opcode::RET, 0);
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, 1, 99);  // dead
        chunk.byte_code.push_ins(Opcode::HALT);

        const auto rep_warn = BytecodeVerifier::verify(chunk);
        CHECK(rep_warn.ok());
        CHECK(rep_warn.warnings.size() == 1);

        VerifyOptions strict;
        strict.allow_unreachable = false;
        const auto rep_err = BytecodeVerifier::verify(chunk, strict);
        CHECK_FALSE(rep_err.ok());
    }
}

TEST_CASE("Verifier: randomized compiled .meow programs always pass cleanly",
          "[verifier][randomized][e2e]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 50; ++trial) {
        const int n = draw_int(rng, 1, 15);
        const int c = draw_int(rng, 1, 20);
        const std::string code =
            "const int G_STEP = " + std::to_string(c) + ";\n"
            "int g_sum = 0;\n"
            "int helper(int a, int b) {\n"
            "    int t = a + b;\n"
            "    if (t > 10) { g_sum = g_sum + t; }\n"
            "    return t;\n"
            "}\n"
            "int meow() {\n"
            "    int acc = 0;\n"
            "    for (int i = 0; i < " + std::to_string(n) + "; i = i + 1) {\n"
            "        acc = helper(acc, G_STEP);\n"
            "    }\n"
            "    int k = 3;\n"
            "    while (k > 0) {\n"
            "        acc = acc + 1;\n"
            "        k = k - 1;\n"
            "    }\n"
            "    meow$print(acc);\n"
            "    return acc + g_sum;\n"
            "}\n";

        for (bool opt : {false, true}) {
            auto       chunk = compile_meow(code, opt);
            const auto rep = verifier::BytecodeVerifier::verify(chunk);
            CAPTURE(seed, trial, opt, rep.format());
            CHECK(rep.ok());
            CHECK(rep.warnings.empty());
        }
    }
}

TEST_CASE("Verifier: randomized bytecode fuzzer catches injected faults",
          "[verifier][randomized][mutations]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 80; ++trial) {
        Chunk chunk;
        chunk.byte_code.push_func("fn", 1);
        chunk.byte_code.push_ins(Opcode::ADD, 0, 0, 0);
        chunk.byte_code.push_ins(Opcode::RET, 0);

        chunk.byte_code.push_func("meow", 0);
        const int fault = draw_int(rng, 0, 5);
        switch (fault) {
            case 0:  // bad register >= 32
                chunk.byte_code.push_ins(
                    Opcode::LOAD_CONST,
                    static_cast<uint8_t>(draw_int(rng, 32, 255)), 1);
                chunk.byte_code.push_ins(Opcode::RET, 0, 1);
                break;
            case 1:  // bad global index
                chunk.byte_code.push_ins(
                    Opcode::LOAD_GL, 0,
                    static_cast<uint8_t>(draw_int(rng, 0, 50)));
                chunk.byte_code.push_ins(Opcode::RET, 0);
                break;
            case 2:  // jump out of bounds
                chunk.byte_code.push_ins(Opcode::JMP, 0, 0, 200);
                chunk.byte_code.push_ins(Opcode::RET, 0, 1);
                break;
            case 3:  // cross-function jump into fn
                chunk.byte_code.push_ins(Opcode::JMP, 0, 0, 0);
                chunk.byte_code.push_ins(Opcode::RET, 0, 1);
                break;
            case 4:  // wrong call arity (0 or 2 args for 1-arg fn)
                if (trial % 2 == 0) {
                    chunk.byte_code.push_ins(Opcode::ARG_CONST, 1);
                    chunk.byte_code.push_ins(Opcode::ARG_CONST, 2);
                }
                chunk.byte_code.push_ins(Opcode::CALL, 0, 0);
                chunk.byte_code.push_ins(Opcode::RET, 0);
                break;
            default:  // uninitialized register read
                chunk.byte_code.push_ins(
                    Opcode::MOV, 0,
                    static_cast<uint8_t>(draw_int(rng, 1, 31)));
                chunk.byte_code.push_ins(Opcode::RET, 0);
                break;
        }

        CAPTURE(seed, trial, fault);
        CHECK_FALSE(verifier::BytecodeVerifier::verify(chunk).ok());
        REQUIRE_THROWS_AS(verifier::BytecodeVerifier::verify_or_throw(chunk),
                          vm::verification_error);
    }
}
