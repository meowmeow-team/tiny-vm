#include "../include/analyzer.hpp"

#include <iostream>

#include "../../core/exception.hpp"
#include "../../core/msl.hpp"

Analyzer::Analyzer(SourceManager& source_manager)
    : source_manager(source_manager),
      gl_sym(),
      is_murrspace(false),
      cur_var_name(),
      is_var_decl(false),
      cur_func_name() {
    gl_sym.is_global = true;
}

/*
 * example:
 * int lol = 67;
 *
 * int main(int a){
 *      int b = a + 10;
 * }
 * "
 */

void Analyzer::process_unit(AST::UnitDecl* unit) {
    if (!unit) throw vm::semantic_error("ast unit is nullptr");

    remb_funcs(unit);  // remembering function names for
                       // future possible calling, etc

    for (const auto& kid : unit->kids) {
        if (!kid) throw vm::semantic_error("processing unit: kid is nullptr");

        if (kid->type == AST::NodeType::MURRSPACE_DECL) {
            process_murrspace(static_cast<AST::MurrspaceDecl*>(kid.get()));
            continue;
        }

        if (kid->type == AST::NodeType::FUNC_DECL) {
            process_func(static_cast<AST::FunctionDecl*>(kid.get()));
            continue;
        }

        if (kid->type == AST::NodeType::VARIABLE_DECL) {
            process_var_decl(static_cast<AST::VariableDecl*>(kid.get()),
                             gl_sym);
            continue;
        }

        if (kid->type == AST::NodeType::ASSIGN_STMT) {
            process_assign_decl(static_cast<AST::AssignStmt*>(kid.get()),
                                gl_sym);
            continue;
        }

        if (kid->type == AST::NodeType::FUNC_CALL_DECL) {
            continue;
        }

        if (kid->type == AST::NodeType::RET_STMT) {
            throw vm::semantic_error("return operation outside the function");
        }
    }
}

void Analyzer::process_murrspace(AST::MurrspaceDecl* decl) {
    if (decl->kids[0]->type != AST::COMPOUND_STMT)
        throw vm::semantic_error(
            "failed to process murrspace: no compound stmt");

    is_murrspace = true;
    cur_ms_name = source_manager.get(decl->ref_idx).get_lexeme();

    for (const auto& kid : decl->kids[0]->kids) {
        if (!kid) continue;
        if (kid->type != AST::NodeType::FUNC_DECL)
            throw vm::semantic_error(
                "failed to process murrspace: not a func decl");

        process_func(static_cast<AST::FunctionDecl*>(kid.get()));
    }

    is_murrspace = false;
    cur_ms_name.clear();
}

void Analyzer::process_func(AST::FunctionDecl* func) {
    SymHandler lc_sym{};  // local sym handler for only that func

    cur_func_name = source_manager.get(func->ref_idx).get_lexeme();

    for (const auto& kid : func->kids) {
        if (!kid)
            throw vm::semantic_error("failed to process func: kid is nullptr");
        if (kid->type == AST::NodeType::PARAM_DECL) {
            process_param(static_cast<AST::ParamDecl*>(kid.get()), lc_sym);
            continue;
        }

        if (kid->type == AST::NodeType::COMPOUND_STMT) {
            process_body(static_cast<AST::CompoundStmt*>(kid.get()), lc_sym);
            break;
        }

        throw vm::semantic_error("failed to process func: unknown kid");
    }
}

// adding only to local sym table
void Analyzer::process_param(AST::ParamDecl* param, SymHandler& lc_sym) {
    const auto& name = source_manager.get(param->ref_idx);
    const auto& type = source_manager.get(param->ref_type);

    lc_sym.push_vr(name.get_lexeme(), type.get_lexeme());
    gl_sym.push_par(std::string(cur_func_name), type.get_lexeme());
}

void Analyzer::process_body(AST::CompoundStmt* stmt, SymHandler& lc_sym) {
    for (const auto& kid : stmt->kids) {
        switch (kid->type) {
            case AST::VARIABLE_DECL:
                process_var_decl(static_cast<AST::VariableDecl*>(kid.get()),
                                 lc_sym);
                break;
            case AST::ASSIGN_STMT:
                process_assign_decl(static_cast<AST::AssignStmt*>(kid.get()),
                                    lc_sym);
                break;
            case AST::FUNC_CALL_DECL:
                process_func_call(static_cast<AST::FuncCallDecl*>(kid.get()),
                                  lc_sym);
                break;
            case AST::RET_STMT:
                process_ret_stmt(static_cast<AST::RetStmt*>(kid.get()), lc_sym);
                break;
            default:
                throw vm::semantic_error(
                    "failed to process body: unknown type");
        }
    }
}

void Analyzer::process_var_decl(AST::VariableDecl* decl, SymHandler& sym) {
    const auto& name = source_manager.get(decl->ref_idx);
    const auto& type = source_manager.get(decl->ref_type);

    sym.push_vr(name.get_lexeme(), type.get_lexeme());

    cur_var_name = name.get_lexeme();
    is_var_decl = true;
}

void Analyzer::process_ref_var_decl(AST::RefVarDecl* decl, SymHandler& sym) {
    const auto& name = source_manager.get(decl->ref_idx);

    if (sym.vrs.contains(name.get_lexeme())) {
        cur_var_name = name.get_lexeme();
        return;
    }

    if (!sym.is_global) {
        if (gl_sym.vrs.contains(name.get_lexeme())) {
            cur_var_name = name.get_lexeme();
            return;
        }
    }

    throw vm::semantic_error(
        "failed to process ref var decl: unknown reference");
}

void Analyzer::process_assign_decl(AST::AssignStmt* stmt, SymHandler& sym) {
    if (stmt->kids.size() != 2)
        throw vm::semantic_error(
            "failed to process assign: invalid size of kids");

    const auto&    lhs = stmt->kids[0];
    semantic::Type lhs_type;

    if (lhs->type == AST::VARIABLE_DECL) {
        AST::VariableDecl* decl = static_cast<AST::VariableDecl*>(lhs.get());
        process_var_decl(decl, sym);

        const auto& type = source_manager.get(decl->ref_type);
        lhs_type = SymHandler::convert_type(type.get_lexeme());
    } else if (lhs->type == AST::REF_VAR_DECL) {
        AST::RefVarDecl* decl = static_cast<AST::RefVarDecl*>(lhs.get());
        process_ref_var_decl(decl, sym);

        const auto& name = source_manager.get(decl->ref_idx);

        lhs_type = find_ref_meta(name, sym);
    } else
        throw vm::semantic_error("failed to process assign: invalid lhs");

    const auto& rhs = stmt->kids[1];
    process_expression(rhs.get(), sym, lhs_type);

    is_var_decl = false;
}

void Analyzer::process_expression(AST::Node* node, SymHandler& table,
                                  semantic::Type type) {
    switch (node->type) {
        case AST::INT_LITERAL_DECL:
            if (type != semantic::Type::INT)
                throw vm::semantic_error(
                    "failed to process expression: wrong type of expression");
            break;
        case AST::REF_VAR_DECL: {
            AST::RefVarDecl* ref = static_cast<AST::RefVarDecl*>(node);

            const auto& name = source_manager.get(ref->ref_idx);

            if (is_var_decl && name.get_lexeme() == cur_var_name)
                throw vm::semantic_error(
                    "failed to process expression: wrong type of expression");

            auto vt = find_ref_meta(name, table);
            if (vt == type) break;

            throw vm::semantic_error("failed to process expression: wrong ref");
            break;
        }
        case AST::BINARY_OPERATION:
            if (node->kids.size() != 2)
                throw vm::semantic_error(
                    "failed to process expression: invalid binary op");

            process_expression(node->kids[0].get(), table, type);  // lhs
            process_expression(node->kids[1].get(), table, type);  // rhs
            break;
        default:
            throw vm::semantic_error(
                "failed to process expression: unknown node type");
    }
}

void Analyzer::process_func_call(AST::FuncCallDecl* decl, SymHandler& lc_sym) {
    const auto& name = source_manager.get(decl->ref_idx);

    semantic::Func func;
    if (decl->has_namespace) {
        const auto& ms = source_manager.get(decl->ref_ns);
        if (ms.get_lexeme() == msl::msl_name) {
            if (!msl::contains(name.get_lexeme()))
                throw vm::semantic_error("failed to find func in the msl");
            func = msl::get(name.get_lexeme());
        } else {
            func = find_func_meta(ms.get_lexeme(), name.get_lexeme());
        }
    } else {
        func = find_func_meta(name.get_lexeme());
    }

    if (func.pars.size() != decl->kids.size())
        throw vm::semantic_error(
            "failed to process func call: wrong amount of args");

    for (size_t i = 0; i < func.pars.size(); i++) {
        const auto& var_name = source_manager.get(decl->kids[i]->ref_idx);
        auto        type = find_ref_meta(var_name, lc_sym);
        if (type != func.pars[i])
            throw vm::semantic_error(
                "failed to process func call: arg doesnt suit with func decl");
    }
}

void Analyzer::process_ret_stmt(AST::RetStmt* stmt, SymHandler& table) {
    if (stmt->kids.size() != 1)
        throw vm::semantic_error(
            "failed to process return stmt: invalid size of kids");

    const auto& kid = stmt->kids[0];
    const auto& name = source_manager.get(kid->ref_idx);

    const auto& func = find_func_meta(std::string(cur_func_name));

    if (kid->type == AST::INT_LITERAL_DECL) {
        if (func.type != semantic::Type::INT)
            throw vm::semantic_error(
                "failed to process return stmt: invalid return value type");
    } else if (kid->type == AST::REF_VAR_DECL) {
        const auto& type =
            find_ref_meta(source_manager.get(kid->ref_idx), table);
        if (type != func.type)
            throw vm::semantic_error(
                "failed to proccess return stmt: invalid return value type");
    } else {
        throw vm::semantic_error(
            "failed to process return stmt: unknown type of return value");
    }
}

void Analyzer::remb_funcs(AST::UnitDecl* unit) {
    for (const auto& kid : unit->kids) {
        if (!kid) throw vm::semantic_error("register funcs: kid is nullptr");

        if (kid->type == AST::NodeType::FUNC_DECL) {
            save_func(static_cast<AST::FunctionDecl*>(kid.get()));
        } else if (kid->type == AST::NodeType::MURRSPACE_DECL) {
            save_murrspace_funcs(static_cast<AST::MurrspaceDecl*>(kid.get()));
        }
    }
}

void Analyzer::save_func(AST::FunctionDecl* func) {
    const auto& name = source_manager.get(func->ref_idx);
    const auto& type = source_manager.get(func->ref_type);

    if (gl_sym.fncs.contains(name.get_lexeme()))
        throw vm::semantic_error("that name of func already exists");

    gl_sym.push_fn(name.get_lexeme(), type.get_lexeme());
}

void Analyzer::save_murrspace_funcs(AST::MurrspaceDecl* decl) {
    const auto& ms = source_manager.get(decl->ref_idx);

    if (decl->kids.size() != 1 || decl->kids[0]->type != AST::COMPOUND_STMT)
        throw vm::semantic_error("expected the compount for murrspace");

    gl_sym.push_ms(ms.get_lexeme());

    for (const auto& kid : decl->kids[0]->kids) {
        if (!kid) continue;
        if (kid->type != AST::FUNC_DECL)
            throw vm::semantic_error("murrspace can contains only funcs");

        auto func = static_cast<AST::FunctionDecl*>(kid.get());

        const auto& name = source_manager.get(func->ref_idx);
        const auto& type = source_manager.get(func->ref_type);

        gl_sym.push_fn_ms(ms.get_lexeme(), name.get_lexeme(),
                          type.get_lexeme());
    }
}

const semantic::Type Analyzer::find_ref_meta(const Token& name,
                                             SymHandler&  sym) const {
    if (sym.vrs.contains(name.get_lexeme()))
        return sym.vrs.get(name.get_lexeme()).type;

    if (sym.is_global)
        throw vm::semantic_error(
            "failed to find ref var meta: there is no such var");

    return gl_sym.vrs.get(name.get_lexeme()).type;
}

const semantic::Func& Analyzer::find_func_meta(const std::string& name) const {
    if (is_murrspace) return find_func_meta(cur_ms_name, name);
    return gl_sym.fncs.get(name);
}

const semantic::Func& Analyzer::find_func_meta(const std::string& ms,
                                               const std::string& name) const {
    const auto& murr = gl_sym.mss.get(ms);
    return murr.src.get(name);
}
