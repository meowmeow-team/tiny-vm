#pragma once

#include <string>
#include <string_view>

#include "../../codegen/include/chunk.hpp"

namespace assembler {

struct AssembleOptions {
    bool auto_halt = true;  // append HALT if assembled chunk does not end with one
};

class Assembler {
   public:
    static Chunk assemble(std::string_view       source,
                          const AssembleOptions& opts = {});
    static Chunk assemble_file(const std::string&     path,
                               const AssembleOptions& opts = {});
};

}  // namespace assembler
