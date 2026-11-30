#include <catch2/catch_get_random_seed.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "analyzer.hpp"
#include "ast.hpp"
#include "chunk.hpp"
#include "codegen.hpp"
#include "exception.hpp"
#include "lexer.hpp"
#include "logger.hpp"
#include "parser.hpp"
#include "source_manager.hpp"
#include "vm.hpp"

namespace {

using Random = std::mt19937_64;

int draw_int(Random& rng, int lo, int hi) {
    return std::uniform_int_distribution<int>(lo, hi)(rng);
}

struct TempMeowFile {
    std::filesystem::path path;

    explicit TempMeowFile(const std::string& content) {
        static uint64_t counter = 0;
        const auto stamp =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
               ("tiny_vm_run_" + std::to_string(stamp) + "_" +
                std::to_string(++counter) + ".meow");
        std::ofstream out(path, std::ios::binary);
        if (!out) throw std::runtime_error("Cannot create .meow file");
        out << content;
    }

    ~TempMeowFile() {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
};

std::string random_name(Random& rng, const std::string& prefix, int id) {
    std::string s = prefix;
    for (int i = 0; i < 4; ++i) {
        s.push_back(static_cast<char>('a' + draw_int(rng, 0, 25)));
    }
    return s + std::to_string(id);
}

int parse_exit_code(const std::string& log_output) {
    const std::string marker = "program ended with exit code: ";
    const auto        pos = log_output.rfind(marker);
    REQUIRE(pos != std::string::npos);
    const auto start = pos + marker.size();
    const auto end = log_output.find('\n', start);
    const auto num_str = log_output.substr(start, end - start);
    return std::stoi(num_str);
}

int run_chunk_and_get_exit_code(Chunk chunk) {
    VM                 vm(std::move(chunk));
    std::ostringstream log_stream;
    vm.enable_logging(&log_stream);
    vm.run();
    return parse_exit_code(log_stream.str());
}

int run_meow_source(const std::string& code) {
    TempMeowFile  file(code);
    Lexer         lexer;
    auto          tokens = lexer.load_file(file.path.string());
    SourceManager sm(std::move(tokens));
    Logger        logger;
    Parser        parser(sm, logger);
    auto          unit = parser.parse_unit("e2e_test");
    Analyzer      analyzer(sm);
    analyzer.process_unit(&unit);
    CodeGen codegen(sm);
    auto    chunk = codegen.gen(&unit);
    return run_chunk_and_get_exit_code(std::move(chunk));
}

void parse_and_analyze_meow(const std::string& code) {
    TempMeowFile  file(code);
    Lexer         lexer;
    auto          tokens = lexer.load_file(file.path.string());
    SourceManager sm(std::move(tokens));
    Logger        logger;
    Parser        parser(sm, logger);
    auto          unit = parser.parse_unit("ret_test");
    Analyzer      analyzer(sm);
    analyzer.process_unit(&unit);
}

}  // namespace

// ==================== ТЕСТЫ RETURN (PARSER + ANALYZER) ====================

TEST_CASE("Return: randomized valid literal and variable returns",
          "[return][parser][semantic][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 100; ++trial) {
        const auto var = random_name(rng, "r", trial);
        const int  val = draw_int(rng, 0, 10000);
        const bool ret_lit = (trial % 2 == 0);

        const std::string code =
            ret_lit ? ("int meow() { int " + var + " = " + std::to_string(val) +
                       "; return " + std::to_string(val) + "; }")
                    : ("int meow() { int " + var + " = " + std::to_string(val) +
                       "; return " + var + "; }");

        CAPTURE(seed, trial, code);
        REQUIRE_NOTHROW(parse_and_analyze_meow(code));
    }

    SECTION("Char function returning char parameter is valid") {
        REQUIRE_NOTHROW(
            parse_and_analyze_meow("char getc(char ch) { return ch; }"));
    }
}

TEST_CASE("Return: malformed syntax is rejected by Parser",
          "[return][parser][errors]") {
    SECTION("Missing semicolon after return literal") {
        REQUIRE_THROWS_AS(parse_and_analyze_meow("int meow() { return 5 }"),
                          vm::syntax_error);
    }
    SECTION("Empty return statement") {
        REQUIRE_THROWS_AS(parse_and_analyze_meow("int meow() { return ; }"),
                          vm::syntax_error);
    }
    SECTION("Invalid token after return") {
        REQUIRE_THROWS_AS(parse_and_analyze_meow("int meow() { return + ; }"),
                          vm::syntax_error);
    }
}

TEST_CASE("Return: randomized semantic type and scope errors",
          "[return][semantic][errors][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 80; ++trial) {
        const int  val = draw_int(rng, 0, 255);
        const auto missing = random_name(rng, "ghost", trial);
        const auto ch_name = random_name(rng, "ch", trial);
        const auto i_name = random_name(rng, "iv", trial);

        std::string bad_code;
        switch (trial % 4) {
            case 0:  // int literal in void func
                bad_code =
                    "void meow() { return " + std::to_string(val) + "; }";
                break;
            case 1:  // int literal in char func
                bad_code =
                    "char meow() { return " + std::to_string(val) + "; }";
                break;
            case 2:  // char variable in int func
                bad_code = "int meow(char " + ch_name + ") { return " +
                           ch_name + "; }";
                break;
            default:  // undeclared variable in return
                bad_code = "int meow() { int " + i_name + " = 1; return " +
                           missing + "; }";
                break;
        }

        CAPTURE(seed, trial, bad_code);
        REQUIRE_THROWS_AS(parse_and_analyze_meow(bad_code), vm::semantic_error);
    }

    SECTION("Return outside function in manual AST throws semantic_error") {
        SourceManager sm({{TokenType::KEYWORD_RET, {0, 1, 1}, "return"}});
        Analyzer      analyzer(sm);
        AST::UnitDecl unit;
        unit.kids.push_back(std::make_unique<AST::RetStmt>());
        REQUIRE_THROWS_AS(analyzer.process_unit(&unit), vm::semantic_error);
    }
}

// ==================== МОДУЛЬНЫЕ ТЕСТЫ VM ====================

TEST_CASE("VM: logging enable/disable and nullptr guard", "[vm][logging]") {
    VM vm;
    REQUIRE_THROWS_AS(vm.enable_logging(nullptr), vm::vms_error);

    Chunk chunk;
    chunk.byte_code.push_func("meow");
    chunk.byte_code.push_ins(Opcode::LOAD_CONST, 0, 42);
    chunk.byte_code.push_ins(Opcode::RET, 0);
    chunk.byte_code.push_ins(Opcode::HALT);

    vm.load(std::move(chunk));
    std::ostringstream oss;
    vm.enable_logging(&oss);
    vm.disable_logging();
    REQUIRE_NOTHROW(vm.run());
    CHECK(oss.str().empty());
}

TEST_CASE("VM: randomized LOAD_CONST and MOV register chains",
          "[vm][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 150; ++trial) {
        Chunk                   chunk;
        std::array<int32_t, 32> model_regs{};
        chunk.byte_code.push_func("meow");

        const int steps = draw_int(rng, 5, 40);
        for (int s = 0; s < steps; ++s) {
            const auto rd = static_cast<uint8_t>(draw_int(rng, 0, 31));
            if (draw_int(rng, 0, 1) == 0) {
                const auto imm = static_cast<uint8_t>(draw_int(rng, 0, 255));
                chunk.byte_code.push_ins(Opcode::LOAD_CONST, rd, imm);
                model_regs[rd] = imm;
            } else {
                const auto rs1 = static_cast<uint8_t>(draw_int(rng, 0, 31));
                chunk.byte_code.push_ins(Opcode::MOV, rd, rs1);
                model_regs[rd] = model_regs[rs1];
            }
        }

        const auto ret_reg = static_cast<uint8_t>(draw_int(rng, 0, 31));
        chunk.byte_code.push_ins(Opcode::RET, ret_reg);
        chunk.byte_code.push_ins(Opcode::HALT);

        CAPTURE(seed, trial, static_cast<int>(ret_reg), model_regs[ret_reg]);
        CHECK(run_chunk_and_get_exit_code(std::move(chunk)) ==
              model_regs[ret_reg]);
    }
}

TEST_CASE("VM: randomized arithmetic (ADD, SUB, MUL, DIV)",
          "[vm][arithmetic][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 200; ++trial) {
        Chunk                   chunk;
        std::array<int32_t, 32> regs{};
        chunk.byte_code.push_func("meow");

        // Инициализируем 4 случайных регистра ненулевыми значениями
        for (uint8_t r = 0; r < 4; ++r) {
            const auto val = static_cast<uint8_t>(draw_int(rng, 1, 200));
            chunk.byte_code.push_ins(Opcode::LOAD_CONST, r, val);
            regs[r] = val;
        }

        const auto op_choice = draw_int(rng, 0, 3);
        const auto rd = static_cast<uint8_t>(draw_int(rng, 4, 31));
        const auto rs1 = static_cast<uint8_t>(draw_int(rng, 0, 3));
        const auto rs2 = static_cast<uint8_t>(draw_int(rng, 0, 3));

        int32_t expected = 0;
        switch (op_choice) {
            case 0:
                chunk.byte_code.push_ins(Opcode::ADD, rd, rs1, rs2);
                expected = regs[rs1] + regs[rs2];
                break;
            case 1:
                chunk.byte_code.push_ins(Opcode::SUB, rd, rs1, rs2);
                expected = regs[rs1] - regs[rs2];
                break;
            case 2:
                chunk.byte_code.push_ins(Opcode::MUL, rd, rs1, rs2);
                expected = regs[rs1] * regs[rs2];
                break;
            default:
                chunk.byte_code.push_ins(Opcode::DIV, rd, rs1, rs2);
                expected = regs[rs1] / regs[rs2];
                break;
        }

        chunk.byte_code.push_ins(Opcode::RET, rd);
        chunk.byte_code.push_ins(Opcode::HALT);

        CAPTURE(seed, trial, op_choice, regs[rs1], regs[rs2], expected);
        CHECK(run_chunk_and_get_exit_code(std::move(chunk)) == expected);
    }
}

TEST_CASE("VM: error handling (division by zero, missing entry point, no RET)",
          "[vm][errors]") {
    SECTION("Division by zero throws vms_error") {
        Chunk chunk;
        chunk.byte_code.push_func("meow");
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, 0, 100);
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, 1, 0);
        chunk.byte_code.push_ins(Opcode::DIV, 2, 0, 1);
        chunk.byte_code.push_ins(Opcode::RET, 2);
        chunk.byte_code.push_ins(Opcode::HALT);

        VM vm(std::move(chunk));
        REQUIRE_THROWS_AS(vm.run(), vm::vms_error);
    }

    SECTION("Missing meow entry point throws vms_error") {
        Chunk chunk;
        chunk.byte_code.push_func("not_meow");
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, 0, 5);
        chunk.byte_code.push_ins(Opcode::RET, 0);
        chunk.byte_code.push_ins(Opcode::HALT);

        VM vm(std::move(chunk));
        REQUIRE_THROWS_AS(vm.run(), vm::vms_error);
    }

    SECTION("Entry point terminating with HALT without RET throws vms_error") {
        Chunk chunk;
        chunk.byte_code.push_func("meow");
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, 0, 77);
        chunk.byte_code.push_ins(Opcode::HALT);

        VM vm(std::move(chunk));
        REQUIRE_THROWS_AS(vm.run(), vm::vms_error);
    }

    SECTION("Crawling skips functions defined before meow") {
        Chunk chunk;
        chunk.byte_code.push_func("decoy");
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, 0, 10);
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, 1, 0);
        chunk.byte_code.push_ins(Opcode::DIV, 2, 0, 1);  // упало бы, если выполнить
        chunk.byte_code.push_ins(Opcode::RET, 2);

        chunk.byte_code.push_func("meow");
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, 5, 123);
        chunk.byte_code.push_ins(Opcode::RET, 5);
        chunk.byte_code.push_ins(Opcode::HALT);

        CHECK(run_chunk_and_get_exit_code(std::move(chunk)) == 123);
    }
    SECTION("Register index out of bounds throws vms_error") {
        Chunk chunk;
        chunk.byte_code.push_func("meow");
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, 32, 1);
        chunk.byte_code.push_ins(Opcode::RET, 0);

        VM vm(std::move(chunk));
        REQUIRE_THROWS_AS(vm.run(), vm::vms_error);
    }

    SECTION("Unsupported opcode throws vms_error") {
        Chunk chunk;
        chunk.byte_code.push_func("meow");
        chunk.byte_code.push_ins(Opcode::JMP, 0);
        chunk.byte_code.push_ins(Opcode::RET, 0);

        VM vm(std::move(chunk));
        REQUIRE_THROWS_AS(vm.run(), vm::vms_error);
    }
}

// ==================== END-TO-END: .MEOW -> VM ====================

TEST_CASE("E2E: randomized .meow programs execute in VM with expected exit code",
          "[e2e][vm][codegen][return][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 100; ++trial) {
        std::string code;

        // 0..3 вспомогательные функции до meow (проверка crawling)
        const int helpers_before = draw_int(rng, 0, 3);
        for (int h = 0; h < helpers_before; ++h) {
            code += "int " + random_name(rng, "pre", h) + "() {\n"
                    "    int tmp = " + std::to_string(draw_int(rng, 0, 255)) +
                    ";\n    return tmp;\n}\n";
        }

        // Точка входа meow
        code += "int meow() {\n";
        const int                var_count = draw_int(rng, 1, 25);
        std::vector<std::string> vars;
        std::vector<int>         vals;

        for (int v = 0; v < var_count; ++v) {
            vars.push_back(random_name(rng, "x", v));
            vals.push_back(draw_int(rng, 0, 255));
            code += "    int " + vars.back() + " = " +
                    std::to_string(vals.back()) + ";\n";
        }

        // Несколько случайных переприсваиваний
        const int updates = draw_int(rng, 0, 10);
        for (int u = 0; u < updates; ++u) {
            const int idx = draw_int(rng, 0, var_count - 1);
            const int nv = draw_int(rng, 0, 255);
            vals[idx] = nv;
            code += "    " + vars[idx] + " = " + std::to_string(nv) + ";\n";
        }

        int expected_exit = 0;
        if (draw_int(rng, 0, 3) == 0) {
            expected_exit = draw_int(rng, 0, 255);
            code += "    return " + std::to_string(expected_exit) + ";\n";
        } else {
            const int pick = draw_int(rng, 0, var_count - 1);
            expected_exit = vals[pick];
            code += "    return " + vars[pick] + ";\n";
        }
        code += "}\n";

        // 0..2 функции после meow
        const int helpers_after = draw_int(rng, 0, 2);
        for (int h = 0; h < helpers_after; ++h) {
            code += "void " + random_name(rng, "post", h) +
                    "() { int z = 99; }\n";
        }

        CAPTURE(seed, trial, code, expected_exit);
        CHECK(run_meow_source(code) == expected_exit);
    }
}

TEST_CASE("VM: randomized comparisons and logical ops (EQ..OR)",
          "[vm][comparisons][logic][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    const std::array<Opcode, 8> ops = {Opcode::EQ,  Opcode::NEQ, Opcode::LT,
                                       Opcode::GT,  Opcode::LE,  Opcode::GE,
                                       Opcode::AND, Opcode::OR};

    for (int trial = 0; trial < 300; ++trial) {
        Chunk                   chunk;
        std::array<int32_t, 32> regs{};
        chunk.byte_code.push_func("meow");

        // Малый диапазон 0..5, чтобы часто попадались 0 и равные значения
        for (uint8_t r = 0; r < 4; ++r) {
            const auto val = static_cast<uint8_t>(draw_int(rng, 0, 5));
            chunk.byte_code.push_ins(Opcode::LOAD_CONST, r, val);
            regs[r] = val;
        }

        const auto op = ops[draw_int(rng, 0, static_cast<int>(ops.size() - 1))];
        const auto rd = static_cast<uint8_t>(draw_int(rng, 4, 31));
        const auto rs1 = static_cast<uint8_t>(draw_int(rng, 0, 3));
        const auto rs2 = static_cast<uint8_t>(draw_int(rng, 0, 3));

        chunk.byte_code.push_ins(op, rd, rs1, rs2);
        chunk.byte_code.push_ins(Opcode::RET, rd);
        chunk.byte_code.push_ins(Opcode::HALT);

        int32_t expected = 0;
        switch (op) {
            case Opcode::EQ:  expected = (regs[rs1] == regs[rs2]) ? 1 : 0; break;
            case Opcode::NEQ: expected = (regs[rs1] != regs[rs2]) ? 1 : 0; break;
            case Opcode::LT:  expected = (regs[rs1] < regs[rs2]) ? 1 : 0; break;
            case Opcode::GT:  expected = (regs[rs1] > regs[rs2]) ? 1 : 0; break;
            case Opcode::LE:  expected = (regs[rs1] <= regs[rs2]) ? 1 : 0; break;
            case Opcode::GE:  expected = (regs[rs1] >= regs[rs2]) ? 1 : 0; break;
            case Opcode::AND: expected = (regs[rs1] && regs[rs2]) ? 1 : 0; break;
            case Opcode::OR:  expected = (regs[rs1] || regs[rs2]) ? 1 : 0; break;
            default: break;
        }

        CAPTURE(seed, trial, static_cast<int>(op), regs[rs1], regs[rs2],
                expected);
        CHECK(run_chunk_and_get_exit_code(std::move(chunk)) == expected);
    }
}

TEST_CASE("E2E: randomized comparisons, logic, arithmetic and compact syntax",
          "[e2e][comparisons][logic][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 200; ++trial) {
        // Значения 0..15, чтобы чаще срабатывали равенства и нули
        const int a = draw_int(rng, 0, 15);
        const int b = draw_int(rng, 0, 15);
        const int c = draw_int(rng, 0, 15);
        const int d = draw_int(rng, 0, 15);

        const bool compact = (trial % 2 == 0);
        const std::string sp = compact ? "" : " ";

        // Проверяем приоритеты: (*, +) > (<, <=, >, >=) > (==, !=) > && > ||
        const int expected =
            ((a + b <= c * 2) && (d != 0)) || ((a > b) && (c == d)) ? 1 : 0;

        const std::string code =
            "int meow() {\n"
            "    int a=" + std::to_string(a) + ";\n"
            "    int b=" + std::to_string(b) + ";\n"
            "    int c=" + std::to_string(c) + ";\n"
            "    int d=" + std::to_string(d) + ";\n"
            "    int res" + sp + "=" + sp +
                "a" + sp + "+" + sp + "b" + sp + "<=" + sp + "c" + sp + "*" +
                sp + "2" + sp + "&&" + sp + "d" + sp + "!=" + sp + "0" + sp +
                "||" + sp + "a" + sp + ">" + sp + "b" + sp + "&&" + sp + "c" +
                sp + "==" + sp + "d;\n"
            "    int copy" + sp + "=" + sp + "res;\n"
            "    return copy;\n"
            "}\n";

        CAPTURE(seed, trial, compact, a, b, c, d, code, expected);
        CHECK(run_meow_source(code) == expected);
    }
}