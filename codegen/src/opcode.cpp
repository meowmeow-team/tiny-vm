#include "../include/opcode.hpp"

#include <unordered_map>

#include "../../core/exception.hpp"

std::string opcode::opcode_to_str(Opcode opcode) {
    static std::unordered_map<Opcode, std::string> map = {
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
        {Opcode::ARG, "ARG"},
        {Opcode::ARG_GL, "ARG_GL"},
        {Opcode::ARG_CONST, "ARG_CONST"},
        {Opcode::JMP, "JMP"},
        {Opcode::JMP_IF_FALSE, "JMP_IF_FALSE"},
        {Opcode::CALL, "CALL"},
        {Opcode::CALL_DISCARD, "CALL_DISCARD"},
        {Opcode::RET, "RET"},
        {Opcode::PRINT, "PRINT"},
        {Opcode::PUTC, "PUTC"},
        {Opcode::HALT, "HALT"},
        {Opcode::BIT_AND, "BIT_AND"},
        {Opcode::BIT_OR, "BIT_OR"},
        {Opcode::BIT_XOR, "BIT_XOR"},
        {Opcode::BIT_NOT, "BIT_NOT"}};

    auto it = map.find(opcode);
    if (it == map.end()) throw vm::codegen_error("failed to find opcode str");

    return it->second;
}
