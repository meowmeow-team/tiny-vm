#include "../include/lexer.hpp"

#include <cctype>
#include <cstdint>
#include <fstream>
#include <string>

#include "../../core/exception.hpp"

Lexer::Lexer() : holder(), files_lexed(0) {}

std::vector<Token> Lexer::load_file(const std::string& path) {
    if (path.empty()) throw vm::io_error("file path is empty");

    check_for_meow(path);

    std::ifstream file(path);
    if (!file.is_open()) throw vm::io_error("unable to open file: " + path);

    std::vector<Token> res{};

    uint32_t row = 0;
    uint32_t abs = 0;

    std::string line;
    while (std::getline(file, line)) {
        row++;
        uint32_t pos = 0;

        while (pos < line.size()) {
            const char c = line[pos];
            if (std::isspace(static_cast<unsigned char>(c))) {
                pos++;
                abs++;
                continue;
            }

            if (c == '/' && pos + 1 < line.size() && line[pos + 1] == '/'){
                abs += static_cast<uint32_t>(line.size() - pos);
                break;
            }

            TokenType lhs = holder.is_symbol(c);

            if (lhs == TokenType::OPERATOR || lhs == TokenType::SYMBOL_ASSIGN) {
                const char next =
                    (pos + 1 < line.size()) ? line[pos + 1] : '\0';
                const bool is_two_char =
                    ((c == '=' || c == '!' || c == '<' || c == '>') &&
                     next == '=') ||
                    (c == '&' && next == '&') || (c == '|' && next == '|');

                if (is_two_char) {
                    res.emplace_back(TokenType::OPERATOR,
                                     Position{abs, row, pos + 1},
                                     line.substr(pos, 2));
                    pos += 2;
                    abs += 2;
                } else {
                    res.emplace_back(lhs, Position{abs, row, pos + 1},
                                     std::string(1, c));
                    pos++;
                    abs++;
                }
                continue;
            }

            if (lhs == TokenType::STRING_SYMBOL) {
                res.emplace_back(TokenType::STRING_SYMBOL,
                                 Position{abs, row, pos + 1}, "\"");
                pos++;
                abs++;

                const uint32_t start = pos;
                while (pos < line.size() && line[pos] != '"') {
                    pos++;
                }
                if (pos >= line.size()) {
                    throw vm::tokenizing_error("unclosed string literal", "\"");
                }

                if (pos > start) {
                    res.emplace_back(TokenType::STRING_LITERAL,
                                     Position{abs, row, start + 1},
                                     line.substr(start, pos - start));
                    abs += pos - start;
                }

                res.emplace_back(TokenType::STRING_SYMBOL,
                                 Position{abs, row, pos + 1}, "\"");
                pos++;
                abs++;
                continue;
            }

            if (lhs == TokenType::CHAR_LITERAL) {
                if (pos + 2 < line.size() && line[pos + 2] == '\'' && line[pos + 1] != '\'') {
                    res.emplace_back(TokenType::CHAR_LITERAL,
                                     Position{abs, row, pos + 1},
                                     line.substr(pos, 3));
                    pos += 3;
                    abs += 3;
                    continue;
                }
                throw vm::tokenizing_error("bad char literal",
                                           line.substr(pos, 3).c_str());
            }

            if (lhs != TokenType::UNKNOWN) {
                // bro this is kinda crazy symbol
                res.emplace_back(lhs, Position{abs, row, pos + 1},
                                 std::string(1, c));
                pos++;
                abs++;
                continue;
            }

            uint32_t start = pos;
            while (pos < line.size()) {
                const char cur = line[pos];
                if (std::isspace(static_cast<unsigned char>(cur)) ||
                    holder.is_symbol(cur) != TokenType::UNKNOWN) {
                    break;
                }
                pos++;
            }

            // end of whole word
            std::string word = line.substr(start, pos - start);
            auto        type = holder.is_keyword(word);
            if (type == TokenType::UNKNOWN) {
                throw vm::tokenizing_error("unknown type of lexeme",
                                           word.c_str());
            }

            res.emplace_back(type, Position{abs, row, start + 1},
                             std::move(word));
            abs += pos - start;
        }

        abs++;
    }

    files_lexed++;
    return res;
}

size_t Lexer::get_files_lexed() const noexcept { return files_lexed; }

void Lexer::check_for_meow(const std::string& path) {
    static const std::string suffix = ".meow";
    if (path.size() < suffix.size() ||
        path.compare(path.size() - suffix.size(), suffix.size(), suffix) != 0)
        throw vm::io_error("WHERE IS .MEOW");
}