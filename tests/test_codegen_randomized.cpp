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
#include "byte_code.hpp"
#include "chunk.hpp"
#include "codegen.hpp"
#include "exception.hpp"
#include "lexer.hpp"
#include "logger.hpp"
#include "opcode.hpp"
#include "parser.hpp"
#include "source_manager.hpp"
#include "var_meta.hpp"

namespace {

using Random = std::mt19937_64;

int draw_int(Random& rng, int lo, int hi) {
    return std::uniform_int_distribution<int>(lo, hi)(rng);
}

struct MeowTempFile {
    std::filesystem::path path;

    explicit MeowTempFile(const std::string& content) {
        static uint64_t counter = 0;
        const auto stamp =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
               ("tiny_vm_cg_" + std::to_string(stamp) + "_" +
                std::to_string(++counter) + ".meow");
        std::ofstream out(path, std::ios::binary);
        if (!out) throw std::runtime_error("Failed to create .meow temp file");
        out << content;
    }

    ~MeowTempFile() {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
};

Chunk compile_source(const std::string& code, bool use_reg_alloc = true) {
    MeowTempFile  file(code);
    Lexer         lexer;
    auto          tokens = lexer.load_file(file.path.string());
    SourceManager sm(std::move(tokens));
    Logger        logger;
    Parser        parser(sm, logger);
    auto          unit = parser.parse_unit("codegen_test");
    Analyzer      analyzer(sm);
    analyzer.process_unit(&unit);
    CodeGen codegen(sm, use_reg_alloc ? &analyzer.get_var_usage() : nullptr);
    return codegen.gen(&unit);
}

std::string random_ident(Random& rng, const std::string& prefix, int id) {
    std::string res = prefix;
    for (int i = 0; i < 4; ++i) {
        res.push_back(static_cast<char>('a' + draw_int(rng, 0, 25)));
    }
    res += std::to_string(id);
    return res;
}

}  // namespace

TEST_CASE("CodeGen: Opcode string conversion and invalid opcode handling",
          "[codegen][opcode]") {
    const auto expected = std::to_array<std::pair<Opcode, std::string>>({
        {Opcode::ADD, "ADD"},
        {Opcode::SUB, "SUB"},
        {Opcode::MUL, "MUL"},
        {Opcode::DIV, "DIV"},
        {Opcode::EQ, "EQ"},
        {Opcode::NEQ, "NEQ"},
        {Opcode::LT, "LT"},
        {Opcode::GT, "GT"},
        {Opcode::LE, "LE"},
        {Opcode::GE, "GE"},
        {Opcode::AND, "AND"},
        {Opcode::OR, "OR"},
        {Opcode::MOV, "MOV"},
        {Opcode::LOAD, "LOAD"},
        {Opcode::LOAD_CONST, "LOAD_CONST"},
        {Opcode::LOAD_GL, "LOAD_GL"},
        {Opcode::STORE_GL, "STORE_GL"},
        {Opcode::JMP, "JMP"},
        {Opcode::JMP_IF_FALSE, "JMP_IF_FALSE"},
        {Opcode::CALL, "CALL"},
        {Opcode::RET, "RET"},
        {Opcode::PRINT, "PRINT"},
        {Opcode::INPUT, "INPUT"},
        {Opcode::HALT, "HALT"},
        {Opcode::ARG, "ARG"},
        {Opcode::ARG_GL, "ARG_GL"},
        {Opcode::ARG_CONST, "ARG_CONST"},
        {Opcode::CALL_DISCARD, "CALL_DISCARD"},
        {Opcode::BIT_AND, "BIT_AND"},
        {Opcode::BIT_OR, "BIT_OR"},
        {Opcode::BIT_XOR, "BIT_XOR"},
        {Opcode::BIT_NOT, "BIT_NOT"},
    });

    for (const auto& [op, name] : expected) {
        CHECK(opcode::opcode_to_str(op) == name);
    }

    REQUIRE_THROWS_AS(opcode::opcode_to_str(static_cast<Opcode>(255)),
                      vm::codegen_error);
}

TEST_CASE("CodeGen: VarMeta constructors and type resolution",
          "[codegen][var_meta]") {
    Random rng(Catch::getSeed());

    for (int i = 0; i < 50; ++i) {
        const auto reg = static_cast<uint8_t>(draw_int(rng, 0, 31));
        const bool is_global = draw_int(rng, 0, 1) == 1;
        const bool is_int = draw_int(rng, 0, 1) == 1;

        VarMeta meta(is_global ? VarMeta::GLOBAL : VarMeta::LOCAL,
                     is_int ? "int" : "char", reg);
        CHECK(meta.get_loc() == (is_global ? VarMeta::GLOBAL : VarMeta::LOCAL));
        CHECK(meta.get_type() == (is_int ? VarMeta::INT : VarMeta::CHAR));
        CHECK(meta.get_idx() == reg);
    }

    CHECK(VarMeta::what_type("int") == VarMeta::INT);
    CHECK(VarMeta::what_type("char") == VarMeta::CHAR);
    CHECK(VarMeta::what_type(typeid(int)) == VarMeta::INT);
    CHECK(VarMeta::what_type(typeid(char)) == VarMeta::CHAR);

    REQUIRE_THROWS_AS(VarMeta::what_type("float"), vm::codegen_error);
    REQUIRE_THROWS_AS(VarMeta::what_type("void"), vm::codegen_error);
    REQUIRE_THROWS_AS(VarMeta::what_type(typeid(double)), vm::codegen_error);
    REQUIRE_THROWS_AS(VarMeta::what_type(typeid(std::string)),
                      vm::codegen_error);
}

TEST_CASE("CodeGen: ByteCode randomized instructions, functions and bounds",
          "[codegen][bytecode]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);
    ByteCode   bc;

    CHECK_FALSE(bc.get_last_ins().has_value());
    CHECK(bc.get_size() == 0);
    REQUIRE_THROWS_AS(bc.get_ins(0), vm::byte_code_error);

    const std::array<Opcode, 8> ops = {Opcode::ADD,        Opcode::SUB,
                                       Opcode::MUL,        Opcode::DIV,
                                       Opcode::MOV,        Opcode::LOAD_CONST,
                                       Opcode::RET,        Opcode::HALT};

    std::vector<std::pair<std::string, uint32_t>> expected_funcs;
    std::vector<Instruction>                      expected_ins;

    const int func_count = draw_int(rng, 3, 10);
    for (int f = 0; f < func_count; ++f) {
        const auto fname = random_ident(rng, "fn_", f);
        const auto start_idx = static_cast<uint32_t>(bc.get_size());
        bc.push_func(fname);
        expected_funcs.emplace_back(fname, start_idx);

        const int ins_count = draw_int(rng, 1, 12);
        for (int k = 0; k < ins_count; ++k) {
            const auto op = ops[draw_int(rng, 0, static_cast<int>(ops.size() - 1))];
            const auto rd = static_cast<uint8_t>(draw_int(rng, 0, 31));
            const auto rs1 = static_cast<uint8_t>(draw_int(rng, 0, 255));
            const auto rs2 = static_cast<uint8_t>(draw_int(rng, 0, 31));

            bc.push_ins(op, rd, rs1, rs2);
            expected_ins.push_back({op, rd, rs1, rs2});
        }
    }

    REQUIRE(bc.get_size() == expected_ins.size());
    REQUIRE(bc.get_last_ins().has_value());
    CHECK(bc.get_last_ins()->opcode == expected_ins.back().opcode);

    for (size_t i = 0; i < expected_ins.size(); ++i) {
        const auto ins = bc.get_ins(i);
        CHECK(ins.opcode == expected_ins[i].opcode);
        CHECK(ins.rd == expected_ins[i].rd);
        CHECK(ins.rs1 == expected_ins[i].rs1);
        CHECK(ins.rs2 == expected_ins[i].rs2);
    }

    for (const auto& [fname, idx] : expected_funcs) {
        REQUIRE(bc.find_func(fname).has_value());
        CHECK(*bc.find_func(fname) == idx);
        REQUIRE(bc.find_func(idx).has_value());
        CHECK(*bc.find_func(idx) == fname);
    }

    CHECK_FALSE(bc.find_func("non_existent_func").has_value());
    CHECK_FALSE(bc.find_func(expected_ins.size() + 5).has_value());
    REQUIRE_THROWS_AS(bc.get_ins(expected_ins.size()), vm::byte_code_error);

    std::ostringstream oss;
    oss << bc;
    for (const auto& [fname, _] : expected_funcs) {
        CHECK(oss.str().find("func: " + fname) != std::string::npos);
    }
}

TEST_CASE("CodeGen: Chunk global pool randomized storage and lookup",
          "[codegen][chunk]") {
    Random rng(Catch::getSeed());
    Chunk  chunk;

    const int count = draw_int(rng, 10, 50);
    std::vector<std::pair<std::string, int>> globals;
    for (int i = 0; i < count; ++i) {
        const auto name = random_ident(rng, "g_", i);
        const int  val = draw_int(rng, -10000, 10000);
        chunk.push_gl_var(name, val);
        globals.emplace_back(name, val);
    }

    for (size_t i = 0; i < globals.size(); ++i) {
        const size_t idx = chunk.find_gl_idx(globals[i].first);
        CHECK(idx == i);
        CHECK(std::any_cast<int>(chunk.get_gl(idx)) == globals[i].second);
    }

    REQUIRE_THROWS_AS(chunk.find_gl_idx("unknown_global"), vm::codegen_error);
    REQUIRE_THROWS_AS(chunk.get_gl(globals.size()), std::out_of_range);
}

TEST_CASE("CodeGen: randomized local declarations, reassignments and return",
          "[codegen][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 100; ++trial) {
        const int                var_count = draw_int(rng, 1, 20);
        std::vector<std::string> names;
        std::vector<uint8_t>     values;
        std::string              code = "int meow() {\n";

        for (int i = 0; i < var_count; ++i) {
            names.push_back(random_ident(rng, "v", i));
            values.push_back(static_cast<uint8_t>(draw_int(rng, 0, 255)));
            code += "    int " + names.back() + " = " +
                    std::to_string(values.back()) + ";\n";
        }

        // Случайное переприсваивание существующей переменной
        const int     reassign_idx = draw_int(rng, 0, var_count - 1);
        const uint8_t new_val = static_cast<uint8_t>(draw_int(rng, 0, 255));
        code += "    " + names[reassign_idx] + " = " + std::to_string(new_val) +
                ";\n";

        const int ret_idx = draw_int(rng, 0, var_count - 1);
        code += "    return " + names[ret_idx] + ";\n";
        code += "}\n";

        CAPTURE(seed, trial, code);
        auto chunk = compile_source(code, false);
        auto& bc = chunk.byte_code;

        REQUIRE(bc.find_func("meow").has_value());
        CHECK(*bc.find_func("meow") == 0);

        // Проверяем LOAD_CONST для всех объявлений
        for (int i = 0; i < var_count; ++i) {
            const auto ins = bc.get_ins(static_cast<size_t>(i));
            CHECK(ins.opcode == Opcode::LOAD_CONST);
            CHECK(ins.rd == static_cast<uint8_t>(i));
            CHECK(ins.rs1 == values[i]);
        }

        // Переприсваивание должно использовать тот же регистр
        const auto reassign_ins = bc.get_ins(static_cast<size_t>(var_count));
        CHECK(reassign_ins.opcode == Opcode::LOAD_CONST);
        CHECK(reassign_ins.rd == static_cast<uint8_t>(reassign_idx));
        CHECK(reassign_ins.rs1 == new_val);

        // Если возвращается регистр != 0, генерируется MOV 0, reg перед RET
        size_t cursor = static_cast<size_t>(var_count) + 1;
        if (ret_idx != 0) {
            const auto mov_ins = bc.get_ins(cursor++);
            CHECK(mov_ins.opcode == Opcode::MOV);
            CHECK(mov_ins.rd == 0);
            CHECK(mov_ins.rs1 == static_cast<uint8_t>(ret_idx));
        }

        const auto ret_ins = bc.get_ins(cursor++);
        CHECK(ret_ins.opcode == Opcode::RET);
        CHECK(ret_ins.rd == 0);

        const auto halt_ins = bc.get_ins(cursor++);
        CHECK(halt_ins.opcode == Opcode::HALT);
        CHECK(cursor == bc.get_size());
    }
}

TEST_CASE("CodeGen: randomized literal returns and implicit RET",
          "[codegen][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    for (int trial = 0; trial < 80; ++trial) {
        const auto lit = static_cast<uint8_t>(draw_int(rng, 0, 255));
        const std::string code =
            "int meow() { return " + std::to_string(lit) + "; }";
        CAPTURE(seed, trial, code);

        auto  chunk = compile_source(code);
        auto& bc = chunk.byte_code;
        REQUIRE(bc.get_size() == 3);
        CHECK(bc.get_ins(0).opcode == Opcode::LOAD_CONST);
        CHECK(bc.get_ins(0).rd == 0);
        CHECK(bc.get_ins(0).rs1 == lit);
        CHECK(bc.get_ins(1).opcode == Opcode::RET);
        CHECK(bc.get_ins(1).rd == 0);
        CHECK(bc.get_ins(2).opcode == Opcode::HALT);
    }

    SECTION("Void function without explicit return gets implicit RET") {
        auto  chunk = compile_source("void helper() { int a = 7; }");
        auto& bc = chunk.byte_code;
        REQUIRE(bc.get_size() == 3);
        CHECK(bc.get_ins(0).opcode == Opcode::LOAD_CONST);
        CHECK(bc.get_ins(1).opcode == Opcode::RET);
        CHECK(bc.get_ins(2).opcode == Opcode::HALT);
    }
}

TEST_CASE("CodeGen: register limit (32 max) and multi-function reset",
          "[codegen][registers]") {
    SECTION("Exactly 32 local variables succeed") {
        std::string code = "int meow() {\n";
        for (int i = 0; i < 32; ++i) {
            code += "    int v" + std::to_string(i) + " = " +
                    std::to_string(i) + ";\n";
        }
        code += "    return v31;\n}\n";
        REQUIRE_NOTHROW(compile_source(code));
    }

    SECTION("33 simultaneously live local variables exceed register limit") {
        std::string code = "int meow() {\n";
        for (int i = 0; i < 33; ++i) {
            code += "    int v" + std::to_string(i) + " = 1;\n";
        }
        code += "    return v0";
        for (int i = 1; i < 33; ++i) {
            code += " + v" + std::to_string(i);
        }
        code += ";\n}\n";
        REQUIRE_THROWS_AS(compile_source(code), vm::codegen_error);
    }

    SECTION("60 dead/sequential local variables fit into 32 registers") {
        std::string code = "int meow() {\n";
        for (int i = 0; i < 60; ++i) {
            code += "    int v" + std::to_string(i) + " = " +
                    std::to_string(i % 200) + ";\n";
        }
        code += "    return v59;\n}\n";
        REQUIRE_NOTHROW(compile_source(code));
    }

    SECTION("Parameters consume registers and reset per function") {
        std::string code = "int f1(int p0, int p1) {\n";
        for (int i = 0; i < 30; ++i) {
            code += "    int a" + std::to_string(i) + " = 1;\n";
        }
        code += "    return p0;\n}\n";

        code += "int meow() {\n";
        for (int i = 0; i < 32; ++i) {
            code += "    int b" + std::to_string(i) + " = 2;\n";
        }
        code += "    return b0;\n}\n";

        auto  chunk = compile_source(code);
        auto& bc = chunk.byte_code;
        REQUIRE(bc.find_func("f1").has_value());
        REQUIRE(bc.find_func("meow").has_value());
        CHECK(*bc.find_func("f1") == 0);
        CHECK(*bc.find_func("meow") > 30);
    }
}

TEST_CASE("CodeGen: error handling and manual AST edge cases",
          "[codegen][errors]") {
    SourceManager sm({
        {TokenType::KEYWORD_TYPE, {0, 1, 1}, "int"},
        {TokenType::IDENTIFIER, {4, 1, 5}, "gx"},
    });
    CodeGen codegen(sm);

    SECTION("Null AST node throws codegen_error") {
        REQUIRE_THROWS_AS(codegen.gen(nullptr), vm::codegen_error);
    }

    SECTION("ParamDecl outside function throws codegen_error") {
        AST::UnitDecl unit;
        auto          param = std::make_unique<AST::ParamDecl>();
        param->ref_type = 0;
        param->ref_idx = 1;
        unit.kids.push_back(std::move(param));
        REQUIRE_THROWS_AS(codegen.gen(&unit), vm::codegen_error);
    }

    SECTION("Unsupported AST node (BASE) throws codegen_error") {
        AST::UnitDecl unit;
        unit.kids.push_back(std::make_unique<AST::Node>(AST::BASE));
        REQUIRE_THROWS_AS(codegen.gen(&unit), vm::codegen_error);
    }

    SECTION("Global VariableDecl populates Chunk global pool") {
        AST::UnitDecl unit;
        auto          gvar = std::make_unique<AST::VariableDecl>();
        gvar->ref_type = 0;
        gvar->ref_idx = 1;
        unit.kids.push_back(std::move(gvar));

        auto chunk = codegen.gen(&unit);
        REQUIRE_NOTHROW(chunk.find_gl_idx("gx"));
        CHECK(std::any_cast<int>(chunk.get_gl(chunk.find_gl_idx("gx"))) == 0);
    }
}

TEST_CASE("CodeGen: comparisons, logic and temp register reuse",
          "[codegen][binary][randomized]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);

    SECTION("Generates expected opcodes for all comparison and logic ops") {
        const std::array<std::pair<std::string, Opcode>, 8> ops = {{
            {"==", Opcode::EQ},
            {"!=", Opcode::NEQ},
            {"<", Opcode::LT},
            {">", Opcode::GT},
            {"<=", Opcode::LE},
            {">=", Opcode::GE},
            {"&&", Opcode::AND},
            {"||", Opcode::OR},
        }};

        for (const auto& [lex, expected_op] : ops) {
            const std::string code =
                "int meow() { int a = 5; int b = 10; int r = a " + lex +
                " b; return r; }";
            CAPTURE(lex, code);
            auto  chunk = compile_source(code);
            auto& bc = chunk.byte_code;

            // 0: LOAD_CONST 0, 5
            // 1: LOAD_CONST 1, 10
            // 2: <OP> 2, 0, 1
            REQUIRE(bc.get_size() >= 3);
            CHECK(bc.get_ins(2).opcode == expected_op);
            CHECK(bc.get_ins(2).rd == 2);
            CHECK(bc.get_ins(2).rs1 == 0);
            CHECK(bc.get_ins(2).rs2 == 1);
        }
    }

    SECTION("Repeated complex expressions reuse temporary registers") {
        std::string code = "int meow() {\n"
                           "    int a = 10;\n"
                           "    int b = 20;\n"
                           "    int res = 0;\n";
        // 40 переприсваиваний со сложными подвыражениями: без сброса next_reg
        // это давно бы вылетело за предел в 32 регистра
        for (int i = 0; i < 40; ++i) {
            const int x = draw_int(rng, 0, 255);
            const int y = draw_int(rng, 0, 255);
            code += "    res = a <= " + std::to_string(x) + " && b > " +
                    std::to_string(y) + " || a != b;\n";
        }
        code += "    return res;\n}\n";

        CAPTURE(seed, code);
        REQUIRE_NOTHROW(compile_source(code));
    }
}

TEST_CASE("CodeGen: char literals and function calls",
          "[codegen][char][call]") {
    SECTION("Char literal emits LOAD_CONST with ASCII code") {
        auto  chunk = compile_source("char meow() { char c = 'Z'; return c; }");
        auto& bc = chunk.byte_code;

        REQUIRE(bc.get_size() == 3);
        CHECK(bc.get_ins(0).opcode == Opcode::LOAD_CONST);
        CHECK(bc.get_ins(0).rd == 0);
        CHECK(bc.get_ins(0).rs1 == static_cast<uint8_t>('Z'));
        CHECK(bc.get_ins(1).opcode == Opcode::RET);
        CHECK(bc.get_ins(2).opcode == Opcode::HALT);
    }

    SECTION("Standalone function call emits ARG and CALL_DISCARD") {
        const std::string code =
            "void helper(int a) { int b = a + 1; }\n"
            "int meow() { int x = 5; helper(x); return x; }\n";
        auto  chunk = compile_source(code);
        auto& bc = chunk.byte_code;

        REQUIRE(bc.find_func("helper").has_value());
        REQUIRE(bc.find_func("meow").has_value());

        const size_t meow_start = *bc.find_func("meow");
        CHECK(bc.get_ins(meow_start + 0).opcode == Opcode::LOAD_CONST);
        CHECK(bc.get_ins(meow_start + 1).opcode == Opcode::ARG);
        CHECK(bc.get_ins(meow_start + 2).opcode == Opcode::CALL_DISCARD);
        CHECK(bc.get_ins(meow_start + 2).rs1 == *bc.find_func("helper"));
    }
}

TEST_CASE("CodeGen: randomized bytecode invariants on expressions and calls",
          "[codegen][randomized][invariants]") {
    const auto seed = Catch::getSeed();
    Random     rng(seed);
    const std::array<std::string, 12> ops = {
        "+", "-", "*", "/", "==", "!=", "<", ">", "<=", ">=", "&&", "||"};

    for (int trial = 0; trial < 80; ++trial) {
        const int arg_cnt = draw_int(rng, 1, 4);
        std::string helper_params;
        for (int i = 0; i < arg_cnt; ++i) {
            if (i > 0) helper_params += ", ";
            helper_params += "int p" + std::to_string(i);
        }

        std::string code =
            "void helper(" + helper_params + ") { int h = p0 + 1; }\n"
            "int meow() {\n";

        const int var_cnt = draw_int(rng, arg_cnt, 8);
        for (int i = 0; i < var_cnt; ++i) {
            code += "    int v" + std::to_string(i) + " = " +
                    std::to_string(draw_int(rng, 1, 200)) + ";\n";
        }

        const int expr_cnt = draw_int(rng, 3, 12);
        for (int e = 0; e < expr_cnt; ++e) {
            const int dst = draw_int(rng, 0, var_cnt - 1);
            const int terms = draw_int(rng, 2, 5);
            code += "    v" + std::to_string(dst) + " = ";
            for (int t = 0; t < terms; ++t) {
                if (t > 0) {
                    code += " " + ops[draw_int(rng, 0, static_cast<int>(ops.size()) - 1)] + " ";
                }
                if (draw_int(rng, 0, 1) == 0) {
                    code += "v" + std::to_string(draw_int(rng, 0, var_cnt - 1));
                } else {
                    code += std::to_string(draw_int(rng, 1, 100));
                }
            }
            code += ";\n";
        }

        code += "    helper(";
        for (int i = 0; i < arg_cnt; ++i) {
            if (i > 0) code += ", ";
            code += "v" + std::to_string(i);
        }
        code += ");\n    return v0;\n}\n";

        CAPTURE(seed, trial, code);
        auto  chunk = compile_source(code);
        auto& bc = chunk.byte_code;

        REQUIRE(bc.get_size() > 0);
        CHECK(bc.get_last_ins()->opcode == Opcode::HALT);
        REQUIRE(bc.find_func("helper").has_value());
        REQUIRE(bc.find_func("meow").has_value());

        int call_count = 0;
        for (size_t i = 0; i < bc.get_size(); ++i) {
            const auto ins = bc.get_ins(i);
            switch (ins.opcode) {
                case Opcode::ADD: case Opcode::SUB: case Opcode::MUL: case Opcode::DIV:
                case Opcode::EQ:  case Opcode::NEQ: case Opcode::LT:  case Opcode::GT:
                case Opcode::LE:  case Opcode::GE:  case Opcode::AND: case Opcode::OR:
                    CHECK(ins.rd < 32);
                    CHECK(ins.rs1 < 32);
                    CHECK(ins.rs2 < 32);
                    break;
                case Opcode::MOV:
                    CHECK(ins.rd < 32);
                    CHECK(ins.rs1 < 32);
                    break;
                case Opcode::LOAD_CONST:
                case Opcode::ARG:
                case Opcode::RET:
                    CHECK(ins.rd < 32);
                    break;
                case Opcode::CALL_DISCARD:
                    CHECK(ins.rs1 == *bc.find_func("helper"));
                    call_count++;
                    break;
                default:
                    break;
            }
        }
        CHECK(call_count == 1);
    }
}

TEST_CASE("CodeGen: bitwise and unary operators",
          "[codegen][bitwise][unary]") {
    SECTION("Generates BIT_AND, BIT_OR, BIT_XOR for &, |, ^") {
        const auto ops = std::to_array<std::pair<std::string, Opcode>>({
            {"&", Opcode::BIT_AND},
            {"|", Opcode::BIT_OR},
            {"^", Opcode::BIT_XOR},
        });

        for (const auto& [lex, expected_op] : ops) {
            const std::string code =
                "int meow() { int a = 5; int b = 10; int r = a " + lex +
                " b; return r; }";
            auto  chunk = compile_source(code);
            auto& bc = chunk.byte_code;

            REQUIRE(bc.get_size() >= 3);
            CHECK(bc.get_ins(2).opcode == expected_op);
            CHECK(bc.get_ins(2).rd == 2);
            CHECK(bc.get_ins(2).rs1 == 0);
            CHECK(bc.get_ins(2).rs2 == 1);
        }
    }

    SECTION("Generates BIT_NOT for unary ~") {
        auto  chunk = compile_source("int meow() { int a = 5; int r = ~a; return r; }");
        auto& bc = chunk.byte_code;

        REQUIRE(bc.get_size() >= 2);
        CHECK(bc.get_ins(1).opcode == Opcode::BIT_NOT);
        CHECK(bc.get_ins(1).rd == 1);
        CHECK(bc.get_ins(1).rs1 == 0);
    }
}