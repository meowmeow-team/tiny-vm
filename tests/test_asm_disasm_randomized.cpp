#include <catch2/catch_get_random_seed.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>

#include "analyzer.hpp"
#include "assembler.hpp"
#include "chunk.hpp"
#include "codegen.hpp"
#include "constant_folding.hpp"
#include "disassembler.hpp"
#include "exception.hpp"
#include "lexer.hpp"
#include "logger.hpp"
#include "parser.hpp"
#include "source_manager.hpp"
#include "verifier.hpp"
#include "vm.hpp"

namespace {

using Random = std::mt19937_64;

int draw_int(Random& rng, int lo, int hi) {
    return std::uniform_int_distribution<int>(lo, hi)(rng);
}

struct TempTextFile {
    std::filesystem::path path;

    TempTextFile(const std::string& ext, const std::string& content) {
        static uint64_t counter = 0;
        const auto stamp =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
               ("tiny_vm_asm_" + std::to_string(stamp) + "_" +
                std::to_string(++counter) + ext);
        std::ofstream out(path, std::ios::binary);
        out << content;
    }

    ~TempTextFile() {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
};

Chunk compile_meow(const std::string& code, bool enable_opt = true) {
    TempTextFile  file(".meow", code);
    Lexer         lexer;
    auto          tokens = lexer.load_file(file.path.string());
    SourceManager sm(std::move(tokens));
    Logger        logger;
    Parser        parser(sm, logger);
    auto          unit = parser.parse_unit("asm_test");
    Analyzer      analyzer(sm);
    analyzer.process_unit(&unit);
    if (enable_opt) {
        ConstantFoldingPass opt(sm);
        opt.run(unit);
    }
    CodeGen cg(sm, &analyzer.get_var_usage());
    return cg.gen(&unit);
}

int run_chunk_exit_code(Chunk chunk, std::string* log_out = nullptr) {
    VM                 vm(std::move(chunk));
    std::ostringstream oss;
    vm.enable_logging(&oss);
    vm.run();
    const std::string s = oss.str();
    if (log_out) *log_out = s;
    const std::string marker = "program ended with exit code: ";
    const auto        pos = s.rfind(marker);
    REQUIRE(pos != std::string::npos);
    return std::stoi(s.substr(pos + marker.size()));
}

void assert_chunks_equal(const Chunk& a, const Chunk& b) {
    REQUIRE(a.get_gl_size() == b.get_gl_size());
    for (size_t i = 0; i < a.get_gl_size(); ++i) {
        const auto va = a.get_gl(i);
        const auto vb = b.get_gl(i);
        REQUIRE(va.type() == vb.type());
        if (const auto* ia = std::any_cast<int>(&va)) {
            CHECK(*ia == std::any_cast<int>(vb));
        } else if (const auto* ca = std::any_cast<char>(&va)) {
            CHECK(*ca == std::any_cast<char>(vb));
        }
    }

    REQUIRE(a.byte_code.get_size() == b.byte_code.get_size());
    CHECK(a.byte_code.get_funcs() == b.byte_code.get_funcs());
    for (const auto& [addr, name] : a.byte_code.get_funcs()) {
        (void)name;
        CHECK(a.byte_code.get_func_arity(addr) ==
              b.byte_code.get_func_arity(addr));
    }
    for (size_t i = 0; i < a.byte_code.get_size(); ++i) {
        const auto ia = a.byte_code.get_ins(i);
        const auto ib = b.byte_code.get_ins(i);
        CHECK(ia.opcode == ib.opcode);
        CHECK(ia.rd == ib.rd);
        CHECK(ia.rs1 == ib.rs1);
        CHECK(ia.rs2 == ib.rs2);
    }
}

}  // namespace

TEST_CASE("Assembler: hand-written .masm with loops, forward calls and globals",
          "[asm][disasm][vm]") {
    using namespace assembler;

    const std::string masm = R"(
        ; Hand-written tiny-vm assembly (sum 1..10 + global + forward call)
        .global int acc = 5
        .global char tag = 'Z'

        .func meow 0
            LOAD_CONST r0, 1        // i = 1
            LOAD_CONST r1, 10       # limit = 10
            LOAD_CONST r2, 1        ; step = 1
        .loop:
            LE r3, r0, r1
            JMP_IF_FALSE r3, .done
            ARG r0
            CALL_DISCARD add_to_acc
            add r0, r0, r2          ; case-insensitive mnemonic
            JMP .loop
        .done:
            LOAD_GL r4, @acc
            ARG r4
            PRINT
            RET r4

        .func add_to_acc 1
            LOAD_GL r1, @acc
            ADD r1, r1, r0
            STORE_GL @acc, r1
            RET
    )";

    auto chunk = Assembler::assemble(masm);
    CHECK(verifier::BytecodeVerifier::verify(chunk).ok());

    std::string log;
    // 5 + (1 + 2 + ... + 10) = 5 + 55 = 60
    CHECK(run_chunk_exit_code(std::move(chunk), &log) == 60);
    CHECK(log.find("60\n") != std::string::npos);

    SECTION("assemble_file loads .masm from disk and rejects non-.masm") {
        TempTextFile f(".masm", masm);
        auto         from_file = Assembler::assemble_file(f.path.string());
        CHECK(run_chunk_exit_code(std::move(from_file)) == 60);

        TempTextFile bad(".txt", masm);
        REQUIRE_THROWS_AS(Assembler::assemble_file(bad.path.string()),
                          vm::io_error);
        REQUIRE_THROWS_AS(Assembler::assemble_file(""), vm::io_error);
    }
}

TEST_CASE("Disassembler + Assembler: exact lossless round-trip on randomized .meow",
          "[asm][disasm][randomized][e2e]") {
    using namespace assembler;
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 50; ++trial) {
        const int n = draw_int(rng, 1, 12);
        const int base = draw_int(rng, 1, 30);
        const int mult = draw_int(rng, 2, 5);

        const std::string meow_code =
            "const int G_MUL = " + std::to_string(mult) + ";\n"
            "int g_acc = " + std::to_string(base) + ";\n"
            "char g_ch = 'A';\n"
            "murrspace m {\n"
            "    int calc(int x) { return x * G_MUL + 1; }\n"
            "}\n"
            "void bump(int d) { g_acc = g_acc + d; }\n"
            "int meow() {\n"
            "    int s = 0;\n"
            "    for (int i = 1; i <= " + std::to_string(n) + "; i = i + 1) {\n"
            "        if (i > 2) { s = s + m$calc(i); }\n"
            "        bump(i);\n"
            "    }\n"
            "    int k = 2;\n"
            "    while (k > 0) {\n"
            "        s = s + k;\n"
            "        k = k - 1;\n"
            "    }\n"
            "    return forward_sum(s, g_acc);\n"
            "}\n"
            "int forward_sum(int a, int b) { return a + b; }\n";

        for (bool opt : {false, true}) {
            Chunk c1 = compile_meow(meow_code, opt);
            const std::string asm1 = Disassembler::disassemble(c1);
            const std::string asm1_pc =
                Disassembler::disassemble(c1, DisasmOptions{true});

            Chunk c2 = Assembler::assemble(asm1);
            Chunk c3 = Assembler::assemble(asm1_pc);

            CAPTURE(seed, trial, opt, asm1);
            assert_chunks_equal(c1, c2);
            assert_chunks_equal(c1, c3);
            CHECK(Disassembler::disassemble(c2) == asm1);
            CHECK(verifier::BytecodeVerifier::verify(c2).ok());

            const int exit1 = run_chunk_exit_code(std::move(c1));
            const int exit2 = run_chunk_exit_code(std::move(c2));
            CHECK(exit1 == exit2);
        }
    }
}

TEST_CASE("Assembler: rejects invalid directives, operands, labels and targets",
          "[asm][errors]") {
    using namespace assembler;

    const std::array<std::string, 12> bad_programs = {
        "ADD r0, r1, r2\n",                                      // outside .func
        ".L0:\n.func meow 0\nRET\n",                             // label outside .func
        ".func meow 0\nFOOBAR r0, r1\nRET\n",                    // unknown opcode
        ".func meow 0\nLOAD_CONST r32, 1\nRET\n",                // register >= 32
        ".func meow 0\nLOAD_CONST r0, 256\nRET\n",               // imm8 > 255
        ".func meow 0\nADD r0, r1\nRET\n",                       // too few operands
        ".func meow 0\nMOV r0, r1, r2\nRET\n",                   // too many operands
        ".func meow 0\nJMP .missing\nRET\n",                     // undefined label
        ".func meow 0\n.L0:\n.L0:\nRET\n",                      // duplicate label
        ".func meow 0\nCALL r0, ghost_fn\nRET r0\n",             // undefined func
        ".func meow 0\nLOAD_GL r0, @missing\nRET r0\n",          // undefined global
        ".global int x = 1\n.global int x = 2\n.func meow 0\nRET\n",  // dup global
    };

    for (const auto& src : bad_programs) {
        CAPTURE(src);
        REQUIRE_THROWS_AS(Assembler::assemble(src), vm::asm_error);
    }
}
