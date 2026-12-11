#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators_all.hpp>
#include <catch2/catch_get_random_seed.hpp>
#include <array>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>

#include "exception.hpp"
#include "lexer.hpp"
#include "type_holder.hpp"

struct LexerTempFile {
    std::string path;
    LexerTempFile(const std::string& name, const std::string& data)
        : path(name) {
        std::ofstream f(path);
        f << data;
    }
    ~LexerTempFile() {
        if (std::filesystem::exists(path)) {
            std::filesystem::remove(path);
        }
    }
};

static std::string generate_random_identifier(std::mt19937_64& rng,
                                              size_t           len) {
    static const char alphabet[] =
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    std::uniform_int_distribution<size_t> dist(0, sizeof(alphabet) - 2);
    std::string                           s;
    s.reserve(len);
    for (size_t i = 0; i < len; ++i) {
        s.push_back(alphabet[dist(rng)]);
    }
    return s;
}

TEST_CASE("Lexer: TypeHolder randomized tests", "[lexer][type_holder]") {
    std::mt19937_64 rng(42);

    SECTION("Random pure digits are always classified as NUMBER") {
        for (int i = 0; i < 150; ++i) {
            uint64_t    val = rng();
            std::string num_str = std::to_string(val);
            CHECK(TypeHolder::find(num_str) == TokenType::NUMBER);
        }
    }

    SECTION("Random alphabetic words are classified as IDENTIFIER or KEYWORD") {
        for (int i = 0; i < 150; ++i) {
            std::string ident = generate_random_identifier(rng, (i % 15) + 2);
            TokenType   type = TypeHolder::find(ident);
            CHECK((type == TokenType::IDENTIFIER ||
                   type == TokenType::KEYWORD ||
                   type == TokenType::KEYWORD_TYPE ||
                   type == TokenType::KEYWORD_RET ||
                   type == TokenType::KEYWORD_CONST ||
                   type == TokenType::KEYWORD_MURRSPACE));
        }
    }

    SECTION("Fuzzing all 256 byte characters on is_symbol and find") {
        for (int c = 0; c < 256; ++c) {
            char ch = static_cast<char>(c);
            REQUIRE_NOTHROW(TypeHolder::is_symbol(ch));
            REQUIRE_NOTHROW(TypeHolder::find(ch));
        }
    }
}

TEST_CASE("Lexer: File parsing with random combinations", "[lexer]") {
    Lexer lexer;

    SECTION("Randomized variable declarations parsing") {
        std::mt19937_64 rng(999);
        std::string     code;
        int             declarations_count = 50;

        for (int i = 0; i < declarations_count; ++i) {
            std::string var_name = "var" + generate_random_identifier(rng, 5);
            uint32_t    val = rng() % 10000;
            code += "int " + var_name + " = " + std::to_string(val) + ";\n";
        }

        LexerTempFile tf("random_vars.meow", code);
        auto          tokens = lexer.load_file(tf.path);

        REQUIRE(tokens.size() == declarations_count * 5);

        for (int i = 0; i < declarations_count; ++i) {
            size_t base = i * 5;
            CHECK(tokens[base + 0].get_type() == TokenType::KEYWORD_TYPE);
            CHECK(tokens[base + 1].get_type() == TokenType::IDENTIFIER);
            CHECK(tokens[base + 2].get_type() == TokenType::SYMBOL_ASSIGN);
            CHECK(tokens[base + 3].get_type() == TokenType::NUMBER);
            CHECK(tokens[base + 4].get_type() == TokenType::SEMICOLON);
        }
    }

    SECTION("Comments and operators / and * parsing") {
        std::string code =
            "int a = 1; // standard comment to end of line\n"
            "int b = 2 * 3; // expression with multiplication\n"
            "int c = 4 / 2;\n";

        LexerTempFile tf("comments.meow", code);
        auto          tokens = lexer.load_file(tf.path);

        REQUIRE(tokens.size() == 19);

        CHECK(tokens[4].get_lexeme() == ";");

        CHECK(tokens[5].get_lexeme() == "int");
        CHECK(tokens[8].get_lexeme() == "2");
        CHECK(tokens[9].get_type() == TokenType::OPERATOR);
        CHECK(tokens[9].get_lexeme() == "*");
        CHECK(tokens[11].get_lexeme() == ";");

        CHECK(tokens[12].get_lexeme() == "int");
        CHECK(tokens[15].get_lexeme() == "4");
        CHECK(tokens[16].get_type() == TokenType::OPERATOR);
        CHECK(tokens[16].get_lexeme() == "/");
        CHECK(tokens[18].get_lexeme() == ";");
    }

    SECTION("Random whitespace padding stability") {
        std::mt19937_64                    rng(777);
        std::uniform_int_distribution<int> spaces(1, 10);

        std::string code;
        for (int i = 0; i < 20; ++i) {
            code += std::string(spaces(rng), ' ') + "int" +
                    std::string(spaces(rng), '\t') + "x" + std::to_string(i) +
                    std::string(spaces(rng), ' ') + ";" + "\n";
        }

        LexerTempFile tf("spaces.meow", code);
        auto          tokens = lexer.load_file(tf.path);

        REQUIRE(tokens.size() == 60);
    }

    SECTION("Tokenizing error on invalid random symbols") {
        std::vector<std::string> invalid_symbols = {"@", "#", "`", "§"};
        for (const auto& sym : invalid_symbols) {
            std::string   code = "int x = " + sym + ";";
            LexerTempFile tf("invalid.meow", code);
            REQUIRE_THROWS_AS(lexer.load_file(tf.path), vm::tokenizing_error);
        }
    }
    SECTION("Non-.meow file extension throws io_error") {
        LexerTempFile tf("wrong_ext.txt", "int a = 1;");
        REQUIRE_THROWS_AS(lexer.load_file(tf.path), vm::io_error);
        REQUIRE_THROWS_AS(lexer.load_file("short"), vm::io_error);
        REQUIRE_THROWS_AS(lexer.load_file(""), vm::io_error);
    }
    SECTION("Unclosed string literal throws tokenizing_error") {
        LexerTempFile tf1("unclosed1.meow", "int a = \"hello\nint b = 1;");
        REQUIRE_THROWS_AS(lexer.load_file(tf1.path), vm::tokenizing_error);

        LexerTempFile tf2("unclosed2.meow", "int a = \"");
        REQUIRE_THROWS_AS(lexer.load_file(tf2.path), vm::tokenizing_error);
    }
    SECTION("Compact operators without whitespace (<=, >=, ==, !=, &&, ||)") {
        const std::string code = "int c=a<=10&&b!=0||x>=5;";
        LexerTempFile     tf("compact_ops.meow", code);
        auto              tokens = lexer.load_file(tf.path);

        REQUIRE(tokens.size() == 15);
        CHECK(tokens[2].get_type() == TokenType::SYMBOL_ASSIGN);
        CHECK(tokens[2].get_lexeme() == "=");
        CHECK(tokens[4].get_type() == TokenType::OPERATOR);
        CHECK(tokens[4].get_lexeme() == "<=");
        CHECK(tokens[6].get_type() == TokenType::OPERATOR);
        CHECK(tokens[6].get_lexeme() == "&&");
        CHECK(tokens[8].get_type() == TokenType::OPERATOR);
        CHECK(tokens[8].get_lexeme() == "!=");
        CHECK(tokens[10].get_type() == TokenType::OPERATOR);
        CHECK(tokens[10].get_lexeme() == "||");
        CHECK(tokens[12].get_type() == TokenType::OPERATOR);
        CHECK(tokens[12].get_lexeme() == ">=");
    }

    SECTION("Unary and bitwise operators (!, ~, &, |, ^) with and without spaces") {
        for (const std::string& code :
             {"int x = !a & b | c ^ ~d;", "int x=!a&b|c^~d;"}) {
            LexerTempFile tf("bitwise_ops.meow", code);
            auto          tokens = lexer.load_file(tf.path);

            REQUIRE(tokens.size() == 13);
            CHECK(tokens[3].get_type() == TokenType::OPERATOR);
            CHECK(tokens[3].get_lexeme() == "!");
            CHECK(tokens[5].get_type() == TokenType::OPERATOR);
            CHECK(tokens[5].get_lexeme() == "&");
            CHECK(tokens[7].get_type() == TokenType::OPERATOR);
            CHECK(tokens[7].get_lexeme() == "|");
            CHECK(tokens[9].get_type() == TokenType::OPERATOR);
            CHECK(tokens[9].get_lexeme() == "^");
            CHECK(tokens[10].get_type() == TokenType::OPERATOR);
            CHECK(tokens[10].get_lexeme() == "~");
        }
    }

    SECTION("String literals preserve spaces, operators and comment slashes") {
        const std::string code = "int s = \"a<=b && c!=0; // ok\";";
        LexerTempFile     tf("str_ops.meow", code);
        auto              tokens = lexer.load_file(tf.path);

        REQUIRE(tokens.size() == 7);
        CHECK(tokens[3].get_type() == TokenType::STRING_SYMBOL);
        CHECK(tokens[4].get_type() == TokenType::STRING_LITERAL);
        CHECK(tokens[4].get_lexeme() == "a<=b && c!=0; // ok");
        CHECK(tokens[5].get_type() == TokenType::STRING_SYMBOL);
    }
    SECTION("Valid char literals including digits, spaces and punctuation") {
        const std::string code =
            "char a = 'A'; char z = 'z'; char sp = ' '; char op = '+'; return '0';";
        LexerTempFile tf("char_valid.meow", code);
        auto          tokens = lexer.load_file(tf.path);

        REQUIRE(tokens.size() == 23);
        CHECK(tokens[3].get_type() == TokenType::CHAR_LITERAL);
        CHECK(tokens[3].get_lexeme() == "'A'");
        CHECK(tokens[8].get_lexeme() == "'z'");
        CHECK(tokens[13].get_lexeme() == "' '");
        CHECK(tokens[18].get_lexeme() == "'+'");
        CHECK(tokens[21].get_type() == TokenType::CHAR_LITERAL);
        CHECK(tokens[21].get_lexeme() == "'0'");
    }

    SECTION("Invalid char literals throw tokenizing_error") {
        for (const std::string& bad : {
                 "char c = '';",
                 "char c = 'ab';",
                 "char c = 'a;",
                 "char c = '",
             }) {
            LexerTempFile tf("char_bad.meow", bad);
            REQUIRE_THROWS_AS(lexer.load_file(tf.path), vm::tokenizing_error);
        }
    }
}

TEST_CASE("Lexer: randomized token streams, positions and char literals",
          "[lexer][randomized]") {
    const auto      seed = Catch::getSeed();
    std::mt19937_64 rng(seed);
    Lexer           lexer;

    const std::array<std::string, 12> ops = {
        "+", "-", "*", "/", "==", "!=", "<", ">", "<=", ">=", "&&", "||"};

    for (int trial = 0; trial < 80; ++trial) {
        std::string                   code;
        std::vector<TokenType>        expected_types;
        std::vector<std::string>      expected_lexemes;
        std::vector<uint32_t>         expected_rows;

        const uint32_t lines = static_cast<uint32_t>((rng() % 12) + 1);
        for (uint32_t row = 1; row <= lines; ++row) {
            const bool compact = (rng() % 2 == 0);
            const std::string sp = compact ? "" : " ";
            const std::string var = "id_" + std::to_string(row) + "_" +
                                    std::to_string(rng() % 1000);

            if (rng() % 3 == 0) {
                const char ch = static_cast<char>('A' + (rng() % 26));
                const std::string lit = std::string("'") + ch + "'";
                code += "char " + var + sp + "=" + sp + lit + ";";

                expected_types.insert(expected_types.end(),
                                      {TokenType::KEYWORD_TYPE,
                                       TokenType::IDENTIFIER,
                                       TokenType::SYMBOL_ASSIGN,
                                       TokenType::CHAR_LITERAL,
                                       TokenType::SEMICOLON});
                expected_lexemes.insert(expected_lexemes.end(),
                                        {"char", var, "=", lit, ";"});
                expected_rows.insert(expected_rows.end(), 5, row);
            } else {
                const std::string n1 = std::to_string(rng() % 500);
                const std::string n2 = std::to_string(rng() % 500);
                const auto&       op = ops[rng() % ops.size()];
                code += "int " + var + sp + "=" + sp + n1 + sp + op + sp + n2 +
                        ";";

                expected_types.insert(expected_types.end(),
                                      {TokenType::KEYWORD_TYPE,
                                       TokenType::IDENTIFIER,
                                       TokenType::SYMBOL_ASSIGN,
                                       TokenType::NUMBER, TokenType::OPERATOR,
                                       TokenType::NUMBER,
                                       TokenType::SEMICOLON});
                expected_lexemes.insert(expected_lexemes.end(),
                                        {"int", var, "=", n1, op, n2, ";"});
                expected_rows.insert(expected_rows.end(), 7, row);
            }

            if (rng() % 2 == 0) {
                code += " // comment " + std::to_string(rng() % 999);
            }
            code += "\n";
        }

        CAPTURE(seed, trial, code);
        LexerTempFile tf("rand_stream.meow", code);
        const auto    tokens = lexer.load_file(tf.path);

        REQUIRE(tokens.size() == expected_types.size());
        uint32_t prev_abs = 0;
        for (size_t i = 0; i < tokens.size(); ++i) {
            CHECK(tokens[i].get_type() == expected_types[i]);
            CHECK(tokens[i].get_lexeme() == expected_lexemes[i]);
            CHECK(tokens[i].get_pos().row == expected_rows[i]);
            CHECK(tokens[i].get_pos().column >= 1);
            if (i > 0) {
                CHECK(tokens[i].get_pos().abs > prev_abs);
            }
            prev_abs = tokens[i].get_pos().abs;
        }
    }
}