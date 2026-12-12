#include "../include/analyzer.hpp"

#include <iostream>

#include "../../core/exception.hpp"
#include "../../core/msl.hpp"

Analyzer::Analyzer(SourceManager& source_manager)
    : source_manager(source_manager),
      gl_sym(),
      is_murrspace(false),
      cur_ms_name(),
      var_usage(),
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
std::string Analyzer::qualified_func_name() const {
    return is_murrspace ? (cur_func_name + "$" + cur_ms_name) : cur_func_name;
}

bool Analyzer::is_ref_const(const Token& name, const SymHandler& sym) const {
    if (sym.vrs.contains(name.get_lexeme())) {
        return sym.vrs.get(name.get_lexeme()).is_const;
    }
    if (!sym.is_global && gl_sym.vrs.contains(name.get_lexeme())) {
        return gl_sym.vrs.get(name.get_lexeme()).is_const;
    }
    return false;
}

void Analyzer::process_unit(AST::UnitDecl* unit) {
    var_usage.clear();
    if (!unit) throw vm::semantic_error("ast unit is nullptr");

    remb_funcs(unit); // remembering function names for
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
            auto* vdecl = static_cast<AST::VariableDecl*>(kid.get());
            if (vdecl->is_const) {
                throw vm::semantic_error("const variable must be initialized");
            }
            process_var_decl(vdecl, gl_sym);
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
    SymHandler lc_sym{}; // local sym handler for only that func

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

    cur_func_name.clear();
}

// adding only to local sym table
void Analyzer::process_param(AST::ParamDecl* param, SymHandler& lc_sym) {
    const auto& name = source_manager.get(param->ref_idx);
    const auto& type = source_manager.get(param->ref_type);

    lc_sym.push_vr(name.get_lexeme(), type.get_lexeme());
    var_usage[qualified_func_name()].try_emplace(name.get_lexeme(), 0);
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
            case AST::IF_STMT:
                process_if(static_cast<AST::IfStmt*>(kid.get()), lc_sym);
                break;
            case AST::WHILE_STMT:
                process_while(static_cast<AST::WhileStmt*>(kid.get()), lc_sym);
                break;
            case AST::FOR_STMT:
                process_for(static_cast<AST::ForStmt*>(kid.get()), lc_sym);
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
    if (SymHandler::convert_type(type.get_lexeme()) == semantic::Type::VOID) {
        throw vm::semantic_error("variable cannot have void type");
    }
    sym.push_vr(name.get_lexeme(), type.get_lexeme(), decl->is_const);
    if (!sym.is_global && !cur_func_name.empty()) {
        var_usage[qualified_func_name()].try_emplace(name.get_lexeme(), 0);
    }

    cur_var_name = name.get_lexeme();
    is_var_decl = true;
}

void Analyzer::process_ref_var_decl(AST::RefVarDecl* decl, SymHandler& sym) {
    const auto& name = source_manager.get(decl->ref_idx);

    if (sym.vrs.contains(name.get_lexeme())) {
        if (!sym.is_global && !cur_func_name.empty()) {
            var_usage[qualified_func_name()][name.get_lexeme()]++;
        }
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
        if (is_ref_const(name, sym)) {
            throw vm::semantic_error("cannot reassign const variable");
        }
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
        case AST::CHAR_LITERAL_DECL:
            if (type != semantic::Type::CHAR)
                throw vm::semantic_error("wrong type of expression");
            break;
        case AST::REF_VAR_DECL: {
            AST::RefVarDecl* ref = static_cast<AST::RefVarDecl*>(node);

            const auto& name = source_manager.get(ref->ref_idx);

            if (is_var_decl && name.get_lexeme() == cur_var_name)
                throw vm::semantic_error(
                    "failed to process expression: wrong type of expression");

            auto vt = find_ref_meta(name, table);
            if (vt == type) {
                if (!table.is_global && table.vrs.contains(name.get_lexeme()) &&
                    !cur_func_name.empty()) {
                    var_usage[qualified_func_name()][name.get_lexeme()]++;
                }
                break;
            }

            throw vm::semantic_error("failed to process expression: wrong ref");
        }
        case AST::BINARY_OPERATION:
            if (node->kids.size() != 2)
                throw vm::semantic_error(
                    "failed to process expression: invalid binary op");

            process_expression(node->kids[0].get(), table, type);  // lhs
            process_expression(node->kids[1].get(), table, type);  // rhs
            break;
        case AST::UNARY_OPERATION:
            if (node->kids.size() != 1 || !node->kids[0])
                throw vm::semantic_error(
                    "failed to process expression: invalid unary op");
            if (type != semantic::Type::INT)
                throw vm::semantic_error(
                    "failed to process expression: unary op requires int");

            process_expression(node->kids[0].get(), table, type);
            break;
        case AST::FUNC_CALL_DECL: {
            auto*                call = static_cast<AST::FuncCallDecl*>(node);
            const semantic::Type ret_type = process_func_call(call, table);
            if (ret_type == semantic::Type::VOID || ret_type != type) {
                throw vm::semantic_error(
                    "failed to process expression: function return type "
                    "mismatch");
            }
            break;
        }
        default:
            throw vm::semantic_error(
                "failed to process expression: unknown node type");
    }
}

semantic::Type Analyzer::process_func_call(AST::FuncCallDecl* decl,
                                           SymHandler&        lc_sym) {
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

    if (func.pars.size() != decl->kids.size()) {
        throw vm::semantic_error(
            "failed to process func call: wrong amount of args");
    }

    if (decl->has_namespace &&
        source_manager.get(decl->ref_ns).get_lexeme() == msl::msl_name &&
        name.get_lexeme() == "putc") {
        AST::Node* target = decl->kids[0].get();
        if (!target || (target->type != AST::REF_VAR_DECL &&
                        target->type != AST::ARG_DECL)) {
            throw vm::semantic_error(
                "meow$putc requires a mutable variable as its argument");
        }
        const auto& var_tok = source_manager.get(target->ref_idx);
        if (is_ref_const(var_tok, lc_sym)) {
            throw vm::semantic_error(
                "meow$putc cannot overwrite a const variable");
        }
    }

    for (size_t i = 0; i < func.pars.size(); ++i) {
        AST::Node* arg = decl->kids[i].get();
        if (!arg) {
            throw vm::semantic_error("failed to process func call: null arg");
        }

        if (arg->type == AST::ARG_DECL) {
            const auto& var_name = source_manager.get(arg->ref_idx);
            if (find_ref_meta(var_name, lc_sym) != func.pars[i]) {
                throw vm::semantic_error(
                    "failed to process func call: arg type mismatch");
            }
            if (lc_sym.vrs.contains(var_name.get_lexeme()) &&
                !cur_func_name.empty()) {
                var_usage[qualified_func_name()][var_name.get_lexeme()]++;
            }
        } else {
            process_expression(arg, lc_sym, func.pars[i]);
        }
    }

    return func.type;
}

void Analyzer::process_ret_stmt(AST::RetStmt* stmt, SymHandler& table) {
    if (stmt->kids.size() != 1 || !stmt->kids[0]) {
        throw vm::semantic_error(
            "failed to process return stmt: invalid size of kids");
    }

    const auto func = find_func_meta(cur_func_name);
    if (func.type == semantic::Type::VOID) {
        throw vm::semantic_error(
            "failed to process return stmt: void function cannot return a "
            "value");
    }

    process_expression(stmt->kids[0].get(), table, func.type);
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

    for (const auto& fkid : func->kids) {
        if (!fkid || fkid->type != AST::NodeType::PARAM_DECL) continue;
        auto*       param = static_cast<AST::ParamDecl*>(fkid.get());
        const auto& ptype = source_manager.get(param->ref_type);
        if (SymHandler::convert_type(ptype.get_lexeme()) ==
            semantic::Type::VOID) {
            throw vm::semantic_error("parameter cannot have void type");
        }
        gl_sym.push_par(name.get_lexeme(), ptype.get_lexeme());
    }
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

        auto*       func = static_cast<AST::FunctionDecl*>(kid.get());
        const auto& name = source_manager.get(func->ref_idx);
        const auto& type = source_manager.get(func->ref_type);

        gl_sym.push_fn_ms(ms.get_lexeme(), name.get_lexeme(),
                          type.get_lexeme());

        for (const auto& fkid : func->kids) {
            if (!fkid || fkid->type != AST::NodeType::PARAM_DECL) continue;
            auto*       param = static_cast<AST::ParamDecl*>(fkid.get());
            const auto& ptype = source_manager.get(param->ref_type);
            if (SymHandler::convert_type(ptype.get_lexeme()) ==
                semantic::Type::VOID) {
                throw vm::semantic_error("parameter cannot have void type");
            }
            gl_sym.push_par_ms(ms.get_lexeme(), name.get_lexeme(),
                               ptype.get_lexeme());
        }
    }
}

semantic::Type Analyzer::find_ref_meta(const Token& name,
                                             SymHandler&  sym) const {
    if (sym.vrs.contains(name.get_lexeme()))
        return sym.vrs.get(name.get_lexeme()).type;

    if (sym.is_global)
        throw vm::semantic_error(
            "failed to find ref var meta: there is no such var");

    return gl_sym.vrs.get(name.get_lexeme()).type;
}

semantic::Func Analyzer::find_func_meta(const std::string& name) const {
    if (is_murrspace) {
        const auto& murr = gl_sym.mss.get(cur_ms_name);
        if (murr.src.contains(name)) return murr.src.get(name);
    }
    return gl_sym.fncs.get(name);
}

semantic::Func Analyzer::find_func_meta(const std::string& ms,
                                        const std::string& name) const {
    const auto& murr = gl_sym.mss.get(ms);
    return murr.src.get(name);
}

void Analyzer::process_if(AST::IfStmt* stmt, SymHandler& lc_sym) {
    if (stmt->kids.size() < 2 || !stmt->kids[0] || !stmt->kids[1]) {
        throw vm::semantic_error("failed to process if: invalid kids");
    }

    process_expression(stmt->kids[0].get(), lc_sym, semantic::Type::INT);

    SymHandler block_sym = lc_sym;
    process_body(static_cast<AST::CompoundStmt*>(stmt->kids[1].get()),
                 block_sym);
}

void Analyzer::process_while(AST::WhileStmt* stmt, SymHandler& lc_sym) {
    if (stmt->kids.size() != 2 || !stmt->kids[0] || !stmt->kids[1]) {
        throw vm::semantic_error("failed to process while: invalid kids");
    }

    process_expression(stmt->kids[0].get(), lc_sym, semantic::Type::INT);

    SymHandler block_sym = lc_sym;
    process_body(static_cast<AST::CompoundStmt*>(stmt->kids[1].get()),
                 block_sym);
}

void Analyzer::process_for(AST::ForStmt* stmt, SymHandler& lc_sym) {
    if (stmt->kids.size() != 4) {
        throw vm::semantic_error("failed to process for: invalid kids");
    }

    SymHandler loop_sym = lc_sym;

    if (stmt->kids[0]) {
        process_assign_decl(static_cast<AST::AssignStmt*>(stmt->kids[0].get()),
                            loop_sym);
    }
    if (stmt->kids[1]) {
        process_expression(stmt->kids[1].get(), loop_sym, semantic::Type::INT);
    }
    if (stmt->kids[2]) {
        process_assign_decl(static_cast<AST::AssignStmt*>(stmt->kids[2].get()),
                            loop_sym);
    }
    if (stmt->kids[3]) {
        SymHandler body_sym = loop_sym;
        process_body(static_cast<AST::CompoundStmt*>(stmt->kids[3].get()),
                     body_sym);
    }
}

const Analyzer::VarUsageMap& Analyzer::get_var_usage() const noexcept {
    return var_usage;
}
