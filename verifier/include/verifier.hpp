#pragma once

#include <cstddef>
#include <cstdint>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

#include "../../codegen/include/chunk.hpp"

namespace verifier {

inline constexpr uint8_t kMaxRegs = 32;

struct Diagnostic {
    size_t      pc = 0;
    std::string func_name;
    std::string message;
};

struct FunctionReport {
    std::string name;
    size_t      start_pc = 0;
    size_t      end_pc = 0;
    size_t      reachable_ins = 0;
    size_t      unreachable_ins = 0;
    uint8_t     max_arg_depth = 0;
    uint32_t    used_regs_mask = 0;
};

struct VerificationReport {
    std::vector<Diagnostic>     errors;
    std::vector<Diagnostic>     warnings;
    std::vector<FunctionReport> functions;

    [[nodiscard]] bool        ok() const noexcept { return errors.empty(); }
    [[nodiscard]] std::string format() const;
};

struct VerifyOptions {
    bool             require_entry_point = true;
    std::string_view entry_point = "meow";
    bool             strict_uninit_regs = false;
    bool             allow_unreachable = true;
};

class BytecodeVerifier {
   public:
    static VerificationReport verify(const Chunk&         chunk,
                                     const VerifyOptions& opts = {});
    static void               verify_or_throw(const Chunk&         chunk,
                                              const VerifyOptions& opts = {});
};

std::ostream& operator<<(std::ostream& out, const VerificationReport& report);

}  // namespace verifier
