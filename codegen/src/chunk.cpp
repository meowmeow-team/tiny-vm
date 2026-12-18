#include "../include/chunk.hpp"

#include <iostream>

#include "../../core/exception.hpp"

Chunk::Chunk() : byte_code(), gl_pool(), gl_name_pool() {}

void Chunk::push_gl_var(const std::string& name, std::any value) {
    size_t idx = gl_pool.size();
    gl_pool.push_back(value);

    gl_name_pool.emplace(name, idx);
}

std::any Chunk::get_gl(size_t idx) const { return gl_pool.at(idx); }

void Chunk::set_gl(size_t idx, std::any value) {
    if (idx >= gl_pool.size())
        throw vm::codegen_error("global index out of bounds");
    gl_pool[idx] = std::move(value);
}

size_t Chunk::get_gl_size() const noexcept { return gl_pool.size(); }

const std::unordered_map<std::string, size_t>& Chunk::get_global_names()
    const noexcept {
    return gl_name_pool;
}

size_t Chunk::find_gl_idx(const std::string& name) const {
    auto it = gl_name_pool.find(name);
    if (it == gl_name_pool.end())
        throw vm::codegen_error("failed to find idx by name in the chunk pool");

    return it->second;
}

std::ostream& operator<<(std::ostream& out, const Chunk& chunk) {
    const char* next = "\n";
    out << "chunk global pool: " << next;

    for (const auto& [name, idx] : chunk.gl_name_pool) {
        const auto& val = chunk.gl_pool[idx];
        out << " - name: " << name << " -> value: ";
        if (const auto* v = std::any_cast<int>(&val)) {
            out << *v;
        } else if (const auto* v = std::any_cast<char>(&val)) {
            out << static_cast<int>(*v);
        } else if (const auto* v = std::any_cast<std::string>(&val)) {
            out << *v;
        } else {
            out << "<unknown>";
        }
        out << next;
    }

    out << next << "chunk byte code: " << next;
    out << chunk.byte_code << next;
    return out;
}
