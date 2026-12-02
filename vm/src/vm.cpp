#include "../include/vm.hpp"

#include <iostream>

#include "../../core/exception.hpp"

VM::VM()
    : regs(),
      cur_ins(0),
      out(nullptr),
      chunk(),
      cur_func(Func::NONE),
      func_nesting(0),
      saved_ins{},
      ret_value() {}

VM::VM(Chunk chunk)
    : regs(),
      cur_ins(0),
      out(nullptr),
      chunk(std::move(chunk)),
      cur_func(Func::NONE),
      func_nesting(0),
      saved_ins{},
      ret_value() {}

void VM::load(Chunk chunk) {
    this->chunk = std::move(chunk);
    regs.fill(0);
    cur_ins = 0;
    cur_func = Func::NONE;
    func_nesting = 0;
    saved_ins = {};
    ret_value.reset();
}

void VM::enable_logging(std::ostream* out) {
    if (!out) throw vm::vms_error("failed to enable logging: out is nullptr");
    this->out = out;
}

void VM::disable_logging() noexcept {
    if (out) out = nullptr;
}

void VM::run() {
    auto& bc = chunk.byte_code;
    bool  has_func = false;

    crawling();
    execute();
    out_exit_code();
}

void VM::crawling() {
    auto& bc = chunk.byte_code;
    while (cur_ins < bc.get_size()) {
        auto opt = bc.find_func(cur_ins);
        if (opt) {
            if (*opt == ENTRY_POINT) {
                cur_func = Func::MAIN;
                func_nesting = 1;
                return;
            }
        }

        cur_ins++;
    }
}

void VM::execute() {
    auto check_reg = [](uint8_t r) {
        if (r >= REG_AMOUNT)
            throw vm::vms_error("register index out of bounds");
    };

    auto& bc = chunk.byte_code;
    while (cur_ins < bc.get_size()) {
        const auto ins = bc.get_ins(cur_ins);
        switch (ins.opcode) {
            case Opcode::MOV:
                check_reg(ins.rd);
                check_reg(ins.rs1);
                regs[ins.rd] = regs[ins.rs1];
                log("executing MOV: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1));
                break;
            case Opcode::LOAD_CONST:
                check_reg(ins.rd);
                regs[ins.rd] = ins.rs1;
                log("executing LOAD_CONST: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1));
                break;
            case Opcode::ADD:
                check_reg(ins.rd);
                check_reg(ins.rs1);
                check_reg(ins.rs2);
                regs[ins.rd] = regs[ins.rs1] + regs[ins.rs2];
                log("executing ADD: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1), " + ",
                    static_cast<int>(ins.rs2));
                break;
            case Opcode::SUB:
                check_reg(ins.rd);
                check_reg(ins.rs1);
                check_reg(ins.rs2);
                regs[ins.rd] = regs[ins.rs1] - regs[ins.rs2];
                log("executing SUB: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1), " - ",
                    static_cast<int>(ins.rs2));
                break;
            case Opcode::EQ:
                check_reg(ins.rd);
                check_reg(ins.rs1);
                check_reg(ins.rs2);
                regs[ins.rd] = (regs[ins.rs1] == regs[ins.rs2]) ? 1 : 0;
                log("executing EQ: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1), " == ",
                    static_cast<int>(ins.rs2));
                break;
            case Opcode::NEQ:
                check_reg(ins.rd);
                check_reg(ins.rs1);
                check_reg(ins.rs2);
                regs[ins.rd] = (regs[ins.rs1] != regs[ins.rs2]) ? 1 : 0;
                log("executing NEQ: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1), " != ",
                    static_cast<int>(ins.rs2));
                break;
            case Opcode::LT:
                check_reg(ins.rd);
                check_reg(ins.rs1);
                check_reg(ins.rs2);
                regs[ins.rd] = (regs[ins.rs1] < regs[ins.rs2]) ? 1 : 0;
                log("executing LT: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1), " < ",
                    static_cast<int>(ins.rs2));
                break;
            case Opcode::GT:
                check_reg(ins.rd);
                check_reg(ins.rs1);
                check_reg(ins.rs2);
                regs[ins.rd] = (regs[ins.rs1] > regs[ins.rs2]) ? 1 : 0;
                log("executing GT: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1), " > ",
                    static_cast<int>(ins.rs2));
                break;
            case Opcode::LE:
                check_reg(ins.rd);
                check_reg(ins.rs1);
                check_reg(ins.rs2);
                regs[ins.rd] = (regs[ins.rs1] <= regs[ins.rs2]) ? 1 : 0;
                log("executing LE: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1), " <= ",
                    static_cast<int>(ins.rs2));
                break;
            case Opcode::GE:
                check_reg(ins.rd);
                check_reg(ins.rs1);
                check_reg(ins.rs2);
                regs[ins.rd] = (regs[ins.rs1] >= regs[ins.rs2]) ? 1 : 0;
                log("executing GE: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1), " >= ",
                    static_cast<int>(ins.rs2));
                break;
            case Opcode::AND:
                check_reg(ins.rd);
                check_reg(ins.rs1);
                check_reg(ins.rs2);
                regs[ins.rd] = (regs[ins.rs1] && regs[ins.rs2]) ? 1 : 0;
                log("executing AND: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1), " && ",
                    static_cast<int>(ins.rs2));
                break;
            case Opcode::OR:
                check_reg(ins.rd);
                check_reg(ins.rs1);
                check_reg(ins.rs2);
                regs[ins.rd] = (regs[ins.rs1] || regs[ins.rs2]) ? 1 : 0;
                log("executing OR: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1), " || ",
                    static_cast<int>(ins.rs2));
                break;
            case Opcode::MUL:
                check_reg(ins.rd);
                check_reg(ins.rs1);
                check_reg(ins.rs2);
                regs[ins.rd] = regs[ins.rs1] * regs[ins.rs2];
                log("executing MUL: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1), " * ",
                    static_cast<int>(ins.rs2));
                break;
            case Opcode::DIV:
                check_reg(ins.rd);
                check_reg(ins.rs1);
                check_reg(ins.rs2);
                if (regs[ins.rs2] == 0) throw vm::vms_error("division by zero");
                regs[ins.rd] = regs[ins.rs1] / regs[ins.rs2];
                log("executing DIV: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1), " / ",
                    static_cast<int>(ins.rs2));
                break;
            case Opcode::RET:
                if (cur_func == Func::MAIN) {
                    check_reg(ins.rd);
                    ret_value = regs[ins.rd];
                    return;
                }
                func_nesting--;
                break;
            case Opcode::HALT:
                return;
            default:
                throw vm::vms_error("unsupported opcode");
        }

        cur_ins++;
    }
}

void VM::out_exit_code() {
    if (!ret_value.has_value()) throw vm::vms_error("failed to get exit code");

    std::string val;
    if (const auto* s = std::any_cast<int>(&ret_value)) {
        val = std::to_string(*s);
    } else if (const auto* s = std::any_cast<char>(&ret_value)) {
        val = std::to_string(*s);
    }

    log("program ended with exit code: ", val);
}
