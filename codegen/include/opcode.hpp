#pragma once

#include <cstdint>
#include <istream>
#include <string>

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
    MOV,         // hueta 1 (copy from one reg to another)
    LOAD,        // hueta 2 (idk why, maybe for future heap objects)
    LOAD_CONST,  // hueta 3 (i guess for const variables like literals)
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
    PUTC,
    HALT,
    // bitwise
    BIT_AND,  // &
    BIT_OR,   // |
    BIT_XOR,  // ^
    BIT_NOT,  // ~
};

namespace opcode {

std::string opcode_to_str(Opcode opcode);

}
