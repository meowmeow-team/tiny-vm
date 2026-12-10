#include "../include/vm.hpp"

#include <iostream>

#include "../../core/exception.hpp"

VM::VM()
    : out(nullptr), chunk(), func_nesting(0), cur_fm(nullptr), ret_value() {}

VM::VM(Chunk chunk)
    : out(nullptr),
      chunk(std::move(chunk)),
      func_nesting(0),
      cur_fm(nullptr),
      ret_value() {}

void VM::load(Chunk chunk) {
    this->chunk = std::move(chunk);
    func_nesting = 0;
    fm_stack = {};
    cur_fm = nullptr;
    ret_value.reset();
}

void VM::enable_logging(std::ostream* out) {
    if (!out) throw vm::vms_error("failed to enable logging: out is nullptr");
    this->out = out;
}

void VM::disable_logging() noexcept {
    if (out) out = nullptr;
}

void VM::verify() const {
    auto& bc = const_cast<ByteCode&>(chunk.byte_code);

    auto check_reg = [](uint8_t r) {
        if (r >= REG_AMOUNT) {
            throw vm::vms_error("register index out of bounds");
        }
    };

    for (size_t i = 0; i < bc.get_size(); ++i) {
        const auto ins = bc.get_ins(i);
        switch (ins.opcode) {
            case Opcode::ADD:
            case Opcode::SUB:
            case Opcode::MUL:
            case Opcode::DIV:
            case Opcode::EQ:
            case Opcode::NEQ:
            case Opcode::LT:
            case Opcode::GT:
            case Opcode::LE:
            case Opcode::GE:
            case Opcode::AND:
            case Opcode::OR:
            case Opcode::BIT_AND:
            case Opcode::BIT_OR:
            case Opcode::BIT_XOR:
                check_reg(ins.rd);
                check_reg(ins.rs1);
                check_reg(ins.rs2);
                break;
            case Opcode::MOV:
            case Opcode::BIT_NOT:
                check_reg(ins.rd);
                check_reg(ins.rs1);
                break;
            case Opcode::LOAD_CONST:
            case Opcode::ARG:
            case Opcode::RET:
                check_reg(ins.rd);
                break;
            case Opcode::LOAD_GL:
                check_reg(ins.rd);
                if (ins.rs1 >= chunk.get_gl_size()) {
                    throw vm::vms_error("global index out of bounds");
                }
                break;
            case Opcode::STORE_GL:
                check_reg(ins.rs1);
                if (ins.rd >= chunk.get_gl_size()) {
                    throw vm::vms_error("global index out of bounds");
                }
                break;
            case Opcode::ARG_GL:
                if (ins.rd >= chunk.get_gl_size()) {
                    throw vm::vms_error("global index out of bounds");
                }
                break;
            case Opcode::JMP: {
                const uint32_t target =
                    (static_cast<uint32_t>(ins.rs1) << 8) | ins.rs2;
                if (target >= bc.get_size()) {
                    throw vm::vms_error("jump target out of bounds");
                }
                break;
            }
            case Opcode::JMP_IF_FALSE: {
                check_reg(ins.rd);
                const uint32_t target =
                    (static_cast<uint32_t>(ins.rs1) << 8) | ins.rs2;
                if (target >= bc.get_size()) {
                    throw vm::vms_error("jump target out of bounds");
                }
                break;
            }
            case Opcode::CALL:
                check_reg(ins.rd);
                if (ins.rs1 >= bc.get_size()) {
                    throw vm::vms_error("call target out of bounds");
                }
                break;
            case Opcode::CALL_DISCARD:
                if (ins.rs1 >= bc.get_size()) {
                    throw vm::vms_error("call target out of bounds");
                }
                break;
            case Opcode::PRINT:
            case Opcode::ARG_CONST:
            case Opcode::HALT:
                break;
            default:
                throw vm::vms_error("unsupported opcode");
        }
    }
}

void VM::run() {
    fm_stack = {};
    ret_value.reset();

    verify();
    crawling();
    if (fm_stack.empty())
        throw vm::vms_error("entry point function 'meow' not found");

    execute();
    out_exit_code();
}

void VM::crawling() {
    auto& bc = chunk.byte_code;

    uint32_t temp_ins = 0;
    while (temp_ins < bc.get_size()) {
        auto opt = bc.find_func(temp_ins);
        if (opt && *opt == ENTRY_POINT) {
            Frame mainframe{temp_ins, 0, {}, true};
            fm_stack.push(std::move(mainframe));
            return;
        }
        temp_ins++;
    }
}

void VM::execute() {
    auto& bc = chunk.byte_code;
    auto& fm = fm_stack.top();
    auto& regs = fm.regs;

    std::array<int32_t, REG_AMOUNT> temp_args{};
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
            case Opcode::LOAD_GL: {
                const auto val = chunk.get_gl(ins.rs1);
                if (const auto* iv = std::any_cast<int>(&val)) {
                    regs[ins.rd] = *iv;
                } else if (const auto* cv = std::any_cast<char>(&val)) {
                    regs[ins.rd] = static_cast<int32_t>(*cv);
                } else {
                    throw vm::vms_error("unsupported global type in LOAD_GL");
                }
                break;
            }
            case Opcode::STORE_GL: {
                const auto cur = chunk.get_gl(ins.rd);
                if (cur.type() == typeid(char)) {
                    chunk.set_gl(ins.rd, static_cast<char>(regs[ins.rs1]));
                } else {
                    chunk.set_gl(ins.rd, static_cast<int>(regs[ins.rs1]));
                }
                break;
            }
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
            case Opcode::EQ:
                regs[ins.rd] = (regs[ins.rs1] == regs[ins.rs2]) ? 1 : 0;
                break;
            case Opcode::NEQ:
                regs[ins.rd] = (regs[ins.rs1] != regs[ins.rs2]) ? 1 : 0;
                break;
            case Opcode::LT:
                regs[ins.rd] = (regs[ins.rs1] < regs[ins.rs2]) ? 1 : 0;
                break;
            case Opcode::GT:
                regs[ins.rd] = (regs[ins.rs1] > regs[ins.rs2]) ? 1 : 0;
                break;
            case Opcode::LE:
                regs[ins.rd] = (regs[ins.rs1] <= regs[ins.rs2]) ? 1 : 0;
                break;
            case Opcode::GE:
                regs[ins.rd] = (regs[ins.rs1] >= regs[ins.rs2]) ? 1 : 0;
                break;
            case Opcode::AND:
                regs[ins.rd] = (regs[ins.rs1] && regs[ins.rs2]) ? 1 : 0;
                break;
            case Opcode::OR:
                regs[ins.rd] = (regs[ins.rs1] || regs[ins.rs2]) ? 1 : 0;
                break;
            case Opcode::ARG:
                if (last_arg >= REG_AMOUNT)
                    throw vm::vms_error("too many function arguments");
                temp_args[last_arg++] = regs[ins.rd];
                break;
            case Opcode::ARG_GL: {
                if (last_arg >= REG_AMOUNT)
                    throw vm::vms_error("too many function arguments");
                const auto val = chunk.get_gl(ins.rd);
                if (const auto* iv = std::any_cast<int>(&val)) {
                    temp_args[last_arg++] = *iv;
                } else if (const auto* cv = std::any_cast<char>(&val)) {
                    temp_args[last_arg++] = static_cast<int32_t>(*cv);
                } else {
                    throw vm::vms_error("unsupported global type in ARG_GL");
                }
                break;
            }
            case Opcode::ARG_CONST:
                if (last_arg >= REG_AMOUNT)
                    throw vm::vms_error("too many function arguments");
                temp_args[last_arg++] = ins.rd;
                break;
            case Opcode::JMP: {
                const uint32_t target =
                    (static_cast<uint32_t>(ins.rs1) << 8) | ins.rs2;
                fm.cur_ins = target;
                continue;
            }
            case Opcode::JMP_IF_FALSE: {
                if (regs[ins.rd] == 0) {
                    const uint32_t target =
                        (static_cast<uint32_t>(ins.rs1) << 8) | ins.rs2;
                    fm.cur_ins = target;
                    continue;
                }
                break;
            }
            case Opcode::CALL_DISCARD:
            case Opcode::CALL: {
                if (fm_stack.size() >= 1024) {
                    throw vm::vms_error("call stack overflow");
                }
                const bool is_discard = (ins.opcode == Opcode::CALL_DISCARD);
                Frame      fm_func{ins.rs1, ins.rd, temp_args, is_discard};
                temp_args.fill(0);
                last_arg = 0;

                fm_stack.push(std::move(fm_func));
                log(is_discard ? "executing CALL_DISCARD" : "executing CALL");
                execute();
                break;
            }
            case Opcode::PRINT:
                if (out) {
                    *out << temp_args[0] << '\n';
                } else {
                    std::cout << temp_args[0] << '\n';
                }
                temp_args.fill(0);
                last_arg = 0;
                break;
            case Opcode::RET: {
                const int32_t ret_val = regs[ins.rd];
                const uint8_t dest_reg = fm.ret_reg;
                const bool    discard = fm.is_discard;

                if (fm_stack.size() == 1) {
                    ret_value = static_cast<int>(ret_val);
                    fm_stack.pop();
                    log("executing MAIN RET");
                    return;
                }

                fm_stack.pop();
                if (!discard) {
                    auto& dest = fm_stack.top();
                    dest.regs[dest_reg] = ret_val;
                }
                log("-> end func, executing RET");
                return;
            }
            case Opcode::HALT:
                if (fm_stack.size() == 1 && !ret_value.has_value()) {
                    throw vm::vms_error("program halted without return");
                }
                return;
            case Opcode::BIT_AND:
                regs[ins.rd] = regs[ins.rs1] & regs[ins.rs2];
                break;
            case Opcode::BIT_OR:
                regs[ins.rd] = regs[ins.rs1] | regs[ins.rs2];
                break;
            case Opcode::BIT_XOR:
                regs[ins.rd] = regs[ins.rs1] ^ regs[ins.rs2];
                break;
            case Opcode::BIT_NOT:
                regs[ins.rd] = ~regs[ins.rs1];
                break;
            default:
                throw vm::vms_error("unsupported opcode");
        }

        fm.cur_ins++;
    }
}

void VM::out_exit_code() {
    if (!ret_value.has_value()) {
        log("program ended without explicit return value");
        return;
    }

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
