#pragma once

#include <ostream>
#include <string>

#include "../../codegen/include/chunk.hpp"

namespace assembler {

struct DisasmOptions {
    bool show_pc = false;  // append "; pc=N" address comments
};

class Disassembler {
   public:
    static std::string disassemble(const Chunk&         chunk,
                                   const DisasmOptions& opts = {});
    static void        disassemble_to_stream(const Chunk&         chunk,
                                             std::ostream&        out,
                                             const DisasmOptions& opts = {});
};

}  // namespace assembler
