#include "../include/vm.hpp"

#include <iostream>

#include "../../core/exception.hpp"

VM::VM() : out(nullptr), chunk(), func_nesting(0), ret_value() {}

VM::VM(Chunk chunk)
    : out(nullptr), chunk(std::move(chunk)), func_nesting(0), ret_value() {}

void VM::load(Chunk chunk) {
    this->chunk = std::move(chunk);
    func_nesting = 0;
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

    uint32_t temp_ins = 0;
    while (temp_ins < bc.get_size()) {
        auto opt = bc.find_func(temp_ins);
        if (opt) {
            if (*opt == ENTRY_POINT) {
                Frame mainframe{temp_ins, 0, {}, true};
                fm_stack.push(std::move(mainframe));
                return;
            }
        }

        temp_ins++;
    }
}

void VM::execute() {
    auto& bc = chunk.byte_code;
    auto& fm = fm_stack.top();
    auto& regs = fm.regs;

    std::array<uint8_t, REG_AMOUNT> temp_args;
    uint8_t                         last_arg = 0;

    auto opt = bc.find_func(fm.cur_ins);
    if (!opt) throw vm::vms_error("failed to find name of func to print it");

    log("-> executing func: ", *opt);
    while (fm.cur_ins < bc.get_size()) {
        const auto ins = bc.get_ins(fm.cur_ins);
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
            case Opcode::ARG:
                temp_args[last_arg++] = regs[ins.rd];
                break;
            case Opcode::ARG_GL:
                // TODO GLOBAL POOL OF VARILARPES;
                break;
            case Opcode::ARG_CONST:
                temp_args[last_arg++] = ins.rd;
                break;
            case Opcode::CALL_DISCARD: {
                Frame fm_func{ins.rs1, static_cast<uint8_t>(regs[ins.rd]),
                              std::move(temp_args), false};
                temp_args = {};
                last_arg = 0;

                fm_stack.push(std::move(fm_func));

                log("executing CALL_DISCARD");
                execute();
                fm.cur_ins++;
                break;
            }
            case Opcode::CALL:
                break;
            case Opcode::PRINT:
                if (out) {
                    *out << static_cast<int>(temp_args[0]) << '\n';
                }
                break;
            case Opcode::RET: {
                if (fm_stack.size() == 1) {
                    // means entry point
                    ret_value = static_cast<int>(regs[ins.rd]);
                    fm_stack.pop();
                    log("executing MAIN RET");
                    return;
                }

                fm_stack.pop();
                auto dest = fm_stack.top();
                dest.regs[fm.ret_reg] = regs[ins.rd];
                log("-> end func, executing RET");
                return;
            }
            case Opcode::HALT:
                return;
            default:
                throw vm::vms_error("unsupported opcode");
        }

        fm.cur_ins++;
    }

    return;
}

void VM::out_exit_code() {
    if (!ret_value.has_value()) throw vm::vms_error("failed to get exit code");

    std::string val;
    if (const auto* s = std::any_cast<int>(&ret_value)) {
        val = std::to_string(*s);
    } else if (const auto* s = std::any_cast<char>(&ret_value)) {
        val = std::to_string(*s);
    } else {
        log("failed to find the type of exit code");
    }

    log("program ended with exit code: ", val);
}
