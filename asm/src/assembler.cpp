#include "../include/assembler.hpp"

#include <array>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../../codegen/include/opcode_spec.hpp"
#include "../../core/exception.hpp"

namespace assembler {
namespace {

constexpr uint8_t kMaxRegs = 32;

std::string_view trim(std::string_view sv) noexcept {
    while (!sv.empty() &&
           std::isspace(static_cast<unsigned char>(sv.front()))) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) {
        sv.remove_suffix(1);
    }
    return sv;
}

std::string_view strip_comment(std::string_view line) noexcept {
    bool in_char = false;
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '\'') {
            in_char = !in_char;
            continue;
        }
        if (in_char) continue;
        if (c == ';' || c == '#') {
            return line.substr(0, i);
        }
        if (c == '/' && i + 1 < line.size() && line[i + 1] == '/') {
            return line.substr(0, i);
        }
    }
    return line;
}

bool is_ident_char(unsigned char ch) noexcept {
    return std::isalnum(ch) || ch == '_' || ch == '$' || ch == '.';
}

bool is_valid_name(std::string_view sv) noexcept {
    if (sv.empty()) return false;
    const unsigned char first = static_cast<unsigned char>(sv.front());
    if (!std::isalpha(first) && first != '_' && first != '.') return false;
    for (size_t i = 1; i < sv.size(); ++i) {
        if (!is_ident_char(static_cast<unsigned char>(sv[i]))) return false;
    }
    return true;
}

std::optional<int64_t> parse_int64(std::string_view sv) noexcept {
    sv = trim(sv);
    if (sv.empty()) return std::nullopt;

    int base = 10;
    if (sv.size() > 2 && sv[0] == '0' && (sv[1] == 'x' || sv[1] == 'X')) {
        base = 16;
        sv.remove_prefix(2);
    }
    int64_t value = 0;
    auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), value, base);
    if (ec != std::errc{} || ptr != sv.data() + sv.size()) {
        return std::nullopt;
    }
    return value;
}

std::optional<char> parse_char_lit(std::string_view sv) noexcept {
    sv = trim(sv);
    if (sv.size() == 3 && sv.front() == '\'' && sv.back() == '\'' &&
        sv[1] != '\'') {
        return sv[1];
    }
    return std::nullopt;
}

uint8_t parse_reg(std::string_view sv, size_t line) {
    sv = trim(sv);
    if (sv.size() < 2 || (sv[0] != 'r' && sv[0] != 'R')) {
        throw vm::asm_error("expected register r0..r31, got '" +
                                std::string(sv) + "'",
                            line);
    }
    const auto val = parse_int64(sv.substr(1));
    if (!val || *val < 0 || *val >= kMaxRegs) {
        throw vm::asm_error("register index out of range: '" +
                                std::string(sv) + "'",
                            line);
    }
    return static_cast<uint8_t>(*val);
}

uint8_t parse_imm8(std::string_view sv, size_t line) {
    sv = trim(sv);
    if (const auto ch = parse_char_lit(sv)) {
        return static_cast<uint8_t>(*ch);
    }
    const auto val = parse_int64(sv);
    if (!val || *val < 0 || *val > 255) {
        throw vm::asm_error("imm8 value out of range (0..255): '" +
                                std::string(sv) + "'",
                            line);
    }
    return static_cast<uint8_t>(*val);
}

uint8_t parse_global_ref(std::string_view sv, const Chunk& chunk, size_t line) {
    sv = trim(sv);
    if (!sv.empty() && sv.front() == '@') {
        const std::string name(sv.substr(1));
        try {
            const size_t idx = chunk.find_gl_idx(name);
            if (idx > 255) {
                throw vm::asm_error("global index exceeds uint8_t", line);
            }
            return static_cast<uint8_t>(idx);
        } catch (const vm::codegen_error&) {
            throw vm::asm_error("unknown global variable '@" + name + "'", line);
        }
    }
    const auto val = parse_int64(sv);
    if (!val || *val < 0 || *val > 255) {
        throw vm::asm_error("invalid global operand: '" + std::string(sv) + "'",
                            line);
    }
    return static_cast<uint8_t>(*val);
}

std::vector<std::string_view> split_args(std::string_view rest, size_t line) {
    rest = trim(rest);
    std::vector<std::string_view> args;
    if (rest.empty()) return args;

    bool   in_char = false;
    size_t start = 0;
    for (size_t i = 0; i <= rest.size(); ++i) {
        const bool at_end = (i == rest.size());
        if (!at_end && rest[i] == '\'') {
            in_char = !in_char;
            continue;
        }
        if (at_end || (!in_char && rest[i] == ',')) {
            const auto part = trim(rest.substr(start, i - start));
            if (part.empty()) {
                throw vm::asm_error("empty operand in argument list", line);
            }
            args.push_back(part);
            start = i + 1;
        }
    }
    if (in_char) {
        throw vm::asm_error("unclosed char literal in operand", line);
    }
    return args;
}

std::optional<Opcode> lookup_opcode_ci(std::string_view mnemonic) noexcept {
    if (mnemonic.empty() || mnemonic.size() > 31) return std::nullopt;
    char upper[32];
    for (size_t i = 0; i < mnemonic.size(); ++i) {
        upper[i] = static_cast<char>(
            std::toupper(static_cast<unsigned char>(mnemonic[i])));
    }
    return opcode::str_to_opcode(std::string_view(upper, mnemonic.size()));
}

struct PendingJump {
    size_t      ins_idx;
    std::string label;
    size_t      line;
};

struct PendingCall {
    size_t      ins_idx;
    std::string func_name;
    size_t      line;
};

void resolve_function_jumps(
    ByteCode& bc, const std::unordered_map<std::string, size_t>& labels,
    std::vector<PendingJump>& pending) {
    for (const auto& pj : pending) {
        auto it = labels.find(pj.label);
        if (it == labels.end()) {
            throw vm::asm_error("undefined label '" + pj.label + "'", pj.line);
        }
        bc.patch_jump(pj.ins_idx, it->second);
    }
    pending.clear();
}

void parse_global_directive(std::string_view rest, Chunk& chunk,
                            std::unordered_set<std::string>& seen_globals,
                            size_t line) {
    rest = trim(rest);
    const size_t sp1 = rest.find_first_of(" \t");
    if (sp1 == std::string_view::npos) {
        throw vm::asm_error("malformed .global directive", line);
    }
    const auto type_sv = rest.substr(0, sp1);
    rest = trim(rest.substr(sp1 + 1));

    const size_t eq_pos = rest.find('=');
    const auto   name_sv =
        trim((eq_pos == std::string_view::npos) ? rest : rest.substr(0, eq_pos));
    if (!is_valid_name(name_sv)) {
        throw vm::asm_error("invalid global variable name '" +
                                std::string(name_sv) + "'",
                            line);
    }
    const std::string name(name_sv);
    if (!seen_globals.insert(name).second) {
        throw vm::asm_error("duplicate global variable '" + name + "'", line);
    }

    const std::string_view val_sv =
        (eq_pos == std::string_view::npos) ? std::string_view{}
                                           : trim(rest.substr(eq_pos + 1));

    if (type_sv == "int") {
        int value = 0;
        if (!val_sv.empty()) {
            const auto parsed = parse_int64(val_sv);
            if (!parsed || *parsed < std::numeric_limits<int32_t>::min() ||
                *parsed > std::numeric_limits<int32_t>::max()) {
                throw vm::asm_error("invalid int initializer for .global '" +
                                        name + "'",
                                    line);
            }
            value = static_cast<int>(*parsed);
        }
        chunk.push_gl_var(name, value);
    } else if (type_sv == "char") {
        char value = 0;
        if (!val_sv.empty()) {
            if (const auto ch = parse_char_lit(val_sv)) {
                value = *ch;
            } else if (const auto parsed = parse_int64(val_sv);
                       parsed && *parsed >= -128 && *parsed <= 255) {
                value = static_cast<char>(*parsed);
            } else {
                throw vm::asm_error("invalid char initializer for .global '" +
                                        name + "'",
                                    line);
            }
        }
        chunk.push_gl_var(name, value);
    } else {
        throw vm::asm_error("unsupported .global type '" +
                                std::string(type_sv) + "'",
                            line);
    }
}

}  // namespace

Chunk Assembler::assemble(std::string_view       source,
                          const AssembleOptions& opts) {
    Chunk                                   chunk;
    std::unordered_set<std::string>         seen_globals;
    std::unordered_map<std::string, size_t> func_labels;
    std::vector<PendingJump>                pending_jumps;
    std::vector<PendingCall>                pending_calls;
    bool                                    in_func = false;

    size_t pos = 0;
    size_t line_no = 0;

    while (pos <= source.size()) {
        const size_t nl = source.find('\n', pos);
        const size_t end = (nl == std::string_view::npos) ? source.size() : nl;
        ++line_no;

        std::string_view line = trim(strip_comment(source.substr(pos, end - pos)));
        pos = (nl == std::string_view::npos) ? source.size() + 1 : nl + 1;

        if (line.empty()) continue;

        // 1. Handle directives (.global, .func)
        if (line.starts_with(".global")) {
            if (line.size() > 7 &&
                !std::isspace(static_cast<unsigned char>(line[7]))) {
                throw vm::asm_error("unknown directive", line_no);
            }
            parse_global_directive(line.substr(7), chunk, seen_globals,
                                   line_no);
            continue;
        }

        if (line.starts_with(".func")) {
            if (line.size() > 5 &&
                !std::isspace(static_cast<unsigned char>(line[5]))) {
                throw vm::asm_error("unknown directive", line_no);
            }
            if (in_func) {
                resolve_function_jumps(chunk.byte_code, func_labels,
                                       pending_jumps);
                func_labels.clear();
            }

            const std::string_view rest = trim(line.substr(5));
            const size_t           sp = rest.find_first_of(" \t");
            const std::string_view fname_sv =
                (sp == std::string_view::npos) ? rest : rest.substr(0, sp);
            if (!is_valid_name(fname_sv)) {
                throw vm::asm_error("invalid function name '" +
                                        std::string(fname_sv) + "'",
                                    line_no);
            }
            const std::string fname(fname_sv);
            if (chunk.byte_code.find_func(fname).has_value()) {
                throw vm::asm_error("duplicate function '" + fname + "'",
                                    line_no);
            }

            std::optional<uint8_t> arity;
            if (sp != std::string_view::npos) {
                const auto ar_sv = trim(rest.substr(sp + 1));
                if (!ar_sv.empty()) {
                    const auto parsed = parse_int64(ar_sv);
                    if (!parsed || *parsed < 0 || *parsed > kMaxRegs) {
                        throw vm::asm_error("invalid function arity '" +
                                                std::string(ar_sv) + "'",
                                            line_no);
                    }
                    arity = static_cast<uint8_t>(*parsed);
                }
            }

            chunk.byte_code.push_func(fname, arity);
            in_func = true;
            continue;
        }

        // 2. Handle optional label prefix ("label:" or "label: INS ...")
        const size_t colon = line.find(':');
        if (colon != std::string_view::npos) {
            const auto candidate = trim(line.substr(0, colon));
            if (is_valid_name(candidate)) {
                if (!in_func) {
                    throw vm::asm_error("label declared outside any .func",
                                        line_no);
                }
                const std::string lbl(candidate);
                if (!func_labels.emplace(lbl, chunk.byte_code.get_size())
                         .second) {
                    throw vm::asm_error("duplicate label '" + lbl + "'",
                                        line_no);
                }
                line = trim(line.substr(colon + 1));
                if (line.empty()) continue;
            }
        }

        if (!in_func) {
            throw vm::asm_error("instruction outside any .func", line_no);
        }

        // 3. Parse instruction mnemonic + operands via OpcodeSpec table
        const size_t           sp = line.find_first_of(" \t");
        const std::string_view mnemonic =
            (sp == std::string_view::npos) ? line : line.substr(0, sp);
        const std::string_view arg_part =
            (sp == std::string_view::npos) ? std::string_view{}
                                           : trim(line.substr(sp + 1));

        const auto op_opt = lookup_opcode_ci(mnemonic);
        if (!op_opt) {
            throw vm::asm_error("unknown opcode '" + std::string(mnemonic) +
                                    "'",
                                line_no);
        }

        const Opcode              op = *op_opt;
        const opcode::OpcodeSpec& spec = *opcode::find_spec(op);
        const auto                args = split_args(arg_part, line_no);

        // 3a. RET: 0 args -> implicit (rs1=1), 1 arg -> explicit (rd=reg, rs1=0)
        if (op == Opcode::RET) {
            if (args.empty()) {
                chunk.byte_code.push_ins(Opcode::RET, 0, 1);
            } else if (args.size() == 1) {
                chunk.byte_code.push_ins(Opcode::RET,
                                         parse_reg(args[0], line_no), 0);
            } else {
                throw vm::asm_error("RET accepts 0 or 1 operand", line_no);
            }
            continue;
        }

        // 3b. JMP / JMP_IF_FALSE (label or 16-bit target address)
        if (spec.flow == opcode::FlowKind::Jump ||
            spec.flow == opcode::FlowKind::CondJump) {
            const bool   has_cond = (spec.flow == opcode::FlowKind::CondJump);
            const size_t expected_args = has_cond ? 2 : 1;
            if (args.size() != expected_args) {
                throw vm::asm_error(
                    std::string(spec.name) + " expects " +
                        std::to_string(expected_args) + " operand(s)",
                    line_no);
            }

            const uint8_t cond_reg =
                has_cond ? parse_reg(args[0], line_no) : 0;
            const std::string_view target_sv = args[has_cond ? 1 : 0];
            const size_t           ins_idx = chunk.byte_code.get_size();
            chunk.byte_code.push_ins(op, cond_reg, 0, 0);

            if (const auto num = parse_int64(target_sv)) {
                if (*num < 0 || *num > 0xFFFF) {
                    throw vm::asm_error("jump target out of 16-bit range",
                                        line_no);
                }
                chunk.byte_code.patch_jump(ins_idx, static_cast<size_t>(*num));
            } else if (is_valid_name(target_sv)) {
                pending_jumps.push_back(
                    {ins_idx, std::string(target_sv), line_no});
            } else {
                throw vm::asm_error("invalid jump target '" +
                                        std::string(target_sv) + "'",
                                    line_no);
            }
            continue;
        }

        // 3c. Generic table-driven operand parsing for all other opcodes
        const std::array<opcode::ArgKind, 3> kinds = {spec.rd, spec.rs1,
                                                      spec.rs2};
        std::array<uint8_t, 3>               vals = {0, 0, 0};
        size_t                               arg_i = 0;
        const size_t                         ins_idx = chunk.byte_code.get_size();

        for (size_t slot = 0; slot < 3; ++slot) {
            const auto kind = kinds[slot];
            if (kind == opcode::ArgKind::None) continue;
            if (arg_i >= args.size()) {
                throw vm::asm_error("too few operands for " +
                                        std::string(spec.name),
                                    line_no);
            }

            const auto token = args[arg_i++];
            switch (kind) {
                case opcode::ArgKind::RegWrite:
                case opcode::ArgKind::RegRead:
                    vals[slot] = parse_reg(token, line_no);
                    break;
                case opcode::ArgKind::Imm8:
                    vals[slot] = parse_imm8(token, line_no);
                    break;
                case opcode::ArgKind::GlobalIdx:
                    vals[slot] = parse_global_ref(token, chunk, line_no);
                    break;
                case opcode::ArgKind::CallTarget:
                    if (const auto num = parse_int64(token)) {
                        if (*num < 0 || *num > 255) {
                            throw vm::asm_error("call address exceeds uint8_t",
                                                line_no);
                        }
                        vals[slot] = static_cast<uint8_t>(*num);
                    } else if (is_valid_name(token)) {
                        const std::string fn_name(token);
                        if (const auto addr =
                                chunk.byte_code.find_func(fn_name)) {
                            if (*addr > 255) {
                                throw vm::asm_error(
                                    "function address exceeds uint8_t", line_no);
                            }
                            vals[slot] = static_cast<uint8_t>(*addr);
                        } else {
                            vals[slot] = 0;
                            pending_calls.push_back(
                                {ins_idx, fn_name, line_no});
                        }
                    } else {
                        throw vm::asm_error("invalid call target '" +
                                                std::string(token) + "'",
                                            line_no);
                    }
                    break;
                default:
                    break;
            }
        }

        if (arg_i != args.size()) {
            throw vm::asm_error("too many operands for " +
                                    std::string(spec.name),
                                line_no);
        }

        chunk.byte_code.push_ins(op, vals[0], vals[1], vals[2]);
    }

    if (in_func) {
        resolve_function_jumps(chunk.byte_code, func_labels, pending_jumps);
    }

    for (const auto& pc : pending_calls) {
        const auto addr = chunk.byte_code.find_func(pc.func_name);
        if (!addr) {
            throw vm::asm_error("undefined function '" + pc.func_name + "'",
                                pc.line);
        }
        if (*addr > 255) {
            throw vm::asm_error("function address exceeds uint8_t", pc.line);
        }
        chunk.byte_code.patch_rs1(pc.ins_idx, static_cast<uint8_t>(*addr));
    }

    if (opts.auto_halt && chunk.byte_code.get_size() > 0) {
        const auto last = chunk.byte_code.get_last_ins();
        if (!last || last->opcode != Opcode::HALT) {
            chunk.byte_code.push_ins(Opcode::HALT);
        }
    }

    return chunk;
}

Chunk Assembler::assemble_file(const std::string&     path,
                               const AssembleOptions& opts) {
    if (path.empty()) throw vm::io_error("file path is empty");
    if (!path.ends_with(".masm")) {
        throw vm::io_error("expected .masm assembly file: " + path);
    }

    std::ifstream file(path);
    if (!file.is_open()) throw vm::io_error("unable to open file: " + path);

    std::ostringstream buffer;
    buffer << file.rdbuf();
    return assemble(buffer.str(), opts);
}

}  // namespace assembler
