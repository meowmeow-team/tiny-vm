#include "../include/codegen.hpp"

#include "../../core/exception.hpp"
#include "../../core/msl.hpp"

CodeGen::CodeGen(SourceManager& source_manager, const VarUsageMap* var_usage)
    : source_manager(source_manager),
      var_usage(var_usage),
      cur_is_func(false),
      cur_meta{},
      next_arg(0),
      is_murrspace(false),
      cur_ms("") {}
      chunk{},
      pending_calls{} {}

Chunk CodeGen::gen(AST::Node* node) {
    if (!node) throw vm::codegen_error("failed to gen: node is nullptr");

    cur_is_func = false;
    cur_meta = {};
    chunk = {};
    pending_calls.clear();

    gen_generic(node);

    for (const auto& pc : pending_calls) {
        auto opt = chunk.byte_code.find_func(pc.func_name);
        if (!opt) throw vm::codegen_error("failed to resolve func call");
        if (*opt > 255) {
            throw vm::codegen_error("function address exceeds uint8_t");
        }
        chunk.byte_code.patch_rs1(pc.ins_idx, static_cast<uint8_t>(*opt));
    }

    chunk.byte_code.push_ins(Opcode::HALT);
    return chunk;
}

void CodeGen::gen_generic(AST::Node* node) {
    if (!node) throw vm::codegen_error("failed to gen: node is nullptr");

    switch (node->type) {
        case AST::UNIT_DECL:
            gen_unit(static_cast<AST::UnitDecl*>(node));
            break;
        case AST::MURRSPACE_DECL:
            gen_murrspace(static_cast<AST::MurrspaceDecl*>(node));
            break;
        case AST::COMPOUND_STMT:
            gen_compound(static_cast<AST::CompoundStmt*>(node));
            break;
        case AST::FUNC_CALL_DECL:
            gen_func_call(static_cast<AST::FuncCallDecl*>(node), nullptr);
            break;
        case AST::FUNC_DECL:
            gen_func(static_cast<AST::FunctionDecl*>(node));
            break;
        case AST::PARAM_DECL:
            gen_param(static_cast<AST::ParamDecl*>(node));
            break;
        case AST::VARIABLE_DECL:
            gen_var_decl(static_cast<AST::VariableDecl*>(node));
            break;
        case AST::ASSIGN_STMT:
            gen_assign_decl(static_cast<AST::AssignStmt*>(node));
            break;
        case AST::RET_STMT:
            gen_ret_stmt(static_cast<AST::RetStmt*>(node));
            break;
        default:
            throw vm::codegen_error("failed to gen: unknown type of node");
    }
}

void CodeGen::gen_unit(AST::UnitDecl* unit) {
    for (const auto& kid : unit->kids) {
        if (!kid) continue;
        gen_generic(kid.get());
    }
}

void CodeGen::gen_murrspace(AST::MurrspaceDecl* decl) {
    is_murrspace = true;
    cur_ms = source_manager.get(decl->ref_idx).get_lexeme();

    gen_compound(static_cast<AST::CompoundStmt*>(decl->kids[0].get()));

    is_murrspace = false;
}

void CodeGen::gen_compound(AST::CompoundStmt* stmt) {
    for (const auto& kid : stmt->kids) {
        if (!kid) continue;
        gen_generic(kid.get());
    }
}

void CodeGen::gen_func(AST::FunctionDecl* func) {
    cur_is_func = true;
    cur_meta = {};

    const auto& raw_name = source_manager.get(func->ref_idx);
    std::string name = raw_name.get_lexeme();
    if (is_murrspace) name = name + "$" + cur_ms;
    chunk.byte_code.push_func(name);
    const auto& fname = source_manager.get(func->ref_idx).get_lexeme();
    if (var_usage) {
        auto it = var_usage->find(fname);
        if (it != var_usage->end()) {
            cur_meta.remaining_uses = it->second;
        }
    }

    const size_t func_start = chunk.byte_code.get_size();
    chunk.byte_code.push_func(fname);

    for (const auto& kiddo : func->kids) {
        if (!kiddo) continue;
        if (kiddo->type == AST::COMPOUND_STMT) {
            // Все параметры уже заняли r0..r(k-1); теперь освобождаем неиспользуемые
            flush_dead_vars();
        }
        gen_generic(kiddo.get());
    }

    auto opt = chunk.byte_code.get_last_ins();
    if (chunk.byte_code.get_size() == func_start || !opt ||
        opt->opcode != Opcode::RET) {
        chunk.byte_code.push_ins(Opcode::RET);
    }

    cur_is_func = false;
}

void CodeGen::gen_func_call(AST::FuncCallDecl* decl, uint8_t* dest_reg) {
    struct PreparedArg {
        Opcode  opcode;
        uint8_t operand;
    };

    std::vector<PreparedArg> prepared;
    std::vector<uint8_t>     tmp_regs;
    prepared.reserve(decl->kids.size());

    for (const auto& kid : decl->kids) {
        if (!kid) continue;

        if (kid->type == AST::ARG_DECL || kid->type == AST::REF_VAR_DECL) {
            const auto& name = source_manager.get(kid->ref_idx).get_lexeme();
            auto        meta = find_var_meta(name);
            Opcode      op = (meta.get_loc() == VarMeta::GLOBAL)
                                 ? Opcode::ARG_GL
                                 : Opcode::ARG;
            prepared.push_back({op, meta.get_idx()});
            if (meta.get_loc() == VarMeta::LOCAL) {
                consume_var(name);
            }
        } else if (kid->type == AST::INT_LITERAL_DECL) {
            const int64_t val =
                std::stoll(source_manager.get(kid->ref_idx).get_lexeme());
            if (val >= 0 && val <= 255) {
                prepared.push_back(
                    {Opcode::ARG_CONST, static_cast<uint8_t>(val)});
            } else {
                const uint8_t tmp = claim_reg();
                tmp_regs.push_back(tmp);
                emit_int_const(val, tmp);
                prepared.push_back({Opcode::ARG, tmp});
            }
        } else if (kid->type == AST::CHAR_LITERAL_DECL) {
            const auto& lex = source_manager.get(kid->ref_idx).get_lexeme();
            prepared.push_back(
                {Opcode::ARG_CONST, static_cast<uint8_t>(lex[1])});
        } else {
            const uint8_t tmp = claim_reg();
            tmp_regs.push_back(tmp);
            gen_expr_to_reg(kid.get(), tmp);
            prepared.push_back({Opcode::ARG, tmp});
        }
    }

    const auto& raw_name = source_manager.get(decl->ref_idx);
    std::string name = raw_name.get_lexeme();
    if (decl->has_namespace) {
        const auto& ms = source_manager.get(decl->ref_ns);
        if (ms.get_lexeme() == msl::msl_name) {
            gen_msl_func(name);
            return;
        }
        name = name + "$" + source_manager.get(decl->ref_ns).get_lexeme();
    }

    auto reg = claim_reg();
    auto opt = chunk.byte_code.find_func(name);
    if (!opt) throw vm::codegen_error("fail;ed to find func name");
    for (const auto& arg : prepared) {
        chunk.byte_code.push_ins(arg.opcode, arg.operand);
    }

    const auto&   name = source_manager.get(decl->ref_idx).get_lexeme();
    auto          opt = chunk.byte_code.find_func(name);
    const uint8_t target_addr = opt ? static_cast<uint8_t>(*opt) : 0;
    const size_t  call_idx = chunk.byte_code.get_size();

    if (dest_reg) {
        chunk.byte_code.push_ins(Opcode::CALL, *dest_reg, target_addr);
    } else {
        chunk.byte_code.push_ins(Opcode::CALL_DISCARD, 0, target_addr);
    }

    if (!opt) {
        pending_calls.push_back({call_idx, name});
    }

    for (uint8_t r : tmp_regs) {
        release_reg(r);
    }
    if (!dest_reg) {
        flush_dead_vars();
    }
}

void CodeGen::gen_param(AST::ParamDecl* param) {
    if (!cur_is_func) throw vm::codegen_error("how is it even possible");

    const auto& name = source_manager.get(param->ref_idx);
    const auto& type = source_manager.get(param->ref_type);

    push_scope_meta(name.get_lexeme(), type.get_lexeme());
}

void CodeGen::gen_var_decl(AST::VariableDecl* decl) {
    const auto& name = source_manager.get(decl->ref_idx);
    const auto& type = source_manager.get(decl->ref_type);

    if (!cur_is_func) {
        chunk.push_gl_var(name.get_lexeme(), convert_lexeme(type, nullptr));
    } else {
        push_scope_meta(name.get_lexeme(), type.get_lexeme());
    }
}

void CodeGen::gen_assign_decl(AST::AssignStmt* stmt) {
    const auto& lhs = stmt->kids[0];
    const auto& rhs = stmt->kids[1];

    VarMeta meta;
    if (lhs->type == AST::VARIABLE_DECL) {
        auto decl = static_cast<AST::VariableDecl*>(lhs.get());
        gen_var_decl(decl);

        const auto& name = source_manager.get(decl->ref_idx);
        meta = find_var_meta(name.get_lexeme());
    } else {
        auto        decl = static_cast<AST::RefVarDecl*>(lhs.get());
        const auto& name = source_manager.get(decl->ref_idx).get_lexeme();
        meta = find_var_meta(name);
        if (meta.get_loc() == VarMeta::LOCAL) {
            consume_var(name);
        }
    }

    gen_expression(rhs.get(), meta);
    flush_dead_vars();
}

void CodeGen::gen_ret_stmt(AST::RetStmt* stmt) {
    const auto&   kid = stmt->kids[0];
    const uint8_t reg = 0;

    if (kid->type == AST::REF_VAR_DECL) {
        const auto& name = source_manager.get(kid->ref_idx).get_lexeme();
        VarMeta     meta = find_var_meta(name);
        if (meta.get_loc() == VarMeta::GLOBAL) {
            chunk.byte_code.push_ins(Opcode::MOV, reg, meta.get_idx());
        } else {
            if (meta.get_idx() != reg) {
                chunk.byte_code.push_ins(Opcode::MOV, reg, meta.get_idx());
            }
            consume_var(name);
        }
        chunk.byte_code.push_ins(Opcode::RET, reg);
        flush_dead_vars();
        return;
    }
    
    const bool locked_r0 = !cur_meta.used_regs[reg];
    if (locked_r0) cur_meta.used_regs[reg] = true;

    gen_expr_to_reg(kid.get(), reg);
    chunk.byte_code.push_ins(Opcode::RET, reg);

    if (locked_r0) release_reg(reg);
    flush_dead_vars();
}

void CodeGen::gen_expression(AST::Node* stmt, VarMeta& var_meta) {
    if (var_meta.get_loc() == VarMeta::GLOBAL) {
        throw vm::codegen_error("global assignment is not supported yet");
    }
    gen_expr_to_reg(stmt, var_meta.get_idx());
}

void CodeGen::gen_expr_to_reg(AST::Node* stmt, uint8_t target_reg) {
    if (!stmt) throw vm::codegen_error("expression node is nullptr");

    if (stmt->type == AST::INT_LITERAL_DECL) {
        const auto& val = source_manager.get(stmt->ref_idx);
        emit_int_const(std::stoll(val.get_lexeme()), target_reg);
    } else if (stmt->type == AST::CHAR_LITERAL_DECL) {
        const auto& val = source_manager.get(stmt->ref_idx).get_lexeme();
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, target_reg,
                                 static_cast<uint8_t>(val[1]));
    } else if (stmt->type == AST::REF_VAR_DECL) {
        const auto& name = source_manager.get(stmt->ref_idx).get_lexeme();
        VarMeta     meta = find_var_meta(name);
        if (meta.get_loc() == VarMeta::GLOBAL) {
            throw vm::codegen_error("global var load is not supported yet");
        }
        if (meta.get_idx() != target_reg) {
            chunk.byte_code.push_ins(Opcode::MOV, target_reg, meta.get_idx());
        }
        consume_var(name);
    } else if (stmt->type == AST::UNARY_OPERATION) {
        if (stmt->kids.size() != 1 || !stmt->kids[0]) {
            throw vm::codegen_error("unary operation must have 1 operand");
        }
        const auto& op = source_manager.get(stmt->ref_idx).get_lexeme();
        if (op == "+") {
            gen_expr_to_reg(stmt->kids[0].get(), target_reg);
            return;
        }
        if (op == "~") {
            bool          val_tmp = false;
            const uint8_t val_reg = eval_operand(stmt->kids[0].get(), val_tmp);
            chunk.byte_code.push_ins(Opcode::BIT_NOT, target_reg, val_reg);
            if (val_tmp) release_reg(val_reg);
            return;
        }

        const uint8_t zero_reg = claim_reg();
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, zero_reg, 0);
        bool          val_tmp = false;
        const uint8_t val_reg = eval_operand(stmt->kids[0].get(), val_tmp);

        if (op == "-") {
            chunk.byte_code.push_ins(Opcode::SUB, target_reg, zero_reg,
                                     val_reg);
        } else if (op == "!") {
            chunk.byte_code.push_ins(Opcode::EQ, target_reg, val_reg, zero_reg);
        } else {
            if (val_tmp) release_reg(val_reg);
            release_reg(zero_reg);
            throw vm::codegen_error("unsupported unary operator");
        }

        if (val_tmp) release_reg(val_reg);
        release_reg(zero_reg);
    } else if (stmt->type == AST::FUNC_CALL_DECL) {
        gen_func_call(static_cast<AST::FuncCallDecl*>(stmt), &target_reg);
    } else if (stmt->type == AST::BINARY_OPERATION) {
        if (stmt->kids.size() != 2) {
            throw vm::codegen_error("binary operation must have 2 operands");
        }
        bool          lhs_tmp = false;
        bool          rhs_tmp = false;
        const uint8_t lhs_reg = eval_operand(stmt->kids[0].get(), lhs_tmp);
        const uint8_t rhs_reg = eval_operand(stmt->kids[1].get(), rhs_tmp);

        const auto& op_lexeme = source_manager.get(stmt->ref_idx).get_lexeme();
        chunk.byte_code.push_ins(op_to_opcode(op_lexeme), target_reg, lhs_reg,
                                 rhs_reg);

        if (rhs_tmp) release_reg(rhs_reg);
        if (lhs_tmp) release_reg(lhs_reg);
    } else {
        throw vm::codegen_error("unsupported expression node");
    }
}

void CodeGen::emit_int_const(int64_t val, uint8_t target_reg) {
    if (val >= 0 && val <= 255) {
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, target_reg,
                                 static_cast<uint8_t>(val));
        return;
    }

    if (val < 0) {
        const uint8_t zero_reg = claim_reg();
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, zero_reg, 0);
        emit_int_const(-val, target_reg);
        chunk.byte_code.push_ins(Opcode::SUB, target_reg, zero_reg, target_reg);
        release_reg(zero_reg);
        return;
    }

    const uint8_t base_reg = claim_reg();
    emit_int_const(val / 255, target_reg);
    chunk.byte_code.push_ins(Opcode::LOAD_CONST, base_reg, 255);
    chunk.byte_code.push_ins(Opcode::MUL, target_reg, target_reg, base_reg);
    release_reg(base_reg);

    const uint8_t rem = static_cast<uint8_t>(val % 255);
    if (rem != 0) {
        const uint8_t rem_reg = claim_reg();
        chunk.byte_code.push_ins(Opcode::LOAD_CONST, rem_reg, rem);
        chunk.byte_code.push_ins(Opcode::ADD, target_reg, target_reg, rem_reg);
        release_reg(rem_reg);
    }
}

uint8_t CodeGen::eval_operand(AST::Node* node, bool& is_temp) {
    if (node->type == AST::REF_VAR_DECL) {
        const auto& name = source_manager.get(node->ref_idx).get_lexeme();
        VarMeta     meta = find_var_meta(name);
        if (meta.get_loc() == VarMeta::LOCAL) {
            consume_var(name);
            is_temp = false;
            return meta.get_idx();
        }
    }
    is_temp = true;
    const uint8_t tmp_reg = claim_reg();
    gen_expr_to_reg(node, tmp_reg);
    return tmp_reg;
}

Opcode CodeGen::op_to_opcode(std::string_view op) {
    static const std::unordered_map<std::string_view, Opcode> map = {
        {"+", Opcode::ADD},     {"-", Opcode::SUB},     {"*", Opcode::MUL},
        {"/", Opcode::DIV},     {"==", Opcode::EQ},     {"!=", Opcode::NEQ},
        {"<", Opcode::LT},      {">", Opcode::GT},      {"<=", Opcode::LE},
        {">=", Opcode::GE},     {"&&", Opcode::AND},    {"||", Opcode::OR},
        {"&", Opcode::BIT_AND}, {"|", Opcode::BIT_OR},  {"^", Opcode::BIT_XOR},
    };
    auto it = map.find(op);
    if (it == map.end()) {
        throw vm::codegen_error("unsupported binary operator");
    }
    return it->second;
}

uint8_t CodeGen::claim_reg() {
    for (uint8_t r = 0; r < 32; ++r) {
        if (!cur_meta.used_regs[r]) {
            cur_meta.used_regs[r] = true;
            return r;
        }
    }
    throw vm::codegen_error("too much registers");
}

void CodeGen::release_reg(uint8_t reg) {
    if (reg < 32) {
        cur_meta.used_regs[reg] = false;
    }
}

void CodeGen::consume_var(const std::string& name) {
    if (!var_usage) return;
    auto it = cur_meta.remaining_uses.find(name);
    if (it == cur_meta.remaining_uses.end()) return;
    if (it->second > 0) {
        it->second--;
    }
    if (it->second == 0) {
        cur_meta.dead_vars.push_back(name);
    }
}

void CodeGen::flush_dead_vars() {
    if (!var_usage) {
        cur_meta.dead_vars.clear();
        return;
    }
    for (const auto& name : cur_meta.dead_vars) {
        auto use_it = cur_meta.remaining_uses.find(name);
        if (use_it != cur_meta.remaining_uses.end() && use_it->second != 0) {
            continue;
        }
        auto reg_it = cur_meta.src.find(name);
        if (reg_it != cur_meta.src.end()) {
            release_reg(reg_it->second);
            cur_meta.types.erase(reg_it->second);
            cur_meta.src.erase(reg_it);
        }
        cur_meta.remaining_uses.erase(name);
    }
    cur_meta.dead_vars.clear();
}

void CodeGen::push_scope_meta(const std::string& name,
                              const std::string& type) {
    const uint8_t reg = claim_reg();
    cur_meta.src.emplace(name, reg);
    cur_meta.types.emplace(reg, VarMeta::what_type(type));

    if (var_usage) {
        auto it = cur_meta.remaining_uses.find(name);
        if (it == cur_meta.remaining_uses.end() || it->second == 0) {
            cur_meta.dead_vars.push_back(name);
        }
    }
}

VarMeta CodeGen::find_var_meta(const std::string& name) {
    auto it = cur_meta.src.find(name);
    if (it == cur_meta.src.end()) {
        auto gl = chunk.find_gl_idx(name);
        auto any = chunk.get_gl(gl);
        return {VarMeta::GLOBAL, VarMeta::what_type(any.type()),
                static_cast<uint8_t>(gl)};
    }

    auto type = cur_meta.types.find(it->second);
    return VarMeta(VarMeta::LOCAL, type->second, it->second);
}

void CodeGen::gen_msl_func(const std::string& name) {
    auto opcode = msl::get_opcode(name);
    switch (opcode) {
        case Opcode::PRINT:
            chunk.byte_code.push_ins(opcode);
            break;
        default:
            throw vm::codegen_error("unknown msl func");
    }
}

std::any CodeGen::convert_lexeme(const Token& type, Token* value) {
    const auto& t = type.get_lexeme();
    if (t == "int") {
        return value ? std::stoi(value->get_lexeme()) : 0;
    } else if (t == "char") {
        return static_cast<char>(value ? value->get_lexeme()[1] : 0);
    } else {
        throw vm::codegen_error("failed to converty lexeme to type");
    }
}