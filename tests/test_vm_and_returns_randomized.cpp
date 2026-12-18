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
    CodeGen codegen(sm, &analyzer.get_var_usage());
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

int oracle_prio(const std::string& op) {
    if (op == "||") return 2;
    if (op == "&&") return 3;
    if (op == "==" || op == "!=") return 4;
    if (op == "<" || op == ">" || op == "<=" || op == ">=") return 5;
    if (op == "+" || op == "-") return 6;
    return 7;  // "*", "/"
}

std::optional<int32_t> eval_oracle_chain(const std::vector<int32_t>&     vals,
                                         const std::vector<std::string>& ops,
                                         size_t& idx, int min_prio) {
    std::optional<int32_t> lhs = vals[idx++];
    while (idx <= ops.size()) {
        const auto& op = ops[idx - 1];
        const int   prio = oracle_prio(op);
        if (prio <= min_prio) break;

        auto rhs = eval_oracle_chain(vals, ops, idx, prio);
        if (!lhs || !rhs) {
            lhs = std::nullopt;
            continue;
        }
        if (op == "+") lhs = *lhs + *rhs;
        else if (op == "-") lhs = *lhs - *rhs;
        else if (op == "*") lhs = *lhs * *rhs;
        else if (op == "/") lhs = (*rhs == 0) ? std::nullopt : std::optional<int32_t>(*lhs / *rhs);
        else if (op == "==") lhs = (*lhs == *rhs) ? 1 : 0;
        else if (op == "!=") lhs = (*lhs != *rhs) ? 1 : 0;
        else if (op == "<") lhs = (*lhs < *rhs) ? 1 : 0;
        else if (op == ">") lhs = (*lhs > *rhs) ? 1 : 0;
        else if (op == "<=") lhs = (*lhs <= *rhs) ? 1 : 0;
        else if (op == ">=") lhs = (*lhs >= *rhs) ? 1 : 0;
        else if (op == "&&") lhs = (*lhs && *rhs) ? 1 : 0;
        else if (op == "||") lhs = (*lhs || *rhs) ? 1 : 0;
    }
    return lhs;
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
        chunk.byte_code.push_ins(Opcode::LOAD, 0);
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

TEST_CASE("E2E: randomized char literals and return values",
          "[e2e][char][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 80; ++trial) {
        const char ch = static_cast<char>(draw_int(rng, 'A', 'z'));
        if (ch == '\\' || ch == '\'') continue;

        const bool via_var = (trial % 2 == 0);
        const std::string code =
            via_var ? (std::string("char meow() { char letter = '") + ch +
                       "'; return letter; }")
                    : (std::string("char meow() { return '") + ch + "'; }");

        CAPTURE(seed, trial, ch, code);
        CHECK(run_meow_source(code) == static_cast<int>(ch));
    }

    SECTION("Semantic error on char literal assigned to int") {
        REQUIRE_THROWS_AS(
            parse_and_analyze_meow("int meow() { int x = 'A'; return x; }"),
            vm::semantic_error);
    }
}

TEST_CASE("E2E: function calls with arguments preserve caller state",
          "[e2e][call][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 60; ++trial) {
        const int x = draw_int(rng, 0, 200);
        const int y = draw_int(rng, 0, 200);
        const std::string code =
            "void side(int a, int b) { int sum = a + b; }\n"
            "int meow() {\n"
            "    int x = " + std::to_string(x) + ";\n"
            "    int y = " + std::to_string(y) + ";\n"
            "    side(x, y);\n"
            "    int res = x + y;\n"
            "    return res;\n"
            "}\n";

        CAPTURE(seed, trial, x, y, code);
        CHECK(run_meow_source(code) == x + y);
    }
}

TEST_CASE("VM: CALL writes return value to dest_reg and preserves caller regs",
          "[vm][call][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 100; ++trial) {
        const uint8_t a = static_cast<uint8_t>(draw_int(rng, 1, 100));
        const uint8_t b = static_cast<uint8_t>(draw_int(rng, 1, 100));
        const uint8_t keep = static_cast<uint8_t>(draw_int(rng, 1, 200));

        Chunk chunk;
        // func add(r0, r1) -> returns r0 + r1 in r2
        chunk.byte_code.push_func("add");
        chunk.byte_code.push_ins(Opcode::ADD, 2, 0, 1);
        chunk.byte_code.push_ins(Opcode::RET, 2);

        const uint8_t add_addr = static_cast<uint8_t>(*chunk.byte_code.find_func("add"));

        // meow: r0 = keep, r1 = a, r2 = b -> r5 = add(r1, r2) -> return r5 + r0
        chunk.byte_code.push_func("meow");
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, 0, keep);
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, 1, a);
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, 2, b);
        chunk.byte_code.push_ins(Opcode::ARG, 1);
        chunk.byte_code.push_ins(Opcode::ARG, 2);
        chunk.byte_code.push_ins(Opcode::CALL, 5, add_addr);
        chunk.byte_code.push_ins(Opcode::ADD, 6, 5, 0);
        chunk.byte_code.push_ins(Opcode::RET, 6);
        chunk.byte_code.push_ins(Opcode::HALT);

        CAPTURE(seed, trial, a, b, keep);
        CHECK(run_chunk_and_get_exit_code(std::move(chunk)) ==
              static_cast<int>(a) + static_cast<int>(b) + static_cast<int>(keep));
    }
}

TEST_CASE("VM: CALL_DISCARD does not skip next instruction or corrupt registers",
          "[vm][call]") {
    Chunk chunk;
    chunk.byte_code.push_func("noisy");
    chunk.byte_code.push_ins(Opcode::LOAD_CONST, 0, 99);
    chunk.byte_code.push_ins(Opcode::LOAD_CONST, 1, 88);
    chunk.byte_code.push_ins(Opcode::RET, 0);

    const uint8_t noisy_addr =
        static_cast<uint8_t>(*chunk.byte_code.find_func("noisy"));

    chunk.byte_code.push_func("meow");
    chunk.byte_code.push_ins(Opcode::LOAD_CONST, 0, 10);
    chunk.byte_code.push_ins(Opcode::LOAD_CONST, 1, 20);
    chunk.byte_code.push_ins(Opcode::ARG_CONST, 7);
    chunk.byte_code.push_ins(Opcode::CALL_DISCARD, 0, noisy_addr);
    // Эта инструкция НЕ должна быть пропущена после CALL_DISCARD
    chunk.byte_code.push_ins(Opcode::ADD, 2, 0, 1);
    chunk.byte_code.push_ins(Opcode::RET, 2);
    chunk.byte_code.push_ins(Opcode::HALT);

    CHECK(run_chunk_and_get_exit_code(std::move(chunk)) == 30);
}

TEST_CASE("VM: nested function calls (3 levels deep)",
          "[vm][call][nested][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 60; ++trial) {
        const uint8_t x = static_cast<uint8_t>(draw_int(rng, 1, 50));
        const uint8_t y = static_cast<uint8_t>(draw_int(rng, 1, 50));

        Chunk chunk;
        // leaf(r0) -> r0 * 2
        chunk.byte_code.push_func("leaf");
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, 1, 2);
        chunk.byte_code.push_ins(Opcode::MUL, 2, 0, 1);
        chunk.byte_code.push_ins(Opcode::RET, 2);
        const uint8_t leaf_addr =
            static_cast<uint8_t>(*chunk.byte_code.find_func("leaf"));

        // mid(r0, r1) -> leaf(r0) + r1
        chunk.byte_code.push_func("mid");
        chunk.byte_code.push_ins(Opcode::ARG, 0);
        chunk.byte_code.push_ins(Opcode::CALL, 3, leaf_addr);
        chunk.byte_code.push_ins(Opcode::ADD, 4, 3, 1);
        chunk.byte_code.push_ins(Opcode::RET, 4);
        const uint8_t mid_addr =
            static_cast<uint8_t>(*chunk.byte_code.find_func("mid"));

        // meow() -> mid(x, y)
        chunk.byte_code.push_func("meow");
        chunk.byte_code.push_ins(Opcode::ARG_CONST, x);
        chunk.byte_code.push_ins(Opcode::ARG_CONST, y);
        chunk.byte_code.push_ins(Opcode::CALL, 0, mid_addr);
        chunk.byte_code.push_ins(Opcode::RET, 0);
        chunk.byte_code.push_ins(Opcode::HALT);

        CAPTURE(seed, trial, x, y);
        CHECK(run_chunk_and_get_exit_code(std::move(chunk)) ==
              static_cast<int>(x) * 2 + static_cast<int>(y));
    }
}

TEST_CASE("VM: reuse after runtime error clears call stack cleanly",
          "[vm][errors][reuse]") {
    VM vm;

    // Первый чанк падает с делением на ноль
    Chunk bad;
    bad.byte_code.push_func("meow");
    bad.byte_code.push_ins(Opcode::LOAD_CONST, 0, 10);
    bad.byte_code.push_ins(Opcode::LOAD_CONST, 1, 0);
    bad.byte_code.push_ins(Opcode::DIV, 2, 0, 1);
    bad.byte_code.push_ins(Opcode::RET, 2);
    bad.byte_code.push_ins(Opcode::HALT);

    vm.load(std::move(bad));
    REQUIRE_THROWS_AS(vm.run(), vm::vms_error);

    // Второй чанк на той же VM должен выполниться чисто
    Chunk good;
    good.byte_code.push_func("meow");
    good.byte_code.push_ins(Opcode::LOAD_CONST, 0, 77);
    good.byte_code.push_ins(Opcode::RET, 0);
    good.byte_code.push_ins(Opcode::HALT);

    std::ostringstream oss;
    vm.load(std::move(good));
    vm.enable_logging(&oss);
    REQUIRE_NOTHROW(vm.run());
    CHECK(parse_exit_code(oss.str()) == 77);
}

TEST_CASE("VM: too many ARG instructions throws vms_error", "[vm][errors]") {
    Chunk chunk;
    chunk.byte_code.push_func("meow");
    for (int i = 0; i < 33; ++i) {
        chunk.byte_code.push_ins(Opcode::ARG_CONST, 1);
    }
    chunk.byte_code.push_ins(Opcode::RET, 0);
    chunk.byte_code.push_ins(Opcode::HALT);

    VM vm(std::move(chunk));
    REQUIRE_THROWS_AS(vm.run(), vm::vms_error);
}

TEST_CASE("E2E: randomized char literals, reassignments and calls",
          "[e2e][char][call][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 80; ++trial) {
        const char c1 = static_cast<char>(draw_int(rng, 'A', 'Z'));
        const char c2 = static_cast<char>(draw_int(rng, 'a', 'z'));
        const std::string code =
            "void touch(char p) { char local = p; }\n"
            "char meow() {\n"
            "    char letter = '" + std::string(1, c1) + "';\n"
            "    touch(letter);\n"
            "    letter = '" + std::string(1, c2) + "';\n"
            "    return letter;\n"
            "}\n";

        CAPTURE(seed, trial, c1, c2, code);
        CHECK(run_meow_source(code) == static_cast<int>(c2));
    }
}

TEST_CASE("E2E: randomized expression chains verified against Pratt oracle",
          "[e2e][oracle][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);
    const std::array<std::string, 12> all_ops = {
        "+", "-", "*", "/", "==", "!=", "<", ">", "<=", ">=", "&&", "||"};

    for (int trial = 0; trial < 250; ++trial) {
        // Ограничиваем длину (2..5) и значения (0..12), чтобы исключить переполнение int32
        const int                terms = draw_int(rng, 2, 5);
        std::vector<int32_t>     vals;
        std::vector<std::string> ops;
        std::string              code = "int meow() {\n";

        for (int i = 0; i < terms; ++i) {
            const int v = draw_int(rng, 0, 12);
            vals.push_back(v);
            code += "    int v" + std::to_string(i) + " = " + std::to_string(v) + ";\n";
            if (i > 0) {
                ops.push_back(all_ops[draw_int(rng, 0, static_cast<int>(all_ops.size()) - 1)]);
            }
        }

        const bool        compact = (trial % 2 == 0);
        const std::string sp = compact ? "" : " ";
        code += "    int res = v0";
        for (int i = 1; i < terms; ++i) {
            code += sp + ops[i - 1] + sp + "v" + std::to_string(i);
        }
        code += ";\n    return res;\n}\n";

        size_t     cursor = 0;
        const auto expected = eval_oracle_chain(vals, ops, cursor, 0);

        CAPTURE(seed, trial, code);
        if (expected.has_value()) {
            CHECK(run_meow_source(code) == *expected);
        } else {
            REQUIRE_THROWS_AS(run_meow_source(code), vm::vms_error);
        }
    }
}

TEST_CASE("VM: randomized register machine fuzzer with function calls",
          "[vm][fuzzer][call][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 150; ++trial) {
        Chunk chunk;

        // Вспомогательная функция calc(r0, r1) -> (r0 + r1) * 2 - r1
        chunk.byte_code.push_func("calc");
        chunk.byte_code.push_ins(Opcode::ADD, 2, 0, 1);
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, 3, 2);
        chunk.byte_code.push_ins(Opcode::MUL, 4, 2, 3);
        chunk.byte_code.push_ins(Opcode::SUB, 5, 4, 1);
        chunk.byte_code.push_ins(Opcode::RET, 5);
        const uint8_t calc_addr =
            static_cast<uint8_t>(*chunk.byte_code.find_func("calc"));

        std::array<int32_t, 32> model{};
        chunk.byte_code.push_func("meow");

        for (uint8_t r = 0; r < 8; ++r) {
            const uint8_t v = static_cast<uint8_t>(draw_int(rng, 1, 20));
            chunk.byte_code.push_ins(Opcode::LOAD_CONST, r, v);
            model[r] = v;
        }

        const int steps = draw_int(rng, 5, 25);
        for (int s = 0; s < steps; ++s) {
            const uint8_t rd = static_cast<uint8_t>(draw_int(rng, 0, 7));
            const uint8_t r1 = static_cast<uint8_t>(draw_int(rng, 0, 7));
            const uint8_t r2 = static_cast<uint8_t>(draw_int(rng, 0, 7));
            const int     kind = draw_int(rng, 0, 5);

            if (kind == 0) {
                const uint8_t imm = static_cast<uint8_t>(draw_int(rng, 1, 50));
                chunk.byte_code.push_ins(Opcode::LOAD_CONST, rd, imm);
                model[rd] = imm;
            } else if (kind == 1) {
                chunk.byte_code.push_ins(Opcode::ADD, rd, r1, r2);
                model[rd] = model[r1] + model[r2];
            } else if (kind == 2) {
                chunk.byte_code.push_ins(Opcode::SUB, rd, r1, r2);
                model[rd] = model[r1] - model[r2];
            } else if (kind == 3) {
                chunk.byte_code.push_ins(Opcode::LT, rd, r1, r2);
                model[rd] = (model[r1] < model[r2]) ? 1 : 0;
            } else if (kind == 4) {
                // Вызов с сохранением результата
                chunk.byte_code.push_ins(Opcode::ARG, r1);
                chunk.byte_code.push_ins(Opcode::ARG, r2);
                chunk.byte_code.push_ins(Opcode::CALL, rd, calc_addr);
                model[rd] = (model[r1] + model[r2]) * 2 - model[r2];
            } else {
                // Вызов с отбрасыванием результата (регистры не должны измениться)
                chunk.byte_code.push_ins(Opcode::ARG, r1);
                chunk.byte_code.push_ins(Opcode::ARG, r2);
                chunk.byte_code.push_ins(Opcode::CALL_DISCARD, rd, calc_addr);
            }

            // Гасим разброс чисел, чтобы не словить переполнение int32
            if (model[rd] > 10000 || model[rd] < -10000) {
                const uint8_t reset_v = static_cast<uint8_t>(draw_int(rng, 1, 20));
                chunk.byte_code.push_ins(Opcode::LOAD_CONST, rd, reset_v);
                model[rd] = reset_v;
            }
        }

        const uint8_t ret_r = static_cast<uint8_t>(draw_int(rng, 0, 7));
        chunk.byte_code.push_ins(Opcode::RET, ret_r);
        chunk.byte_code.push_ins(Opcode::HALT);

        CAPTURE(seed, trial, static_cast<int>(ret_r), model[ret_r]);
        CHECK(run_chunk_and_get_exit_code(std::move(chunk)) == model[ret_r]);
    }
}

TEST_CASE("E2E: randomized multi-function call chains preserve caller variables",
          "[e2e][call][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 60; ++trial) {
        const int                fn_cnt = draw_int(rng, 2, 5);
        std::vector<std::string> fn_names;
        std::string              code;

        for (int f = 0; f < fn_cnt; ++f) {
            const auto fname = random_name(rng, "wrk", f);
            fn_names.push_back(fname);
            code += "void " + fname + "(int a, char c) {\n"
                    "    int t1 = a + " + std::to_string(draw_int(rng, 1, 50)) + ";\n"
                    "    int t2 = t1 * 2;\n"
                    "    char copy = c;\n"
                    "}\n";
        }

        const int  a = draw_int(rng, 1, 100);
        const int  b = draw_int(rng, 1, 100);
        const char ch = static_cast<char>('A' + draw_int(rng, 0, 25));

        code += "int meow() {\n"
                "    int a = " + std::to_string(a) + ";\n"
                "    int b = " + std::to_string(b) + ";\n"
                "    char ch = '" + std::string(1, ch) + "';\n";

        const int calls = draw_int(rng, 2, 10);
        for (int c = 0; c < calls; ++c) {
            const auto& target = fn_names[draw_int(rng, 0, fn_cnt - 1)];
            const std::string arg = (c % 2 == 0) ? "a" : "b";
            code += "    " + target + "(" + arg + ", ch);\n";
        }

        code += "    int res = a * 2 + b;\n"
                "    return res;\n}\n";

        CAPTURE(seed, trial, a, b, code);
        CHECK(run_meow_source(code) == a * 2 + b);
    }
}


TEST_CASE("VM: randomized bitwise ops (BIT_AND, BIT_OR, BIT_XOR, BIT_NOT)",
          "[vm][bitwise][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    const std::array<Opcode, 4> ops = {Opcode::BIT_AND, Opcode::BIT_OR,
                                       Opcode::BIT_XOR, Opcode::BIT_NOT};

    for (int trial = 0; trial < 200; ++trial) {
        Chunk                   chunk;
        std::array<int32_t, 32> regs{};
        chunk.byte_code.push_func("meow");

        for (uint8_t r = 0; r < 4; ++r) {
            const auto val = static_cast<uint8_t>(draw_int(rng, 0, 255));
            chunk.byte_code.push_ins(Opcode::LOAD_CONST, r, val);
            regs[r] = val;
        }

        const auto op = ops[draw_int(rng, 0, static_cast<int>(ops.size() - 1))];
        const auto rd = static_cast<uint8_t>(draw_int(rng, 4, 31));
        const auto rs1 = static_cast<uint8_t>(draw_int(rng, 0, 3));
        const auto rs2 = static_cast<uint8_t>(draw_int(rng, 0, 3));

        int32_t expected = 0;
        if (op == Opcode::BIT_NOT) {
            chunk.byte_code.push_ins(Opcode::BIT_NOT, rd, rs1);
            expected = ~regs[rs1];
        } else {
            chunk.byte_code.push_ins(op, rd, rs1, rs2);
            if (op == Opcode::BIT_AND) expected = regs[rs1] & regs[rs2];
            else if (op == Opcode::BIT_OR) expected = regs[rs1] | regs[rs2];
            else expected = regs[rs1] ^ regs[rs2];
        }

        chunk.byte_code.push_ins(Opcode::RET, rd);
        chunk.byte_code.push_ins(Opcode::HALT);

        CAPTURE(seed, trial, static_cast<int>(op), regs[rs1], regs[rs2],
                expected);
        CHECK(run_chunk_and_get_exit_code(std::move(chunk)) == expected);
    }
}

TEST_CASE("E2E: randomized bitwise and unary operators (!, ~, -, +, &, |, ^)",
          "[e2e][bitwise][unary][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 150; ++trial) {
        const int32_t     a = draw_int(rng, 0, 200);
        const int32_t     b = draw_int(rng, 0, 200);
        const int32_t     c = draw_int(rng, 0, 200);
        const std::string sp = (trial % 2 == 0) ? "" : " ";

        const std::string code =
            "int meow() {\n"
            "    int a = " + std::to_string(a) + ";\n"
            "    int b = " + std::to_string(b) + ";\n"
            "    int c = " + std::to_string(c) + ";\n"
            "    int r1 = a" + sp + "&" + sp + "b" + sp + "|" + sp + "c" + sp +
            "^" + sp + "a;\n"
            "    int r2 = ~a + -b + +c + !a + !!b;\n"
            "    int res = r1 + r2;\n"
            "    return res;\n"
            "}\n";

        const int32_t expected_r1 = ((a & b) | (c ^ a));
        const int32_t expected_r2 =
            (~a) + (-b) + (+c) + (a == 0 ? 1 : 0) + (b != 0 ? 1 : 0);
        const int32_t expected = expected_r1 + expected_r2;

        CAPTURE(seed, trial, a, b, c, code, expected);
        CHECK(run_meow_source(code) == expected);
    }
}

TEST_CASE("E2E: randomized function call assignments, expressions and nesting",
          "[e2e][call][assign][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 120; ++trial) {
        const int  a = draw_int(rng, 1, 40);
        const int  b = draw_int(rng, 1, 40);
        const int  c = draw_int(rng, 1, 40);
        const char ch = static_cast<char>(draw_int(rng, 'A', 'Z'));

        // Тестируем:
        // 1) int res = func(...);
        // 2) выражения и литералы в аргументах
        // 3) вложенный вызов f(x, g(y, z))
        // 4) forward-вызов функции, объявленной ПОСЛЕ meow()
        // 5) char-функция с char-аргументом
        const std::string code =
            "int mul2(int v) { return v * 2; }\n"
            "int combine(int x, int y, int z) {\n"
            "    int tmp = x + y * 3 - z;\n"
            "    return tmp;\n"
            "}\n"
            "int meow() {\n"
            "    int a = " + std::to_string(a) + ";\n"
            "    int b = " + std::to_string(b) + ";\n"
            "    int r1 = combine(a + 1, mul2(b), " + std::to_string(c) + ");\n"
            "    int r2 = forward_add(r1, mul2(" + std::to_string(a) + "));\n"
            "    char letter = id_char('" + std::string(1, ch) + "');\n"
            "    r2 = r2 + 1;\n"
            "    return r2;\n"
            "}\n"
            "int forward_add(int p, int q) { return p + q; }\n"
            "char id_char(char c) { return c; }\n";

        const int expected_r1 = (a + 1) + (b * 2) * 3 - c;
        const int expected = expected_r1 + (a * 2) + 1;

        CAPTURE(seed, trial, a, b, c, ch, code, expected);
        CHECK(run_meow_source(code) == expected);
    }
}

TEST_CASE("E2E: return value from function call and char return assignment",
          "[e2e][call][char][assign]") {
    SECTION("Direct return of function call result") {
        const std::string code =
            "int sq(int n) { return n * n; }\n"
            "int meow() { return sq(9) + sq(4); }\n";
        CHECK(run_meow_source(code) == 97);
    }

    SECTION("Char function assignment and return") {
        const std::string code =
            "char pick(char a, char b) { return b; }\n"
            "char meow() {\n"
            "    char x = 'A';\n"
            "    char res = pick(x, 'Z');\n"
            "    return res;\n"
            "}\n";
        CHECK(run_meow_source(code) == static_cast<int>('Z'));
    }

    SECTION("Many sequential calls do not leak registers") {
        std::string code = "int inc(int x) { return x + 1; }\n"
                           "int meow() {\n"
                           "    int acc = 0;\n";
        for (int i = 0; i < 40; ++i) {
            code += "    acc = inc(acc);\n";
        }
        code += "    return acc;\n}\n";
        CHECK(run_meow_source(code) == 40);
    }
}

TEST_CASE("Call & Assign: semantic and syntax error checks",
          "[call][assign][errors]") {
    SECTION("Assigning void function result throws semantic_error") {
        REQUIRE_THROWS_AS(parse_and_analyze_meow(R"(
            void nope() { int x = 1; }
            int meow() { int a = nope(); return a; }
        )"), vm::semantic_error);
    }

    SECTION("Assigning char function to int variable throws semantic_error") {
        REQUIRE_THROWS_AS(parse_and_analyze_meow(R"(
            char getc() { return 'A'; }
            int meow() { int a = getc(); return a; }
        )"), vm::semantic_error);
    }

    SECTION("Wrong literal argument type throws semantic_error") {
        REQUIRE_THROWS_AS(parse_and_analyze_meow(R"(
            int f(char c) { return 1; }
            int meow() { int x = f(42); return x; }
        )"), vm::semantic_error);

        REQUIRE_THROWS_AS(parse_and_analyze_meow(R"(
            int f(int n) { return n; }
            int meow() { int x = f('A'); return x; }
        )"), vm::semantic_error);
    }

    SECTION("Void parameter or variable throws semantic_error") {
        REQUIRE_THROWS_AS(parse_and_analyze_meow(R"(
            void f(void x) { int a = 1; }
            int meow() { return 0; }
        )"), vm::semantic_error);
    }

    SECTION("Malformed call argument lists throw syntax_error") {
        REQUIRE_THROWS_AS(parse_and_analyze_meow(
            "int f(int a, int b) { return a; } int meow() { int x = f(1 2); return x; }"),
            vm::syntax_error);
        REQUIRE_THROWS_AS(parse_and_analyze_meow(
            "int f(int a) { return a; } int meow() { int x = f(1, ); return x; }"),
            vm::syntax_error);
        REQUIRE_THROWS_AS(parse_and_analyze_meow(
            "int f(int a) { return a; } int meow() { int x = f(, 1); return x; }"),
            vm::syntax_error);
        REQUIRE_THROWS_AS(parse_and_analyze_meow(
            "int f(int a) { return a; } int meow() { f(a [); return 0; }"),
            vm::syntax_error);
    }
}

TEST_CASE("E2E: register allocation reuses dead registers across 80+ variables",
          "[e2e][codegen][regalloc][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 80; ++trial) {
        const int   chain_len = draw_int(rng, 45, 90);
        int32_t     expected = draw_int(rng, 1, 50);
        std::string code = "int meow() {\n"
                           "    int dead0 = 123;\n"
                           "    int v0 = " + std::to_string(expected) + ";\n";

        for (int i = 1; i <= chain_len; ++i) {
            if (i % 5 == 0) {
                code += "    int unused_" + std::to_string(i) + " = " +
                        std::to_string(draw_int(rng, 0, 200)) + ";\n";
            }

            const int  delta = draw_int(rng, 1, 10);
            const bool add = (draw_int(rng, 0, 1) == 0);
            code += "    int v" + std::to_string(i) + " = v" +
                    std::to_string(i - 1) + (add ? " + " : " - ") +
                    std::to_string(delta) + ";\n";
            expected = add ? (expected + delta) : (expected - delta);
        }

        code += "    return v" + std::to_string(chain_len) + ";\n}\n";

        CAPTURE(seed, trial, chain_len, expected);
        CHECK(run_meow_source(code) == expected);
    }
}

TEST_CASE("E2E: randomized if, while and for loops execute accurately in VM",
          "[e2e][control_flow][vm][codegen][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 80; ++trial) {
        const int n = draw_int(rng, 1, 20);
        const int threshold = draw_int(rng, 1, n);
        const int mult = draw_int(rng, 2, 5);

        const std::string code =
            "int meow() {\n"
            "    int sum = 0;\n"
            "    for (int i = 1; i <= " + std::to_string(n) + "; i = i + 1) {\n"
            "        if (i <= " + std::to_string(threshold) + ") {\n"
            "            sum = sum + i * " + std::to_string(mult) + ";\n"
            "        }\n"
            "        if (i > " + std::to_string(threshold) + ") {\n"
            "            sum = sum + i;\n"
            "        }\n"
            "    }\n"
            "    int k = " + std::to_string(n) + ";\n"
            "    while (k > 0) {\n"
            "        sum = sum + 1;\n"
            "        k = k - 1;\n"
            "    }\n"
            "    for (int i = 0; i < 3; i = i + 1) {\n"
            "        sum = sum + i;\n"
            "    }\n"
            "    return sum;\n"
            "}\n";

        int expected = 0;
        for (int i = 1; i <= n; ++i) {
            expected += (i <= threshold) ? (i * mult) : i;
        }
        expected += n + 3;

        CAPTURE(seed, trial, n, threshold, mult, code, expected);
        CHECK(run_meow_source(code) == expected);
    }

    SECTION("Nested loops (multiplication table sum)") {
        const std::string code = R"(
            int meow() {
                int total = 0;
                for (int i = 1; i <= 5; i = i + 1) {
                    for (int j = 1; j <= 4; j = j + 1) {
                        total = total + i * j;
                    }
                }
                return total;
            }
        )";
        CHECK(run_meow_source(code) == 150);
    }
}

TEST_CASE("E2E: const variables (local, global, folding, shadowing and errors)",
          "[e2e][const][optimizer][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 60; ++trial) {
        const int a = draw_int(rng, 1, 30);
        const int b = draw_int(rng, 1, 30);

        const std::string code =
            "const int GBASE = " + std::to_string(a) + " * 2;\n"
            "const char GCH = 'A';\n"
            "int helper(int x) {\n"
            "    const int FACTOR = " + std::to_string(b) + ";\n"
            "    const int COMBINED = GBASE + FACTOR;\n"
            "    return x + COMBINED;\n"
            "}\n"
            "int meow() {\n"
            "    int r = helper(10);\n"
            "    int GBASE = 5;\n"
            "    GBASE = GBASE + 1;\n"
            "    return r + GBASE;\n"
            "}\n";

        const int expected = 10 + (a * 2 + b) + 6;
        CAPTURE(seed, trial, a, b, code, expected);
        CHECK(run_meow_source(code) == expected);
    }

    SECTION("Reassigning local or global const variable throws semantic_error") {
        REQUIRE_THROWS_AS(parse_and_analyze_meow(R"(
            int meow() { const int x = 5; x = 10; return x; }
        )"), vm::semantic_error);

        REQUIRE_THROWS_AS(parse_and_analyze_meow(R"(
            const int G = 5;
            int meow() { G = 10; return G; }
        )"), vm::semantic_error);

        REQUIRE_THROWS_AS(parse_and_analyze_meow(R"(
            const int G;
            int meow() { return 0; }
        )"), vm::syntax_error);
    }
}

TEST_CASE("E2E: global variables across functions, loops and ARG_GL",
          "[e2e][globals][vm][codegen][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 60; ++trial) {
        const int init = draw_int(rng, 1, 50);
        const int step = draw_int(rng, 1, 10);
        const int iters = draw_int(rng, 1, 8);

        const std::string code =
            "int g_acc = " + std::to_string(init) + ";\n"
            "int g_zero;\n"
            "char g_tag = 'K';\n"
            "void bump(int delta) {\n"
            "    g_acc = g_acc + delta;\n"
            "}\n"
            "int read_sum(int a, int b) {\n"
            "    return a + b;\n"
            "}\n"
            "int meow() {\n"
            "    for (int i = 0; i < " + std::to_string(iters) + "; i = i + 1) {\n"
            "        bump(" + std::to_string(step) + ");\n"
            "    }\n"
            "    g_zero = read_sum(g_acc, g_zero);\n"
            "    return g_zero;\n"
            "}\n";

        const int expected = init + step * iters;
        CAPTURE(seed, trial, init, step, iters, code, expected);
        CHECK(run_meow_source(code) == expected);
    }

    SECTION("Murrspace calls and meow$print work end-to-end") {
        const std::string code = R"(
            murrspace mur {
                int cat(int x) { return x + 17; }
            }
            int meow() {
                int v = mur$cat(25);
                meow$print(v);
                return v;
            }
        )";
        CHECK(run_meow_source(code) == 42);
    }
}

TEST_CASE("E2E: a skipped terminal if cannot enter the next function",
          "[e2e][control_flow][vm][codegen]") {
    const std::string code = R"(
        int meow() {
            if (0) { return 9; }
        }
        int next() { return 42; }
    )";
    CHECK(run_meow_source(code) == 0);
}

TEST_CASE("E2E: completed loops release registers",
          "[e2e][control_flow][vm][codegen]") {
    std::string code = "int meow() {\n";
    for (int i = 0; i < 34; ++i) {
        const auto name = "n" + std::to_string(i);
        code += "int " + name + " = 1; while (" + name + " > 0) { " +
                name + " = " + name + " - 1; }\n";
    }
    code += "return 0;\n}\n";
    CHECK(run_meow_source(code) == 0);
}

TEST_CASE("E2E: register allocation preserves live vars and unused params",
          "[e2e][codegen][regalloc][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 60; ++trial) {
        const int a = draw_int(rng, 1, 40);
        const int b = draw_int(rng, 1, 40);
        const int c = draw_int(rng, 1, 40);

        std::string code =
            "int work(int u0, int keep, int u2) {\n"
            "    int acc = keep;\n";
        int32_t expected = b;
        for (int i = 0; i < 40; ++i) {
            const int k = draw_int(rng, 1, 5);
            code += "    int t" + std::to_string(i) + " = acc + " +
                    std::to_string(k) + ";\n"
                    "    acc = t" + std::to_string(i) + ";\n";
            expected += k;
        }
        code += "    return acc;\n}\n"
                "int meow() {\n"
                "    int res = work(" + std::to_string(a) + ", " +
                std::to_string(b) + ", " + std::to_string(c) + ");\n"
                "    return res;\n}\n";

        CAPTURE(seed, trial, a, b, c, expected);
        CHECK(run_meow_source(code) == expected);
    }
}