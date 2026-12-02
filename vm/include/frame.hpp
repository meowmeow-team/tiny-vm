#pragma once

#include <array>
#include <cstdint>

#define REG_AMOUNT 32

struct Frame {
    uint32_t ret_ins;
    uint8_t  ret_reg;

    std::array<int32_t, REG_AMOUNT> regs;
};
