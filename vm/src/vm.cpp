#include "../include/vm.hpp"

#include <iostream>

#include "../../core/exception.hpp"

VM::VM()
    : regs(),
      cur_ins(0),
      out(nullptr),
      chunk(),
      func_nesting(0),
      saved_ins{},
      ret_value() {}

VM::VM(Chunk chunk)
    : regs(),
      cur_ins(0),
      out(nullptr),
      chunk(std::move(chunk)),
      func_nesting(0),
      saved_ins{},
      ret_value() {}

void VM::load(Chunk chunk) {
    this->chunk = std::move(chunk);
    cur_ins = 0;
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
                func_nesting = 0;
                return;
            }
        }

        cur_ins++;
    }
}

void VM::execute() {
    auto& bc = chunk.byte_code;
    while (cur_ins < bc.get_size()) {
        const auto ins = bc.get_ins(cur_ins);
        switch (ins.opcode) {
            case Opcode::MOV:
                regs[ins.rd] = regs[ins.rs1];
                log("executing MOV: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1));
                break;
            case Opcode::LOAD_CONST:
                regs[ins.rd] = ins.rs1;
                log("executing LOAD_CONST: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1));
                break;
            case Opcode::ADD:
                regs[ins.rd] = regs[ins.rs1] + regs[ins.rs2];
                log("executing ADD: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1), " + ",
                    static_cast<int>(ins.rs2));
                break;
            case Opcode::SUB:
                regs[ins.rd] = regs[ins.rs1] - regs[ins.rs2];
                log("executing SUB: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1), " - ",
                    static_cast<int>(ins.rs2));
                break;
            case Opcode::EQ:
                regs[ins.rd] = (regs[ins.rs1] == regs[ins.rs2]) ? 1 : 0;
                log("executing EQ: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1),
                    " == ", static_cast<int>(ins.rs2));
                break;
            case Opcode::NEQ:
                regs[ins.rd] = (regs[ins.rs1] != regs[ins.rs2]) ? 1 : 0;
                log("executing NEQ: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1),
                    " != ", static_cast<int>(ins.rs2));
                break;
            case Opcode::LT:
                regs[ins.rd] = (regs[ins.rs1] < regs[ins.rs2]) ? 1 : 0;
                log("executing LT: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1), " < ",
                    static_cast<int>(ins.rs2));
                break;
            case Opcode::GT:
                regs[ins.rd] = (regs[ins.rs1] > regs[ins.rs2]) ? 1 : 0;
                log("executing GT: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1), " > ",
                    static_cast<int>(ins.rs2));
                break;
            case Opcode::LE:
                regs[ins.rd] = (regs[ins.rs1] <= regs[ins.rs2]) ? 1 : 0;
                log("executing LE: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1),
                    " <= ", static_cast<int>(ins.rs2));
                break;
            case Opcode::GE:
                regs[ins.rd] = (regs[ins.rs1] >= regs[ins.rs2]) ? 1 : 0;
                log("executing GE: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1),
                    " >= ", static_cast<int>(ins.rs2));
                break;
            case Opcode::AND:
                regs[ins.rd] = (regs[ins.rs1] && regs[ins.rs2]) ? 1 : 0;
                log("executing AND: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1), " && ",
                    static_cast<int>(ins.rs2));
                break;
            case Opcode::OR:
                regs[ins.rd] = (regs[ins.rs1] || regs[ins.rs2]) ? 1 : 0;
                log("executing OR: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1), " || ",
                    static_cast<int>(ins.rs2));
                break;
            case Opcode::MUL:
                regs[ins.rd] = regs[ins.rs1] * regs[ins.rs2];
                log("executing MUL: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1), " * ",
                    static_cast<int>(ins.rs2));
                break;
            case Opcode::DIV:
                if (regs[ins.rs2] == 0) throw vm::vms_error("division by zero");
                regs[ins.rd] = regs[ins.rs1] / regs[ins.rs2];
                log("executing DIV: ", static_cast<int>(ins.rd), " <- ",
                    static_cast<int>(ins.rs1), " / ",
                    static_cast<int>(ins.rs2));
                break;
            case Opcode::CALL:
                saved_ins.push(cur_ins + 1);
                break;
            case Opcode::RET:
                if (func_nesting == 0) {
                    // means main func
                    ret_value = regs[ins.rd];
                    return;
                }

                func_nesting--;
                cur_ins = saved_ins.top();
                saved_ins.pop();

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
