#pragma once

#include <string_view>
#include <unordered_map>
#include <unordered_set>

#include "token_type.hpp"

class TypeHolder {
   public:
    static TokenType is_keyword(std::string_view word) noexcept;
    static TokenType is_symbol(char c) noexcept;

    static TokenType find(std::string_view word) noexcept;
    static TokenType find(char c) noexcept;

   private:
    static const std::unordered_map<std::string_view, TokenType> keywords;
    static const std::unordered_map<char, TokenType>             symbols;
};
