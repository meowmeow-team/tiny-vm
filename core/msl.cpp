#include "msl.hpp"

bool msl::contains(const std::string& name) noexcept {
    auto it = funcs.find(name);
    return it != funcs.end();
}

semantic::Func msl::get(const std::string& name) {
    auto it = funcs.find(name);
    return it->second;
}

Opcode msl::get_opcode(const std::string& name) {
    auto it = funcs_opcode.find(name);
    return it->second;
}
