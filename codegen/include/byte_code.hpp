#pragma once

#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "instruction.hpp"

class ByteCode {
   public:
    ByteCode();

    void push_func(const std::string&     name,
                   std::optional<uint8_t> arity = std::nullopt);
    void push_ins(Opcode opcode, uint8_t rd = 0, uint8_t rs1 = 0,
                  uint8_t rs2 = 0);

    std::optional<Instruction> get_last_ins() const noexcept;
    Instruction                get_ins(size_t idx) const;
    size_t                     get_size() const noexcept;

    const std::vector<Instruction>&        get_code() const noexcept;
    const std::map<uint32_t, std::string>& get_funcs() const noexcept;

    std::optional<std::string> find_func(size_t idx) const noexcept;
    std::optional<uint32_t> find_func(const std::string& name) const noexcept;
    std::optional<uint8_t>  get_func_arity(size_t idx) const noexcept;
    std::optional<uint8_t>  get_func_arity(
         const std::string& name) const noexcept;

    friend std::ostream& operator<<(std::ostream& out, const ByteCode& bc);
    void patch_rs1(size_t idx, uint8_t val);
    void patch_jump(size_t idx, size_t target);

   private:
    std::vector<Instruction> src;  // all program instructions

    std::unordered_map<std::string, uint32_t>
        funcs_defs;  // first arg - name of func
                     // second arg - index in src vector
    std::map<uint32_t, std::string>
        funcs_idx;  // first arg - index in src vector
                    // second arg - name of func
    std::unordered_map<uint32_t, uint8_t> funcs_arity;
};
