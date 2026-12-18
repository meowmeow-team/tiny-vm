#include <catch2/catch_get_random_seed.hpp>
#include <catch2/catch_test_macros.hpp>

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
#include "dead_code_elimination.hpp"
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

struct PolishTempFile {
    std::filesystem::path path;

    explicit PolishTempFile(const std::string& content) {
        static uint64_t counter = 0;
        const auto stamp =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
               ("tiny_vm_pol_" + std::to_string(stamp) + "_" +
                std::to_string(++counter) + ".meow");
        std::ofstream out(path, std::ios::binary);
        out << content;
    }

    ~PolishTempFile() {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
};

struct PipelineStats {
    int         exit_code = 0;
    size_t      ins_count = 0;
    size_t      folded = 0;
    size_t      eliminated = 0;
    std::string trace;
};

PipelineStats run_full(const std::string& code, bool enable_opt,
                       const std::string& stdin_data = "") {
    PolishTempFile file(code);
    Lexer          lexer;
    auto           tokens = lexer.load_file(file.path.string());
    SourceManager  sm(std::move(tokens));
    Logger         logger;
    Parser         parser(sm, logger);
    auto           unit = parser.parse_unit("polish_test");
    Analyzer       analyzer(sm);
    analyzer.process_unit(&unit);

    PipelineStats st;
    if (enable_opt) {
        ConstantFoldingPass cf(sm);
        cf.run(unit);
        st.folded = cf.get_folded_count();

        DeadCodeEliminationPass dce(sm);
        dce.run(unit);
        st.eliminated = dce.get_eliminated_count();
    }

    CodeGen cg(sm, &analyzer.get_var_usage());
    auto    chunk = cg.gen(&unit);
    st.ins_count = chunk.byte_code.get_size();

    REQUIRE(verifier::BytecodeVerifier::verify(chunk).ok());

    VM                 vm(std::move(chunk));
    std::ostringstream oss;
    std::istringstream iss(stdin_data);
    vm.enable_logging(&oss);
    if (!stdin_data.empty()) {
        vm.set_input(&iss);
    }
    vm.run();

    st.trace = oss.str();
    const std::string marker = "program ended with exit code: ";
    const auto        pos = st.trace.rfind(marker);
    REQUIRE(pos != std::string::npos);
    st.exit_code = std::stoi(st.trace.substr(pos + marker.size()));
    return st;
}

void analyze_only(const std::string& code) {
    PolishTempFile file(code);
    Lexer          lexer;
    auto           tokens = lexer.load_file(file.path.string());
    SourceManager  sm(std::move(tokens));
    Logger         logger;
    Parser         parser(sm, logger);
    auto           unit = parser.parse_unit("analyze_test");
    Analyzer       analyzer(sm);
    analyzer.process_unit(&unit);
}

}  // namespace

TEST_CASE("IO: meow$putc overwrites local, parameter and global variables accurately",
          "[io][putc][vm][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    SECTION("Dimon's mur$cat(a, b) with meow$print(a) + meow$putc(a) works") {
        for (int trial = 0; trial < 30; ++trial) {
            const int typed = draw_int(rng, -500, 500);
            const std::string code = R"(
                murrspace mur {
                    int cat(int a, int b) {
                        meow$print(a);
                        meow$putc(a);
                        int c = a + b;
                        return c;
                    }
                }
                int meow() {
                    int a = 10;
                    int b = 20;
                    b = mur$cat(a, b);
                    return b;
                }
            )";
            const auto st = run_full(code, true, std::to_string(typed));
            CAPTURE(seed, trial, typed);
            CHECK(st.exit_code == typed + 20);
            CHECK(st.trace.find("10\n") != std::string::npos);
            CHECK(st.trace.find("executing INPUT: r0 <- " +
                                std::to_string(typed)) != std::string::npos);
        }
    }

    SECTION("meow$putc writes into global variable and preserves caller regs") {
        const std::string code = R"(
            int g_val = 5;
            int meow() {
                int keep = 100;
                meow$putc(g_val);
                return g_val + keep;
            }
        )";
        const auto st = run_full(code, true, "77");
        CHECK(st.exit_code == 177);
        CHECK(st.trace.find("executing STORE_GL:") != std::string::npos);
    }

    SECTION("meow$putc rejects literals, expressions and const variables") {
        REQUIRE_THROWS_AS(analyze_only("int meow() { meow$putc(10); return 0; }"),
                          vm::semantic_error);
        REQUIRE_THROWS_AS(
            analyze_only("int meow() { int a = 1; meow$putc(a + 1); return a; }"),
            vm::semantic_error);
        REQUIRE_THROWS_AS(
            analyze_only("int meow() { const int c = 5; meow$putc(c); return c; }"),
            vm::semantic_error);
        REQUIRE_THROWS_AS(
            analyze_only("const int G = 5; int meow() { meow$putc(G); return G; }"),
            vm::semantic_error);
    }
}

TEST_CASE("IO: meow$input works in expressions, loops, standalone and .masm",
          "[io][input][vm][asm][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    SECTION("Randomized multi-value input sum in loop") {
        for (int trial = 0; trial < 30; ++trial) {
            const int   count = draw_int(rng, 1, 8);
            int         expected = 0;
            std::string input_str = std::to_string(count) + "\n";
            for (int i = 0; i < count; ++i) {
                const int v = draw_int(rng, -500, 500);
                expected += v;
                input_str += std::to_string(v) + " ";
            }

            const std::string code = R"(
                int meow() {
                    int n = meow$input();
                    int sum = 0;
                    for (int i = 0; i < n; i = i + 1) {
                        int x = meow$input();
                        sum = sum + x;
                    }
                    meow$print(sum);
                    return sum;
                }
            )";

            const auto st = run_full(code, true, input_str);
            CAPTURE(seed, trial, input_str, expected);
            CHECK(st.exit_code == expected);
            CHECK(st.trace.find("executing INPUT:") != std::string::npos);
            CHECK(st.trace.find(std::to_string(expected) + "\n") !=
                  std::string::npos);
        }
    }

    SECTION("Standalone meow$input() consumes stream and is NOT dropped by DCE") {
        const std::string code = R"(
            int meow() {
                meow$input();
                int unused = meow$input();
                int third = meow$input();
                return third;
            }
        )";
        const auto st = run_full(code, true, "11 22 33");
        CHECK(st.exit_code == 33);
    }

    SECTION("Disassembler + Assembler round-trip for INPUT") {
        const std::string masm = R"(
            .func meow 0
                INPUT r0
                LOAD_CONST r1, 10
                ADD r0, r0, r1
                RET r0
        )";
        auto              chunk = assembler::Assembler::assemble(masm);
        const std::string dis = assembler::Disassembler::disassemble(chunk);
        auto              chunk2 = assembler::Assembler::assemble(dis);
        CHECK(verifier::BytecodeVerifier::verify(chunk2).ok());

        VM                 vm(std::move(chunk2));
        std::istringstream iss("32");
        std::ostringstream oss;
        vm.set_input(&iss);
        vm.enable_logging(&oss);
        vm.run();
        CHECK(oss.str().find("exit code: 42") != std::string::npos);
    }

    SECTION("EOF or non-integer input throws vms_error; nullptr guard works") {
        VM vm;
        REQUIRE_THROWS_AS(vm.set_input(nullptr), vm::vms_error);

        auto chunk = assembler::Assembler::assemble(
            ".func meow 0\nINPUT r0\nRET r0\n");
        vm.load(std::move(chunk));
        std::istringstream bad_in("not_a_number");
        vm.set_input(&bad_in);
        REQUIRE_THROWS_AS(vm.run(), vm::vms_error);
    }
}

TEST_CASE("Optimizer: algebraic simplifications and DeadCodeEliminationPass",
          "[optimizer][dce][algebraic][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    SECTION("Algebraic identities simplify runtime expressions and cut bytecode") {
        for (int trial = 0; trial < 30; ++trial) {
            const int x = draw_int(rng, 1, 100);
            const std::string code =
                "int calc(int x) {\n"
                "    int a = x + 0;\n"
                "    int b = 0 + a;\n"
                "    int c = b - 0;\n"
                "    int d = c * 1;\n"
                "    int e = 1 * d;\n"
                "    int f = e / 1;\n"
                "    int g = f | 0;\n"
                "    int h = g ^ 0;\n"
                "    int z1 = h * 0;\n"
                "    int z2 = h & 0;\n"
                "    int z3 = h && 0;\n"
                "    int one = h || 1;\n"
                "    return h + z1 + z2 + z3 + one;\n"
                "}\n"
                "int meow() { return calc(" +
                std::to_string(x) + "); }\n";

            const auto no_opt = run_full(code, false);
            const auto opt = run_full(code, true);
            CHECK(opt.exit_code == x + 1);
            CHECK(opt.exit_code == no_opt.exit_code);
            CHECK(opt.folded >= 12);
            CHECK(opt.ins_count < no_opt.ins_count);
        }
    }

    SECTION("DCE removes chained dead locals, dead consts, if(0), while(0) and post-return code") {
        const std::string code = R"(
            int meow() {
                const int UNUSED_C = 10 + 20;
                int dead1 = 5;
                int dead2 = dead1 * 3 + UNUSED_C;
                dead1 = 99;
                if (0) {
                    int never = 123;
                    meow$print(never);
                }
                while (1 == 2) {
                    meow$print(777);
                }
                int live = 42;
                return live;
                int unreachable = 100;
                meow$print(unreachable);
            }
        )";
        const auto no_opt = run_full(code, false);
        const auto opt = run_full(code, true);
        CHECK(opt.exit_code == 42);
        CHECK(opt.exit_code == no_opt.exit_code);
        CHECK(opt.eliminated >= 7);
        CHECK(opt.ins_count <= 4);
    }

    SECTION("Side effects (globals, calls, div-by-zero) are preserved under DCE and algebraic opt") {
        const std::string side_code = R"(
            int g = 0;
            int bump() {
                g = g + 7;
                return g;
            }
            int meow() {
                int z = 0 * bump();
                int unused_call = bump();
                return g + z;
            }
        )";
        const auto opt = run_full(side_code, true);
        CHECK(opt.exit_code == 14);

        const std::string div_zero_unused = R"(
            int meow() {
                int trap = 10 / 0;
                return 1;
            }
        )";
        REQUIRE_THROWS_AS(run_full(div_zero_unused, true), vm::vms_error);
    }
}

TEST_CASE("Trace: VM execution trace logs jumps, globals, comparisons and bitwise",
          "[vm][trace]") {
    const std::string code = R"(
        int g = 5;
        int meow() {
            int a = g;
            int b = a & 3;
            if (b < 10) {
                g = b + 1;
            }
            return g;
        }
    )";
    const auto st = run_full(code, false);
    CHECK(st.exit_code == 2);
    CHECK(st.trace.find("executing LOAD_GL:") != std::string::npos);
    CHECK(st.trace.find("executing BIT_AND:") != std::string::npos);
    CHECK(st.trace.find("executing LT:") != std::string::npos);
    CHECK(st.trace.find("executing JMP_IF_FALSE") != std::string::npos);
    CHECK(st.trace.find("executing STORE_GL:") != std::string::npos);
    CHECK(st.trace.find("executing MAIN RET (2)") != std::string::npos);
}
