#include "../include/verifier.hpp"

#include <algorithm>
#include <cstdint>
#include <sstream>

#include "../../codegen/include/opcode_spec.hpp"
#include "../../core/exception.hpp"

namespace verifier {
namespace {

constexpr uint32_t kAllRegsMask = 0xFFFFFFFFu;
constexpr int8_t   kUnvisitedArg = -1;
constexpr int8_t   kConflictArg = -2;
constexpr int8_t   kOverflowArg = static_cast<int8_t>(kMaxRegs + 1);

constexpr uint32_t decode_jump(const Instruction& ins) noexcept {
    return (static_cast<uint32_t>(ins.rs1) << 8) | ins.rs2;
}

constexpr uint32_t reg_bit(uint8_t r) noexcept {
    return (r < kMaxRegs) ? (1u << r) : 0u;
}

constexpr uint32_t param_mask(uint8_t arity) noexcept {
    if (arity >= kMaxRegs) return kAllRegsMask;
    return (arity == 0) ? 0u : ((1u << arity) - 1u);
}

struct FuncRange {
    std::string            name;
    size_t                 start;
    size_t                 end;
    std::optional<uint8_t> arity;
};

bool check_operand(opcode::ArgKind kind, uint8_t val, size_t pc,
                   const std::string& fn, const Chunk& chunk,
                   VerificationReport& report) {
    using opcode::ArgKind;
    switch (kind) {
        case ArgKind::None:
        case ArgKind::Imm8:
        case ArgKind::JumpHi:
        case ArgKind::JumpLo:
            return true;
        case ArgKind::RegWrite:
        case ArgKind::RegRead:
            if (val >= kMaxRegs) {
                report.errors.push_back(
                    {pc, fn, "register index out of bounds"});
                return false;
            }
            return true;
        case ArgKind::GlobalIdx:
            if (val >= chunk.get_gl_size()) {
                report.errors.push_back(
                    {pc, fn, "global index out of bounds"});
                return false;
            }
            return true;
        case ArgKind::CallTarget:
            if (val >= chunk.byte_code.get_size()) {
                report.errors.push_back(
                    {pc, fn, "call target out of bounds"});
                return false;
            }
            if (!chunk.byte_code.find_func(val).has_value()) {
                report.errors.push_back(
                    {pc, fn,
                     "call target does not point to a function entry"});
                return false;
            }
            return true;
    }
    return true;
}

std::pair<uint32_t, uint32_t> reg_rw_masks(
    const Instruction& ins, const opcode::OpcodeSpec& spec) noexcept {
    uint32_t   read_mask = 0;
    uint32_t   write_mask = 0;
    const bool is_implicit_ret = (ins.opcode == Opcode::RET && ins.rs1 == 1);

    if (spec.rd == opcode::ArgKind::RegRead && !is_implicit_ret) {
        read_mask |= reg_bit(ins.rd);
    } else if (spec.rd == opcode::ArgKind::RegWrite) {
        write_mask |= reg_bit(ins.rd);
    }
    if (spec.rs1 == opcode::ArgKind::RegRead) read_mask |= reg_bit(ins.rs1);
    if (spec.rs2 == opcode::ArgKind::RegRead) read_mask |= reg_bit(ins.rs2);
    return {read_mask, write_mask};
}

int8_t next_arg_state(int8_t cur_args, opcode::ArgEffect eff) noexcept {
    if (cur_args == kConflictArg) {
        return (eff == opcode::ArgEffect::ConsumeCall ||
                eff == opcode::ArgEffect::ConsumePrint)
                   ? 0
                   : kConflictArg;
    }
    switch (eff) {
        case opcode::ArgEffect::None:
            return cur_args;
        case opcode::ArgEffect::PushOne:
            return (cur_args >= static_cast<int8_t>(kMaxRegs))
                       ? kOverflowArg
                       : static_cast<int8_t>(cur_args + 1);
        case opcode::ArgEffect::ConsumeCall:
        case opcode::ArgEffect::ConsumePrint:
            return 0;
    }
    return cur_args;
}

void verify_function(const Chunk& chunk, const FuncRange& fn,
                     const VerifyOptions& opts, VerificationReport& report) {
    const auto&  code = chunk.byte_code.get_code();
    const size_t len = fn.end - fn.start;

    FunctionReport fstats{fn.name, fn.start, fn.end, 0, 0, 0, 0};

    if (len == 0) {
        report.errors.push_back({fn.start, fn.name, "empty function body"});
        report.functions.push_back(std::move(fstats));
        return;
    }

    // Pass 1: Table-driven structural, opcode & jump-bounds verification
    bool structural_ok = true;
    for (size_t pc = fn.start; pc < fn.end; ++pc) {
        const auto& ins = code[pc];
        const auto* spec = opcode::find_spec(ins.opcode);
        if (!spec || !spec->supported) {
            report.errors.push_back({pc, fn.name, "unsupported opcode"});
            structural_ok = false;
            continue;
        }

        structural_ok &=
            check_operand(spec->rd, ins.rd, pc, fn.name, chunk, report);
        structural_ok &=
            check_operand(spec->rs1, ins.rs1, pc, fn.name, chunk, report);
        structural_ok &=
            check_operand(spec->rs2, ins.rs2, pc, fn.name, chunk, report);

        if (spec->flow == opcode::FlowKind::Jump ||
            spec->flow == opcode::FlowKind::CondJump) {
            const uint32_t target = decode_jump(ins);
            if (target >= code.size()) {
                report.errors.push_back(
                    {pc, fn.name, "jump target out of bounds"});
                structural_ok = false;
            } else if (target < fn.start || target >= fn.end) {
                report.errors.push_back(
                    {pc, fn.name, "cross-function jump is forbidden"});
                structural_ok = false;
            }
        }
    }

    if (!structural_ok) {
        report.functions.push_back(std::move(fstats));
        return;
    }

    // Pass 2A: Monotone CFG dataflow fixpoint (bitmask reg init + arg depth)
    const bool check_init = fn.arity.has_value() || opts.strict_uninit_regs;
    const uint32_t entry_init_mask =
        fn.arity.has_value() ? param_mask(*fn.arity)
                             : (opts.strict_uninit_regs ? 0u : kAllRegsMask);

    std::vector<uint8_t>  reachable(len, 0);
    std::vector<int8_t>   in_arg_depth(len, kUnvisitedArg);
    std::vector<uint32_t> in_reg_mask(len, kAllRegsMask);
    std::vector<size_t>   worklist;
    worklist.reserve(len);

    reachable[0] = 1;
    in_arg_depth[0] = 0;
    in_reg_mask[0] = entry_init_mask;
    worklist.push_back(0);

    auto propagate = [&](size_t target_pc, int8_t next_args,
                         uint32_t next_regs) {
        if (target_pc < fn.start || target_pc >= fn.end) return;
        const size_t rel = target_pc - fn.start;
        if (!reachable[rel]) {
            reachable[rel] = 1;
            in_arg_depth[rel] = next_args;
            in_reg_mask[rel] = next_regs;
            worklist.push_back(rel);
            return;
        }

        bool changed = false;
        if (in_arg_depth[rel] != kConflictArg &&
            in_arg_depth[rel] != next_args) {
            in_arg_depth[rel] = kConflictArg;
            changed = true;
        }
        const uint32_t merged_regs = in_reg_mask[rel] & next_regs;
        if (merged_regs != in_reg_mask[rel]) {
            in_reg_mask[rel] = merged_regs;
            changed = true;
        }
        if (changed) {
            worklist.push_back(rel);
        }
    };

    while (!worklist.empty()) {
        const size_t rel = worklist.back();
        worklist.pop_back();

        const size_t pc = fn.start + rel;
        const auto&  ins = code[pc];
        const auto&  spec = *opcode::find_spec(ins.opcode);

        const auto [read_mask, write_mask] = reg_rw_masks(ins, spec);
        (void)read_mask;
        const uint32_t next_regs = in_reg_mask[rel] | write_mask;
        const int8_t   next_args =
            next_arg_state(in_arg_depth[rel], spec.arg_effect);

        switch (spec.flow) {
            case opcode::FlowKind::Next:
                propagate(pc + 1, next_args, next_regs);
                break;
            case opcode::FlowKind::Jump:
                propagate(decode_jump(ins), next_args, next_regs);
                break;
            case opcode::FlowKind::CondJump:
                propagate(decode_jump(ins), next_args, next_regs);
                propagate(pc + 1, next_args, next_regs);
                break;
            case opcode::FlowKind::Return:
            case opcode::FlowKind::Halt:
                break;
        }
    }

    // Pass 2B: Single linear diagnostic pass over converged states (zero dupes)
    const size_t total_size = code.size();
    for (size_t rel = 0; rel < len; ++rel) {
        const size_t pc = fn.start + rel;
        const auto&  ins = code[pc];

        if (!reachable[rel]) {
            if (pc + 1 == total_size && ins.opcode == Opcode::HALT) {
                continue;
            }
            fstats.unreachable_ins++;
            auto& bucket =
                opts.allow_unreachable ? report.warnings : report.errors;
            bucket.push_back({pc, fn.name, "unreachable instruction"});
            continue;
        }

        fstats.reachable_ins++;
        const auto&    spec = *opcode::find_spec(ins.opcode);
        const uint32_t cur_regs = in_reg_mask[rel];
        const int8_t   cur_args = in_arg_depth[rel];

        const auto [read_mask, write_mask] = reg_rw_masks(ins, spec);
        fstats.used_regs_mask |= (read_mask | write_mask);

        if (check_init && (read_mask & ~cur_regs) != 0) {
            report.errors.push_back(
                {pc, fn.name, "read from potentially uninitialized register"});
        }

        if (cur_args == kConflictArg) {
            report.errors.push_back(
                {pc, fn.name,
                 "inconsistent staged ARG count across control-flow merge"});
        } else if (spec.arg_effect == opcode::ArgEffect::PushOne) {
            if (cur_args >= static_cast<int8_t>(kMaxRegs)) {
                report.errors.push_back(
                    {pc, fn.name, "too many function arguments (> 32)"});
            } else {
                fstats.max_arg_depth =
                    std::max(fstats.max_arg_depth,
                             static_cast<uint8_t>(cur_args + 1));
            }
        } else if (spec.arg_effect == opcode::ArgEffect::ConsumeCall) {
            const auto callee_arity = chunk.byte_code.get_func_arity(ins.rs1);
            if (callee_arity.has_value() &&
                static_cast<uint8_t>(cur_args) != *callee_arity) {
                report.errors.push_back(
                    {pc, fn.name,
                     "call argument count does not match callee arity"});
            }
        } else if (spec.arg_effect == opcode::ArgEffect::ConsumePrint) {
            if (cur_args < 1) {
                report.errors.push_back(
                    {pc, fn.name, "PRINT requires at least 1 staged ARG"});
            }
        }

        if ((spec.flow == opcode::FlowKind::Next ||
             spec.flow == opcode::FlowKind::CondJump) &&
            pc + 1 >= fn.end) {
            report.errors.push_back(
                {pc, fn.name,
                 "control flow falls off end of function without RET"});
        } else if (spec.flow == opcode::FlowKind::Return && cur_args != 0 &&
                   cur_args != kConflictArg) {
            report.errors.push_back(
                {pc, fn.name, "unconsumed staged ARG(s) at RET"});
        } else if (spec.flow == opcode::FlowKind::Halt) {
            report.errors.push_back(
                {pc, fn.name, "program halted without return"});
        }
    }

    report.functions.push_back(std::move(fstats));
}

}  // namespace

std::string VerificationReport::format() const {
    std::ostringstream oss;
    oss << "Verification " << (ok() ? "PASSED" : "FAILED")
        << " (functions: " << functions.size()
        << ", errors: " << errors.size()
        << ", warnings: " << warnings.size() << ")\n";
    for (const auto& f : functions) {
        oss << "  func " << f.name << " [" << f.start_pc << ".." << f.end_pc
            << "): reachable=" << f.reachable_ins
            << ", unreachable=" << f.unreachable_ins
            << ", max_args=" << static_cast<int>(f.max_arg_depth) << "\n";
    }
    for (const auto& e : errors) {
        oss << "  [ERROR] pc=" << e.pc << " (" << e.func_name
            << "): " << e.message << "\n";
    }
    for (const auto& w : warnings) {
        oss << "  [WARN]  pc=" << w.pc << " (" << w.func_name
            << "): " << w.message << "\n";
    }
    return oss.str();
}

std::ostream& operator<<(std::ostream& out, const VerificationReport& report) {
    return out << report.format();
}

VerificationReport BytecodeVerifier::verify(const Chunk&         chunk,
                                            const VerifyOptions& opts) {
    VerificationReport report;
    const auto&        bc = chunk.byte_code;
    const size_t       total = bc.get_size();

    if (total == 0) {
        report.errors.push_back({0, "<chunk>", "bytecode is empty"});
        return report;
    }

    const auto& funcs = bc.get_funcs();
    if (funcs.empty()) {
        report.errors.push_back(
            {0, "<chunk>", "no functions registered in bytecode"});
        return report;
    }

    if (opts.require_entry_point &&
        !bc.find_func(std::string(opts.entry_point)).has_value()) {
        report.errors.push_back(
            {0, "<chunk>",
             "entry point function '" + std::string(opts.entry_point) +
                 "' not found"});
    }

    std::vector<FuncRange> ranges;
    ranges.reserve(funcs.size());
    for (auto it = funcs.begin(); it != funcs.end(); ++it) {
        const size_t start = it->first;
        if (start >= total) {
            report.errors.push_back(
                {start, it->second, "function entry address out of bounds"});
            continue;
        }
        auto         next = std::next(it);
        const size_t end = (next != funcs.end()) ? next->first : total;
        ranges.push_back({it->second, start, end, bc.get_func_arity(start)});
    }

    if (!ranges.empty() && ranges.front().start > 0) {
        report.errors.push_back(
            {0, "<chunk>", "instructions exist before first function entry"});
    }

    for (const auto& fn : ranges) {
        verify_function(chunk, fn, opts, report);
    }

    return report;
}

void BytecodeVerifier::verify_or_throw(const Chunk&         chunk,
                                       const VerifyOptions& opts) {
    const auto report = verify(chunk, opts);
    if (!report.ok()) {
        const auto& err = report.errors.front();
        throw vm::verification_error(err.message + " (at pc " +
                                     std::to_string(err.pc) + " in " +
                                     err.func_name + ")");
    }
}

}  // namespace verifier
