#include "../include/codegen.hpp"

#include "../../core/exception.hpp"
#include "../../core/msl.hpp"

CodeGen::CodeGen(SourceManager& source_manager)
    : source_manager(source_manager),
      cur_is_func(false),
      cur_meta{},
      next_arg(0),
      is_murrspace(false),
      cur_ms("") {}

Chunk CodeGen::gen(AST::Node* node) {
    if (!node) throw vm::codegen_error("failed to gen: node is nullptr");

    cur_is_func = false;
    cur_meta = {};
    chunk = {};

    gen_generic(node);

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
            std::cout << "LOOOL: " << node->type << std::endl;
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

    for (const auto& kiddo : func->kids) {
        if (!kiddo) continue;

        gen_generic(kiddo.get());
    }

    auto opt = chunk.byte_code.get_last_ins();
    if (opt && opt->opcode != Opcode::RET) {
        chunk.byte_code.push_ins(Opcode::RET);
    }

    cur_is_func = false;
}

void CodeGen::gen_func_call(AST::FuncCallDecl* decl, uint8_t* dest_reg) {
    for (const auto& kid : decl->kids) {
        if (!kid) continue;

        if (kid->type == AST::ARG_DECL) {
            AST::ArgDecl* arg = static_cast<AST::ArgDecl*>(kid.get());

            const auto& name = source_manager.get(arg->ref_idx);
            auto        meta = find_var_meta(name.get_lexeme());

            Opcode opcode = meta.get_loc() == VarMeta::GLOBAL ? Opcode::ARG_GL
                                                              : Opcode::ARG;
            chunk.byte_code.push_ins(opcode, meta.get_idx());
        } else if (kid->type == AST::INT_LITERAL_DECL) {
            AST::IntLiteralDecl* decl =
                static_cast<AST::IntLiteralDecl*>(kid.get());

            const auto& val = source_manager.get(decl->ref_idx);
            chunk.byte_code.push_ins(
                Opcode::ARG_CONST,
                static_cast<uint8_t>(std::stoi(val.get_lexeme())));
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

    Opcode opcode = dest_reg ? Opcode::CALL : Opcode::CALL_DISCARD;
    chunk.byte_code.push_ins(opcode, reg, *opt);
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
        auto decl = static_cast<AST::RefVarDecl*>(lhs.get());

        const auto& name = source_manager.get(decl->ref_idx);
        meta = find_var_meta(name.get_lexeme());
    }

    gen_expression(rhs.get(), meta);
}

void CodeGen::gen_ret_stmt(AST::RetStmt* stmt) {
    const auto& kid = stmt->kids[0];

    const uint8_t reg = 0;
    if (kid->type == AST::INT_LITERAL_DECL) {
        const auto& val = source_manager.get(kid->ref_idx);

        chunk.byte_code.push_ins(
            Opcode::LOAD_CONST, reg,
            static_cast<uint8_t>(std::stoi(val.get_lexeme())));
        chunk.byte_code.push_ins(Opcode::RET, reg);
    } else if (kid->type == AST::REF_VAR_DECL) {
        const auto& name = source_manager.get(kid->ref_idx);
        VarMeta     meta = find_var_meta(name.get_lexeme());
        if (meta.get_loc() == VarMeta::GLOBAL) {
            chunk.byte_code.push_ins(Opcode::MOV, reg, meta.get_idx());
        } else {
            // local
            if (meta.get_idx() != reg)
                chunk.byte_code.push_ins(Opcode::MOV, reg, meta.get_idx());
        }

        chunk.byte_code.push_ins(Opcode::RET, reg);
    }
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
        chunk.byte_code.push_ins(
            Opcode::LOAD_CONST, target_reg,
            static_cast<uint8_t>(std::stoi(val.get_lexeme())));
    } else if (stmt->type == AST::REF_VAR_DECL) {
        const auto& name = source_manager.get(stmt->ref_idx);
        VarMeta     meta = find_var_meta(name.get_lexeme());
        if (meta.get_loc() == VarMeta::GLOBAL) {
            throw vm::codegen_error("global var load is not supported yet");
        }
        if (meta.get_idx() != target_reg) {
            chunk.byte_code.push_ins(Opcode::MOV, target_reg, meta.get_idx());
        }
    } else if (stmt->type == AST::BINARY_OPERATION) {
        if (stmt->kids.size() != 2) {
            throw vm::codegen_error("binary operation must have 2 operands");
        }
        const uint8_t saved_next = cur_meta.next_reg;

        const uint8_t lhs_reg = eval_operand(stmt->kids[0].get());
        const uint8_t rhs_reg = eval_operand(stmt->kids[1].get());

        const auto& op_lexeme = source_manager.get(stmt->ref_idx).get_lexeme();
        chunk.byte_code.push_ins(op_to_opcode(op_lexeme), target_reg, lhs_reg,
                                 rhs_reg);

        cur_meta.next_reg = saved_next;
    } else {
        throw vm::codegen_error("unsupported expression node");
    }
}

uint8_t CodeGen::eval_operand(AST::Node* node) {
    if (node->type == AST::REF_VAR_DECL) {
        const auto& name = source_manager.get(node->ref_idx);
        VarMeta     meta = find_var_meta(name.get_lexeme());
        if (meta.get_loc() == VarMeta::LOCAL) {
            return meta.get_idx();
        }
    }
    const uint8_t tmp_reg = claim_reg();
    gen_expr_to_reg(node, tmp_reg);
    return tmp_reg;
}

Opcode CodeGen::op_to_opcode(std::string_view op) {
    static const std::unordered_map<std::string_view, Opcode> map = {
        {"+", Opcode::ADD}, {"-", Opcode::SUB},  {"*", Opcode::MUL},
        {"/", Opcode::DIV}, {"==", Opcode::EQ},  {"!=", Opcode::NEQ},
        {"<", Opcode::LT},  {">", Opcode::GT},   {"<=", Opcode::LE},
        {">=", Opcode::GE}, {"&&", Opcode::AND}, {"||", Opcode::OR},
    };
    auto it = map.find(op);
    if (it == map.end()) {
        throw vm::codegen_error("unsupported binary operator");
    }
    return it->second;
}

uint8_t CodeGen::claim_reg() {
    if (cur_meta.next_reg >= 32) throw vm::codegen_error("too much registers");
    return cur_meta.next_reg++;
}

void CodeGen::push_scope_meta(const std::string& name,
                              const std::string& type) {
    uint8_t reg = claim_reg();

    // std::cout << "fuck: " << name << std::endl;
    cur_meta.src.emplace(name, reg);
    cur_meta.types.emplace(reg, VarMeta::what_type(type));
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
        return static_cast<char>(value ? std::stoi(value->get_lexeme()) : 0);
    } else
        throw vm::codegen_error("failed to converty lexeme to type");
}
