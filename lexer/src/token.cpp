#include "../include/token.hpp"

#include <algorithm>
#include <fstream>
#include <unordered_map>

Token::Token(TokenType type, const Position& pos, const std::string& lexeme)
    : type(type), pos(pos), lexeme(lexeme) {}

TokenType Token::get_type() const noexcept { return type; }

const Position& Token::get_pos() const noexcept { return pos; }

const std::string& Token::get_lexeme() const noexcept { return lexeme; }

std::ostream& operator<<(std::ostream& out, const Token& token) noexcept {
    out << "Token[Type: " << Token::type_to_str(token.type)
        << ", Position: " << token.pos.abs << ":" << token.pos.row << ":"
        << token.pos.column << ", Lexeme: " << "'" << token.lexeme << "'"
        << "]";

    return out;
}

std::string Token::type_to_str(TokenType type) noexcept {
    static std::unordered_map<TokenType, const char*> map = {
        {TokenType::KEYWORD, "KEYWORD"},
        {TokenType::KEYWORD_TYPE, "KEYWORD_TYPE"},
        {TokenType::KEYWORD_RET, "KEYWORD_RET"},
        {TokenType::KEYWORD_MURRSPACE, "KEYWORD_MURRSPACE"},
        {TokenType::IDENTIFIER, "IDENTIFIER"},
        {TokenType::OPERATOR, "OPERATOR"},
        {TokenType::NUMBER, "NUMBER"},
        {TokenType::LINE_COMMENT, "LINE_COMMENT"},
        {TokenType::SYMBOL, "SYMBOL"},
        {TokenType::SYMBOL_IDX_LEFT, "SYMBOL_IDX_LEFT"},
        {TokenType::SYMBOL_IDX_RIGHT, "SYMBOL_IDX_RIGHT"},
        {TokenType::SYMBOL_ASSIGN, "SYMBOL_ASSIGN"},
        {TokenType::MURRSPACE_SYMBOL, "MURRSPACE_SYMBOL"},
        {TokenType::STRING_SYMBOL, "STRING_SYMBOL"},
        {TokenType::STRING_LITERAL, "STRING_LITERAL"},
        {TokenType::CHAR_LITERAL, "CHAR_LITERAL"},
        {TokenType::DOT, "DOT"},
        {TokenType::SEMICOLON, "SEMICOLON"},
        {TokenType::UNKNOWN, "UNKNOWN"}};

    auto it = map.find(type);
    if (it == map.end()) return "UNKNOWN";

    return it->second;
}

TokenType Token::str_to_type(const std::string& s) noexcept {
    if (s.empty()) return TokenType::UNKNOWN;
    std::string str = s;
    std::transform(s.begin(), s.end(), str.begin(), ::toupper);

    static std::unordered_map<std::string_view, TokenType> map = {
        {"KEYWORD", TokenType::KEYWORD},
        {"KEYWORD_TYPE", TokenType::KEYWORD_TYPE},
        {"KEYWORD_RET", TokenType::KEYWORD_RET},
        {"KEYWORD_MURRSPACE", TokenType::KEYWORD_MURRSPACE},
        {"IDENTIFIER", TokenType::IDENTIFIER},
        {"OPERATOR", TokenType::OPERATOR},
        {"NUMBER", TokenType::NUMBER},
        {"LINE_COMMENT", TokenType::LINE_COMMENT},
        {"SYMBOL", TokenType::SYMBOL},
        {"SYMBOL_IDX_LEFT", TokenType::SYMBOL_IDX_LEFT},
        {"SYMBOL_IDX_RIGHT", TokenType::SYMBOL_IDX_RIGHT},
        {"SYMBOL_ASSIGN", TokenType::SYMBOL_ASSIGN},
        {"MURRSPACE_SYMBOL", TokenType::MURRSPACE_SYMBOL},
        {"STRING_SYMBOL", TokenType::STRING_SYMBOL},
        {"CHAR_LITERAL", TokenType::CHAR_LITERAL},
        {"STRING_LITERAL", TokenType::STRING_LITERAL},
        {"CHAR_LITERAL", TokenType::CHAR_LITERAL},
        {"DOT", TokenType::DOT},
        {"SEMICOLON", TokenType::SEMICOLON},
        {"UNKNOWN", TokenType::UNKNOWN}};

    auto it = map.find(str);
    if (it == map.end()) return TokenType::UNKNOWN;

    return it->second;
}
