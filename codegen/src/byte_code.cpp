#include "../include/byte_code.hpp"

#include <iostream>

#include "../../core/exception.hpp"

ByteCode::ByteCode() {}

void ByteCode::push_func(const std::string&     name,
                         std::optional<uint8_t> arity) {
    uint32_t idx = static_cast<uint32_t>(src.size());
    funcs_defs.emplace(name, idx);
    funcs_idx.emplace(idx, name);
    if (arity.has_value()) {
        funcs_arity[idx] = *arity;
    }
}

void ByteCode::push_ins(Opcode opcode, uint8_t rd, uint8_t rs1, uint8_t rs2) {
    src.push_back({opcode, rd, rs1, rs2});
}

std::optional<Instruction> ByteCode::get_last_ins() const noexcept {
    if (src.empty()) return std::nullopt;
    return src.back();
}

Instruction ByteCode::get_ins(size_t idx) const {
    if (idx >= src.size()) throw vm::byte_code_error("failed to get ins");
    return src.at(idx);
}

size_t ByteCode::get_size() const noexcept { return src.size(); }

const std::vector<Instruction>& ByteCode::get_code() const noexcept {
    return src;
}

const std::map<uint32_t, std::string>& ByteCode::get_funcs() const noexcept {
    return funcs_idx;
}

std::optional<std::string> ByteCode::find_func(size_t idx) const noexcept {
    auto it = funcs_idx.find(idx);
    if (it == funcs_idx.end()) return std::nullopt;

    return it->second;
}

std::optional<uint32_t> ByteCode::find_func(
    const std::string& name) const noexcept {
    auto it = funcs_defs.find(name);
    if (it == funcs_defs.end()) return std::nullopt;

    return it->second;
}

std::optional<uint8_t> ByteCode::get_func_arity(size_t idx) const noexcept {
    auto it = funcs_arity.find(static_cast<uint32_t>(idx));
    if (it == funcs_arity.end()) return std::nullopt;
    return it->second;
}

std::optional<uint8_t> ByteCode::get_func_arity(
    const std::string& name) const noexcept {
    auto opt = find_func(name);
    if (!opt) return std::nullopt;
    return get_func_arity(*opt);
}

std::ostream& operator<<(std::ostream& out, const ByteCode& bc) {
    const char* next = "\n";

    size_t line = 0;
    for (auto ins : bc.src) {
        auto it = bc.funcs_idx.find(line);
        if (it != bc.funcs_idx.end()) {
            out << "(" << line << ")" << " func: " << it->second << next;
        }

        out << line++ << "    " << opcode::opcode_to_str(ins.opcode) << ", "
            << static_cast<int>(ins.rd) << ", " << static_cast<int>(ins.rs1)
            << ", " << static_cast<int>(ins.rs2) << next;
    }

    return out;
}

void ByteCode::patch_jump(size_t idx, size_t target) {
    if (idx >= src.size()) throw vm::byte_code_error("failed to patch jump");
    if (target > 0xFFFF)
        throw vm::byte_code_error("jump target exceeds 16-bit limit");
    src[idx].rs1 = static_cast<uint8_t>((target >> 8) & 0xFF);
    src[idx].rs2 = static_cast<uint8_t>(target & 0xFF);
}

void ByteCode::patch_rs1(size_t idx, uint8_t val) {
    if (idx >= src.size()) throw vm::byte_code_error("failed to patch ins");
    src[idx].rs1 = val;
}