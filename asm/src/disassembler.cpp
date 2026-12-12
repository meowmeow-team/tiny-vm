#include "../include/disassembler.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

#include "../../codegen/include/opcode_spec.hpp"

namespace assembler {
namespace {

constexpr uint32_t decode_jump(const Instruction& ins) noexcept {
    return (static_cast<uint32_t>(ins.rs1) << 8) | ins.rs2;
}

std::string format_char_val(char ch) {
    const unsigned char uch = static_cast<unsigned char>(ch);
    if (std::isprint(uch) && ch != '\'' && ch != '\\') {
        return std::string("'") + ch + "'";
    }
    return std::to_string(static_cast<int>(ch));
}

void format_operand(opcode::ArgKind kind, uint8_t val,
                    const std::vector<std::string>& gl_names,
                    const ByteCode& bc, std::string& out) {
    using opcode::ArgKind;
    switch (kind) {
        case ArgKind::RegWrite:
        case ArgKind::RegRead:
            out.push_back('r');
            out += std::to_string(val);
            break;
        case ArgKind::Imm8:
            out += std::to_string(val);
            break;
        case ArgKind::GlobalIdx:
            if (val < gl_names.size() && !gl_names[val].empty()) {
                out.push_back('@');
                out += gl_names[val];
            } else {
                out += std::to_string(val);
            }
            break;
        case ArgKind::CallTarget:
            if (auto fn = bc.find_func(val)) {
                out += *fn;
            } else {
                out += std::to_string(val);
            }
            break;
        case ArgKind::None:
        case ArgKind::JumpHi:
        case ArgKind::JumpLo:
            break;
    }
}

std::string format_instruction(const Instruction&              ins,
                               const std::vector<size_t>&      label_pcs,
                               const std::vector<std::string>& gl_names,
                               const ByteCode&                 bc) {
    const auto* spec = opcode::find_spec(ins.opcode);
    if (!spec) {
        return "    .raw " + std::to_string(static_cast<int>(ins.opcode)) +
               ", " + std::to_string(ins.rd) + ", " + std::to_string(ins.rs1) +
               ", " + std::to_string(ins.rs2);
    }

    auto format_jump_target = [&](uint32_t target) -> std::string {
        auto it = std::lower_bound(label_pcs.begin(), label_pcs.end(),
                                   static_cast<size_t>(target));
        if (it != label_pcs.end() && *it == static_cast<size_t>(target)) {
            return ".L" + std::to_string(
                              static_cast<size_t>(it - label_pcs.begin()));
        }
        return std::to_string(target);
    };

    std::string line = "    ";
    line.append(spec->name);

    if (ins.opcode == Opcode::RET) {
        if (!(ins.rs1 == 1 && ins.rd == 0)) {
            line += " r";
            line += std::to_string(ins.rd);
        }
        return line;
    }

    if (spec->flow == opcode::FlowKind::Jump) {
        line.push_back(' ');
        line += format_jump_target(decode_jump(ins));
        return line;
    }

    if (spec->flow == opcode::FlowKind::CondJump) {
        line += " r";
        line += std::to_string(ins.rd);
        line += ", ";
        line += format_jump_target(decode_jump(ins));
        return line;
    }

    const std::array<std::pair<opcode::ArgKind, uint8_t>, 3> slots = {{
        {spec->rd, ins.rd},
        {spec->rs1, ins.rs1},
        {spec->rs2, ins.rs2},
    }};

    bool first = true;
    for (const auto& [kind, val] : slots) {
        if (kind == opcode::ArgKind::None) continue;
        line += first ? " " : ", ";
        first = false;
        format_operand(kind, val, gl_names, bc, line);
    }

    return line;
}

}  // namespace

void Disassembler::disassemble_to_stream(const Chunk&         chunk,
                                         std::ostream&        out,
                                         const DisasmOptions& opts) {
    const size_t             gl_count = chunk.get_gl_size();
    std::vector<std::string> gl_names(gl_count);
    for (const auto& [name, idx] : chunk.get_global_names()) {
        if (idx < gl_count) {
            gl_names[idx] = name;
        }
    }

    // 1. Emit globals in exact pool index order
    for (size_t i = 0; i < gl_count; ++i) {
        const std::string name =
            gl_names[i].empty() ? ("g" + std::to_string(i)) : gl_names[i];
        const auto val = chunk.get_gl(i);
        if (const auto* iv = std::any_cast<int>(&val)) {
            out << ".global int " << name << " = " << *iv << '\n';
        } else if (const auto* cv = std::any_cast<char>(&val)) {
            out << ".global char " << name << " = " << format_char_val(*cv)
                << '\n';
        } else {
            out << ".global int " << name << " = 0\n";
        }
    }
    if (gl_count > 0) out << '\n';

    // 2. Emit functions and instructions with auto-synthesized labels
    const auto&  bc = chunk.byte_code;
    const auto&  code = bc.get_code();
    const auto&  funcs = bc.get_funcs();
    const size_t total = code.size();

    bool first_func = true;
    for (auto it = funcs.begin(); it != funcs.end(); ++it) {
        const size_t start = it->first;
        if (start >= total) continue;
        auto         next = std::next(it);
        const size_t end = (next != funcs.end()) ? next->first : total;

        // Collect all in-function jump targets to synthesize .L0, .L1, ...
        std::vector<size_t> label_pcs;
        for (size_t pc = start; pc < end; ++pc) {
            const auto* spec = opcode::find_spec(code[pc].opcode);
            if (!spec) continue;
            if (spec->flow == opcode::FlowKind::Jump ||
                spec->flow == opcode::FlowKind::CondJump) {
                const size_t target = decode_jump(code[pc]);
                if (target >= start && target < end) {
                    label_pcs.push_back(target);
                }
            }
        }
        std::sort(label_pcs.begin(), label_pcs.end());
        label_pcs.erase(std::unique(label_pcs.begin(), label_pcs.end()),
                        label_pcs.end());

        if (!first_func) out << '\n';
        first_func = false;

        out << ".func " << it->second;
        if (const auto arity = bc.get_func_arity(start)) {
            out << ' ' << static_cast<int>(*arity);
        }
        out << '\n';

        size_t next_lbl = 0;
        for (size_t pc = start; pc < end; ++pc) {
            if (next_lbl < label_pcs.size() && label_pcs[next_lbl] == pc) {
                out << ".L" << next_lbl << ":\n";
                ++next_lbl;
            }
            std::string text = format_instruction(code[pc], label_pcs, gl_names, bc);
            if (opts.show_pc) {
                if (text.size() < 30) {
                    text.append(30 - text.size(), ' ');
                } else {
                    text.push_back(' ');
                }
                text += "; pc=";
                text += std::to_string(pc);
            }
            out << text << '\n';
        }
    }
}

std::string Disassembler::disassemble(const Chunk&         chunk,
                                      const DisasmOptions& opts) {
    std::ostringstream oss;
    disassemble_to_stream(chunk, oss, opts);
    return oss.str();
}

}  // namespace assembler
