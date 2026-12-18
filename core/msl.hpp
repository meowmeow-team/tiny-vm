#pragma once

#include <string>
#include <unordered_map>

#include "../codegen/include/opcode.hpp"
#include "../semantic_analysis/include/symbol_table.hpp"

// Meow Standard Lib

namespace msl {

static const std::string                                     msl_name = "meow";
static const std::unordered_map<std::string, semantic::Func> funcs = {
    {"print",
     semantic::Func(semantic::VOID, semantic::FUNCTION, {semantic::INT})},
    {"putc",
     semantic::Func(semantic::VOID, semantic::FUNCTION, {semantic::INT})},
    {"input", semantic::Func(semantic::INT, semantic::FUNCTION, {})}};
static const std::unordered_map<std::string, Opcode> funcs_opcode{
    {"print", Opcode::PRINT},
    {"putc", Opcode::INPUT},
    {"input", Opcode::INPUT}};

bool           contains(const std::string& name) noexcept;
semantic::Func get(const std::string& name);
Opcode         get_opcode(const std::string& name);

};  // namespace msl
