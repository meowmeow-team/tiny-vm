#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "opcode.hpp"

namespace opcode {

enum class ArgKind : uint8_t {
    None,
    RegWrite,    // writes to register (0..31)
    RegRead,     // reads from register (0..31)
    Imm8,        // 8-bit immediate value
    GlobalIdx,   // index into Chunk::gl_pool
    CallTarget,  // entry address of a function in ByteCode
    JumpHi,      // high byte of 16-bit jump target (paired with JumpLo)
    JumpLo,      // low byte of 16-bit jump target
};

enum class FlowKind : uint8_t {
    Next,      // falls through to pc + 1
    Jump,      // unconditional jump to (rs1 << 8) | rs2
    CondJump,  // branch to (rs1 << 8) | rs2 or fall through to pc + 1
    Return,    // terminates current function frame
    Halt,      // halts VM (invalid as reachable instruction inside a function)
};

enum class ArgEffect : uint8_t {
    None,          // does not modify call argument buffer
    PushOne,       // pushes 1 value to argument buffer (max 32)
    ConsumeCall,   // consumes callee arity (all staged args) and clears buffer
    ConsumePrint,  // requires >= 1 staged arg and clears buffer
};

struct OpcodeSpec {
    Opcode           op;
    std::string_view name;
    bool             supported;
    ArgKind          rd;
    ArgKind          rs1;
    ArgKind          rs2;
    FlowKind         flow;
    ArgEffect        arg_effect;
};

inline constexpr size_t kOpcodeCount = static_cast<size_t>(Opcode::BIT_NOT) + 1;

// Single source of truth for opcode names, operand kinds, CFG & static verifier.
// Order MUST match enum class Opcode (enforced at compile time below).
inline constexpr std::array<OpcodeSpec, kOpcodeCount> kOpcodeSpecs = {{
    // math
    {Opcode::ADD, "ADD", true, ArgKind::RegWrite, ArgKind::RegRead, ArgKind::RegRead, FlowKind::Next, ArgEffect::None},
    {Opcode::SUB, "SUB", true, ArgKind::RegWrite, ArgKind::RegRead, ArgKind::RegRead, FlowKind::Next, ArgEffect::None},
    {Opcode::MUL, "MUL", true, ArgKind::RegWrite, ArgKind::RegRead, ArgKind::RegRead, FlowKind::Next, ArgEffect::None},
    {Opcode::DIV, "DIV", true, ArgKind::RegWrite, ArgKind::RegRead, ArgKind::RegRead, FlowKind::Next, ArgEffect::None},
    // comparisons
    {Opcode::EQ,  "EQ",  true, ArgKind::RegWrite, ArgKind::RegRead, ArgKind::RegRead, FlowKind::Next, ArgEffect::None},
    {Opcode::NEQ, "NEQ", true, ArgKind::RegWrite, ArgKind::RegRead, ArgKind::RegRead, FlowKind::Next, ArgEffect::None},
    {Opcode::LT,  "LT",  true, ArgKind::RegWrite, ArgKind::RegRead, ArgKind::RegRead, FlowKind::Next, ArgEffect::None},
    {Opcode::GT,  "GT",  true, ArgKind::RegWrite, ArgKind::RegRead, ArgKind::RegRead, FlowKind::Next, ArgEffect::None},
    {Opcode::LE,  "LE",  true, ArgKind::RegWrite, ArgKind::RegRead, ArgKind::RegRead, FlowKind::Next, ArgEffect::None},
    {Opcode::GE,  "GE",  true, ArgKind::RegWrite, ArgKind::RegRead, ArgKind::RegRead, FlowKind::Next, ArgEffect::None},
    // logic
    {Opcode::AND, "AND", true, ArgKind::RegWrite, ArgKind::RegRead, ArgKind::RegRead, FlowKind::Next, ArgEffect::None},
    {Opcode::OR,  "OR",  true, ArgKind::RegWrite, ArgKind::RegRead, ArgKind::RegRead, FlowKind::Next, ArgEffect::None},
    // memory
    {Opcode::MOV,        "MOV",        true,  ArgKind::RegWrite,  ArgKind::RegRead,   ArgKind::None, FlowKind::Next, ArgEffect::None},
    {Opcode::LOAD,       "LOAD",       false, ArgKind::None,      ArgKind::None,      ArgKind::None, FlowKind::Next, ArgEffect::None},
    {Opcode::LOAD_CONST, "LOAD_CONST", true,  ArgKind::RegWrite,  ArgKind::Imm8,      ArgKind::None, FlowKind::Next, ArgEffect::None},
    {Opcode::LOAD_GL,    "LOAD_GL",    true,  ArgKind::RegWrite,  ArgKind::GlobalIdx, ArgKind::None, FlowKind::Next, ArgEffect::None},
    {Opcode::STORE_GL,   "STORE_GL",   true,  ArgKind::GlobalIdx, ArgKind::RegRead,   ArgKind::None, FlowKind::Next, ArgEffect::None},
    {Opcode::ARG,        "ARG",        true,  ArgKind::RegRead,   ArgKind::None,      ArgKind::None, FlowKind::Next, ArgEffect::PushOne},
    {Opcode::ARG_GL,     "ARG_GL",     true,  ArgKind::GlobalIdx, ArgKind::None,      ArgKind::None, FlowKind::Next, ArgEffect::PushOne},
    {Opcode::ARG_CONST,  "ARG_CONST",  true,  ArgKind::Imm8,      ArgKind::None,      ArgKind::None, FlowKind::Next, ArgEffect::PushOne},
    // transitions
    {Opcode::JMP,          "JMP",          true, ArgKind::None,    ArgKind::JumpHi, ArgKind::JumpLo, FlowKind::Jump,     ArgEffect::None},
    {Opcode::JMP_IF_FALSE, "JMP_IF_FALSE", true, ArgKind::RegRead, ArgKind::JumpHi, ArgKind::JumpLo, FlowKind::CondJump, ArgEffect::None},
    // other
    {Opcode::CALL,         "CALL",         true, ArgKind::RegWrite, ArgKind::CallTarget, ArgKind::None, FlowKind::Next,   ArgEffect::ConsumeCall},
    {Opcode::CALL_DISCARD, "CALL_DISCARD", true, ArgKind::None,     ArgKind::CallTarget, ArgKind::None, FlowKind::Next,   ArgEffect::ConsumeCall},
    {Opcode::RET,          "RET",          true, ArgKind::RegRead,  ArgKind::Imm8,       ArgKind::None, FlowKind::Return, ArgEffect::None},
    {Opcode::PRINT,        "PRINT",        true, ArgKind::None,     ArgKind::None,       ArgKind::None, FlowKind::Next,   ArgEffect::ConsumePrint},
    {Opcode::INPUT,        "INPUT",        true, ArgKind::RegWrite, ArgKind::None,       ArgKind::None, FlowKind::Next,   ArgEffect::None},
    {Opcode::HALT,         "HALT",         true, ArgKind::None,     ArgKind::None,       ArgKind::None, FlowKind::Halt,   ArgEffect::None},
    // bitwise
    {Opcode::BIT_AND, "BIT_AND", true, ArgKind::RegWrite, ArgKind::RegRead, ArgKind::RegRead, FlowKind::Next, ArgEffect::None},
    {Opcode::BIT_OR,  "BIT_OR",  true, ArgKind::RegWrite, ArgKind::RegRead, ArgKind::RegRead, FlowKind::Next, ArgEffect::None},
    {Opcode::BIT_XOR, "BIT_XOR", true, ArgKind::RegWrite, ArgKind::RegRead, ArgKind::RegRead, FlowKind::Next, ArgEffect::None},
    {Opcode::BIT_NOT, "BIT_NOT", true, ArgKind::RegWrite, ArgKind::RegRead, ArgKind::None,    FlowKind::Next, ArgEffect::None},
}};

consteval bool specs_aligned() {
    for (size_t i = 0; i < kOpcodeCount; ++i) {
        if (static_cast<size_t>(kOpcodeSpecs[i].op) != i) return false;
    }
    return true;
}
static_assert(specs_aligned(),
              "kOpcodeSpecs must match enum class Opcode order");

constexpr const OpcodeSpec* find_spec(Opcode op) noexcept {
    const auto idx = static_cast<size_t>(op);
    return (idx < kOpcodeCount) ? &kOpcodeSpecs[idx] : nullptr;
}

}  // namespace opcode
