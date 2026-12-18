#pragma once

#include <cstdint>
#include <istream>
#include <optional>
#include <string>
#include <string_view>

enum class Opcode : uint8_t {
    // math
    ADD,
    SUB,
    MUL,
    DIV,
    // comparisons
    EQ,   // ==
    NEQ,  // !=
    LT,   // <
    GT,   // >
    LE,   // <=
    GE,   // >=
    // logic
    AND,  // &&
    OR,   // ||
    // memory
    MOV,         // copy value from one register to another
    LOAD,        // reserved for future heap/memory load
    LOAD_CONST,  // load 8-bit immediate constant into register
    LOAD_GL,     // load global variable into register
    STORE_GL,    // store register into global variable
    ARG,         // for function calls (local)
    ARG_GL,      // for function calls (global obviously)
    ARG_CONST,   // for func calls (const values)
    // transitions
    JMP,
    JMP_IF_FALSE,
    // other
    CALL,          // with any assign operation to result of func
    CALL_DISCARD,  // without any assign operation to result of func
    RET,
    PRINT,
    INPUT,
    HALT,
    // bitwise
    BIT_AND,  // &
    BIT_OR,   // |
    BIT_XOR,  // ^
    BIT_NOT,  // ~
};

namespace opcode {

std::string           opcode_to_str(Opcode opcode);
std::optional<Opcode> str_to_opcode(std::string_view name) noexcept;

}
