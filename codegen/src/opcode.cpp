#include "../include/opcode.hpp"

#include "../../core/exception.hpp"
#include "../include/opcode_spec.hpp"

std::string opcode::opcode_to_str(Opcode opcode) {
    const auto* spec = find_spec(opcode);
    if (!spec) throw vm::codegen_error("failed to find opcode str");

    return std::string(spec->name);
}

std::optional<Opcode> opcode::str_to_opcode(std::string_view name) noexcept {
    for (const auto& spec : kOpcodeSpecs) {
        if (spec.name == name) return spec.op;
    }
    return std::nullopt;
}
