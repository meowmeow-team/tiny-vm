#include "../include/lexer.hpp"

#include <cctype>
#include <fstream>
#include <iostream>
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
            if (std::isspace(c)) {
                pos++;
                abs++;
                continue;
            }

            if (c == '/' && pos + 1 < line.size() && line[pos + 1] == '/')
                break;

            TokenType lhs = holder.is_symbol(c);
            if (lhs != TokenType::UNKNOWN && lhs != TokenType::OPERATOR &&
                lhs != TokenType::STRING_SYMBOL &&
                lhs != TokenType::CHAR_LITERAL) {
                // bro this is kinda crazy symbol
                Token token{
                    lhs, {abs, row, pos + 1}, std::string(1, line[pos])};
                res.push_back(std::move(token));

                pos++;
                abs++;
                continue;
            }

            if (lhs == TokenType::OPERATOR) {
                std::string f = std::string(1, c);
                if (pos + 1 < line.size()) {
                    TokenType rhs = holder.is_symbol(line[pos + 1]);
                    if (rhs == TokenType::OPERATOR) {
                        f += line[pos + 1];
                        pos++;
                    }
                }

                Token token(lhs, {abs, row, pos + 1}, f);
                res.push_back(std::move(token));

                pos++;
                abs++;
                continue;
            }

            if (lhs == TokenType::STRING_SYMBOL ||
                lhs == TokenType::CHAR_LITERAL) {
                uint32_t start = pos;

                pos++;
                abs++;

                std::string r{};
                r.push_back(c);
                while (pos < line.size()) {
                    const char cur = line[pos];
                    auto       type = holder.is_symbol(cur);
                    if (type == TokenType::CHAR_LITERAL ||
                        type == TokenType::STRING_SYMBOL) {
                        pos++;
                        abs++;
                        break;
                    }

                    r.push_back(cur);
                    pos++;
                    abs++;
                }

                Token token(lhs, {abs, row, start + 1}, r);
                res.push_back(std::move(token));
                continue;
            }

            uint32_t start = pos;
            while (pos < line.size()) {
                const char cur = line[pos];
                if (std::isspace(cur) ||
                    holder.is_symbol(cur) != TokenType::UNKNOWN) {
                    // end of whole word

                    if (pos == start)
                        throw vm::tokenizing_error("unexpected type of symbol",
                                                   std::to_string(row).c_str());

                    std::string word = line.substr(start, pos - start);
                    auto        type = holder.is_keyword(word);
                    if (type == TokenType::UNKNOWN) {
                        std::cout << "row: " << row << " col: " << pos + 1
                                  << std::endl;
                        throw vm::tokenizing_error("unknown type of lexeme",
                                                   word.c_str());
                    }

                    Token token(type, {abs, row, start + 1}, word);
                    res.push_back(std::move(token));

                    abs += word.size();
                    break;
                }

                pos++;
            }

            continue;
        }
    }

    return res;
}

size_t Lexer::get_files_lexed() const noexcept { return files_lexed; }

void Lexer::check_for_meow(const std::string& path) {
    static const std::string suffix = ".meow";
    if (path.size() < suffix.size() ||
        path.compare(path.size() - suffix.size(), suffix.size(), suffix) != 0)
        throw vm::io_error("WHERE IS .MEOW");
}
