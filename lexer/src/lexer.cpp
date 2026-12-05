#include "../include/lexer.hpp"

#include <cctype>
#include <fstream>
#include <string>

#include "../../core/exception.hpp"

namespace {
bool is_op_char(unsigned char ch) noexcept {
    switch (ch) {
        case '=':
        case '+':
        case '-':
        case '*':
        case '/':
        case '<':
        case '>':
        case '!':
        case '&':
        case '|':
            return true;
        default:
            return false;
    }
}
}  // namespace

Lexer::Lexer() : holder(), files_lexed(0) {}

std::vector<Token> Lexer::load_file(const std::string& path) {
    if (path.empty()) throw vm::io_error("file path is empty");

    const std::string suffix = ".meow";
    if (path.size() < suffix.size() ||
        path.compare(path.size() - suffix.size(), suffix.size(), suffix) != 0) {
        throw vm::io_error("WHERE IS .MEOW");
    }

    std::ifstream file(path);
    if (!file.is_open()) throw vm::io_error("unable to open file: " + path);

    std::vector<Token> res{};

    size_t   row = 0;
    uint32_t abs = 0;

    bool        is_str = false;
    std::string str;

    std::string line;
    while (std::getline(file, line)) {
        row++;
        size_t pos = 0;

        while (pos < line.size()) {
            const unsigned char c = static_cast<unsigned char>(line[pos]);

            if (!is_str && std::isspace(c)) {
                pos++;
                abs++;
                continue;
            }

            if (!is_str && c == '/' && pos + 1 < line.size() &&
                line[pos + 1] == '/') {
                break;
            }

            if (c == '"' || c == '\'' || (!is_str && holder.is_symbol(line[pos]))) {
                if (c == '"') is_str = !is_str;
                if (c == '\'') {
                    if (pos + 2 < line.size() && line[pos + 2] == '\'') {
                        res.push_back({TokenType::CHAR_LITERAL,
                                       {abs, static_cast<uint32_t>(row), static_cast<uint32_t>(pos + 1)},
                                       line.substr(pos, 3)}); 
                        pos += 3;
                        abs += 3;
                        continue;
                    } else {
                        throw vm::tokenizing_error("bad char literal", line.substr(pos, 3).c_str());
                    }
                }
                res.push_back({holder.find(line[pos]),
                               {abs, static_cast<uint32_t>(row),
                                static_cast<uint32_t>(pos + 1)},
                               std::string(1, line[pos])});
                pos++;
                abs++;
                continue;
            }

            if (!is_str && is_op_char(c)) {
                const char next =
                    (pos + 1 < line.size()) ? line[pos + 1] : '\0';
                size_t    len = 1;
                TokenType tok_type = TokenType::OPERATOR;

                switch (c) {
                    case '=':
                        if (next == '=') {
                            len = 2;
                        } else {
                            tok_type = TokenType::SYMBOL_ASSIGN;
                        }
                        break;
                    case '!':
                        if (next == '=') {
                            len = 2;
                        } else {
                            throw vm::tokenizing_error("unknown lexeme: ", "!");
                        }
                        break;
                    case '<':
                    case '>':
                        if (next == '=') len = 2;
                        break;
                    case '&':
                        if (next == '&') {
                            len = 2;
                        } else {
                            throw vm::tokenizing_error("unknown lexeme: ", "&");
                        }
                        break;
                    case '|':
                        if (next == '|') {
                            len = 2;
                        } else {
                            throw vm::tokenizing_error("unknown lexeme: ", "|");
                        }
                        break;
                    case '+':
                    case '-':
                    case '*':
                    case '/':
                        break;
                }

                res.push_back({tok_type,
                               {abs, static_cast<uint32_t>(row),
                                static_cast<uint32_t>(pos + 1)},
                               line.substr(pos, len)});
                pos += len;
                abs += static_cast<uint32_t>(len);
                continue;
            }

            const size_t start = pos;
            while (pos < line.size()) {
                const unsigned char ch = static_cast<unsigned char>(line[pos]);
                if (!is_str) {
                    if (std::isspace(ch) || holder.is_symbol(line[pos]) ||
                        is_op_char(ch)) {
                        break;
                    }
                } else {
                    if (line[pos] == '"') {
                        str = line.substr(start, pos - start);
                        break;
                    }
                }
                pos++;
            }

            if (is_str && pos >= line.size()) {
                throw vm::tokenizing_error("unclosed string literal", "\"");
            }

            if (!str.empty()) {
                res.push_back({TokenType::STRING_LITERAL,
                               {abs, static_cast<uint32_t>(row),
                                static_cast<uint32_t>(start + 1)},
                               str});
                str.clear();
                abs += static_cast<uint32_t>(pos - start);
                continue;
            }

            std::string word = line.substr(start, pos - start);
            const auto  type = holder.find(word);
            if (type == TokenType::UNKNOWN) {
                throw vm::tokenizing_error("unknown lexeme: ", word.c_str());
            }

            res.push_back({type,
                           {abs, static_cast<uint32_t>(row),
                            static_cast<uint32_t>(start + 1)},
                           std::move(word)});

            abs += static_cast<uint32_t>(pos - start);
        }

        if (is_str) {
            throw vm::tokenizing_error("unclosed string literal", "\"");
        }

        abs++;
    }

    files_lexed++;
    return res;
}

size_t Lexer::get_files_lexed() const noexcept { return files_lexed; }