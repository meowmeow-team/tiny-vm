#pragma once

#include <array>
#include <cstdint>

#define REG_AMOUNT 32

struct Frame {
    uint32_t cur_ins;  // current executing instruction
    uint8_t  ret_reg;  // in what register we should put resulr

    std::array<int32_t, REG_AMOUNT> regs;  // just regs

    bool is_discard;  // true if return value should be discarded (CALL_DISCARD)
};
