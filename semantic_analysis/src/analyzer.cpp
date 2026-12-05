#include "../include/analyzer.hpp"

#include <istream>

#include "../../core/exception.hpp"

Analyzer::Analyzer(SourceManager& source_manager)
    : source_manager(source_manager), global_st(true) {}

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

        if (kid->type == AST::NodeType::FUNC_DECL) {
            process_func(static_cast<AST::FunctionDecl*>(kid.get()));
            continue;
        }

        if (kid->type == AST::NodeType::VARIABLE_DECL) {
            process_var_decl(static_cast<AST::VariableDecl*>(kid.get()),
                             global_st);
            continue;
        }

        if (kid->type == AST::NodeType::ASSIGN_STMT) {
            process_assign_decl(static_cast<AST::AssignStmt*>(kid.get()),
                                global_st);
            continue;
        }
    }
}

void Analyzer::process_func(AST::FunctionDecl* func) {
    SymbolTable local(false);  // local symbol table for only that func

    for (const auto& kid : func->kids) {
        if (!kid)
            throw vm::semantic_error("failed to process func: kid is nullptr");
        if (kid->type == AST::NodeType::PARAM_DECL) {
            process_param(static_cast<AST::ParamDecl*>(kid.get()), local);
            continue;
        }

        if (kid->type == AST::NodeType::COMPOUND_STMT) {
            process_body(static_cast<AST::CompoundStmt*>(kid.get()), local);
            break;
        }

        throw vm::semantic_error("failed to process func: unknown kid");
    }
}

void Analyzer::process_param(AST::ParamDecl* param, SymbolTable& table) {
    const auto& name = source_manager.get(param->ref_idx);
    const auto& type = source_manager.get(param->ref_type);

    auto meta = SymbolTable::make_meta(type, SymbolTable::Group::VARIABLE);

    if (table.contains(name.get_lexeme()))
        throw vm::semantic_error("local table already contains that name");

    table.push(name.get_lexeme(), meta);
}

void Analyzer::process_body(AST::CompoundStmt* stmt, SymbolTable& table) {
    for (const auto& kid : stmt->kids) {
        switch (kid->type) {
            case AST::VARIABLE_DECL:
                process_var_decl(static_cast<AST::VariableDecl*>(kid.get()),
                                 table);
                break;
            case AST::ASSIGN_STMT:
                process_assign_decl(static_cast<AST::AssignStmt*>(kid.get()),
                                    table);
                break;
            case AST::IF_STMT:
                process_if(static_cast<AST::IfStmt*>(kid.get()), table);
                break;
            case AST::WHILE_STMT:
                process_while(static_cast<AST::WhileStmt*>(kid.get()), table);
                break;
            case AST::FOR_STMT:
                process_for(static_cast<AST::ForStmt*>(kid.get()), table);
                break;
            case AST::RET_STMT:
                process_ret_stmt(static_cast<AST::RetStmt*>(kid.get()), table);
                break;
            default:
                throw vm::semantic_error(
                    "failed to process body: unknown type");
        }
    }
}

void Analyzer::process_var_decl(AST::VariableDecl* decl, SymbolTable& table) {
    const auto& name = source_manager.get(decl->ref_idx);
    const auto& type = source_manager.get(decl->ref_type);

    if (table.contains(name.get_lexeme()))
        throw vm::semantic_error(
            "failed to process var decl: name already exists");

    if (!table.is_global()) {
        if (global_st.contains(name.get_lexeme(), SymbolTable::Group::VARIABLE))
            throw vm::semantic_error(
                "failed to process var decl: global var with that name already "
                "exists");
    }

    auto meta = SymbolTable::make_meta(type, SymbolTable::Group::VARIABLE);

    table.push(name.get_lexeme(), meta);
}

void Analyzer::process_ref_var_decl(AST::RefVarDecl* decl, SymbolTable& table) {
    const auto& name = source_manager.get(decl->ref_idx);

    if (table.contains(name.get_lexeme(), SymbolTable::Group::VARIABLE)) return;

    if (!table.is_global()) {
        if (global_st.contains(name.get_lexeme(), SymbolTable::Group::VARIABLE))
            return;
    }

    throw vm::semantic_error(
        "failed to process ref var decl: unknown reference");
}

void Analyzer::process_assign_decl(AST::AssignStmt* stmt, SymbolTable& table) {
    if (stmt->kids.size() != 2)
        throw vm::semantic_error(
            "failed to process assign: invalid size of kids");

    const auto&       lhs = stmt->kids[0];
    SymbolTable::Type lhs_type{};

    if (lhs->type == AST::VARIABLE_DECL) {
        AST::VariableDecl* decl = static_cast<AST::VariableDecl*>(lhs.get());
        process_var_decl(decl, table);

        const auto& type = source_manager.get(decl->ref_type);
        lhs_type = SymbolTable::make_type(type);
    } else if (lhs->type == AST::REF_VAR_DECL) {
        AST::RefVarDecl* decl = static_cast<AST::RefVarDecl*>(lhs.get());
        process_ref_var_decl(decl, table);

        const auto& name = source_manager.get(decl->ref_idx);

        auto meta = find_ref_meta(name, table);
        lhs_type = meta.type;

    } else
        throw vm::semantic_error("failed to process assign: invalid lhs");

    const auto& rhs = stmt->kids[1];
    process_expression(rhs.get(), table, lhs_type);
}

void Analyzer::process_expression(AST::Node* node, SymbolTable& table,
                                  SymbolTable::Type type) {
    switch (node->type) {
        case AST::INT_LITERAL_DECL:
            if (type != SymbolTable::Type::INT)
                throw vm::semantic_error(
                    "failed to process expression: wrong type of expression");
            break;
        case AST::REF_VAR_DECL: {
            AST::RefVarDecl* ref = static_cast<AST::RefVarDecl*>(node);

            const auto& name = source_manager.get(ref->ref_idx);

            SymbolTable::Meta meta = find_ref_meta(name, table);
            if (meta.type == type && meta.group == SymbolTable::Group::VARIABLE)
                break;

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

void Analyzer::remb_funcs(AST::UnitDecl* unit) {
    for (const auto& kid : unit->kids) {
        if (!kid) throw vm::semantic_error("register funcs: kid is nullptr");
        if (kid->type != AST::NodeType::FUNC_DECL) continue;

        AST::FunctionDecl* func = static_cast<AST::FunctionDecl*>(kid.get());

        const auto& name = source_manager.get(func->ref_idx);
        const auto& type = source_manager.get(func->ref_type);

        auto meta = SymbolTable::make_meta(type, SymbolTable::Group::FUNCTION);

        if (global_st.contains(name.get_lexeme()))
            throw vm::semantic_error("register funcs: name already exists");

        global_st.push(name.get_lexeme(), meta);
    }
}

const SymbolTable::Meta& Analyzer::find_ref_meta(const Token& name,
                                                 SymbolTable& table) const {
    if (!table.contains(name.get_lexeme(), SymbolTable::Group::VARIABLE)) {
        if (!global_st.contains(name.get_lexeme(),
                                SymbolTable::Group::VARIABLE))
            throw vm::semantic_error(
                "failed to find ref var meta: there is no such var");

        return global_st.get(name.get_lexeme());
    }

    return table.get(name.get_lexeme());
}

void Analyzer::process_if(AST::IfStmt* stmt, SymbolTable& table) {

    process_expression(stmt->kids[0].get(), table, SymbolTable::Type::INT);

    if (stmt->kids[1]) {
        process_body(static_cast<AST::CompoundStmt*>(stmt->kids[1].get()), table);
    }
}

void Analyzer::process_while(AST::WhileStmt* stmt, SymbolTable& table) {
    process_expression(stmt->kids[0].get(), table, SymbolTable::Type::INT);
    if (stmt->kids[1]) {
        process_body(static_cast<AST::CompoundStmt*>(stmt->kids[1].get()), table);
    }
}

void Analyzer::process_for(AST::ForStmt* stmt, SymbolTable& table) {
    if (stmt->kids[0]) {
        process_assign_decl(static_cast<AST::AssignStmt*>(stmt->kids[0].get()), table);
    }

    if (stmt->kids[1]) {
        process_expression(stmt->kids[1].get(), table, SymbolTable::Type::INT);
    }

    if (stmt->kids[2]) {
        process_assign_decl(static_cast<AST::AssignStmt*>(stmt->kids[2].get()), table);
    }

    if (stmt->kids[3]) {
        process_body(static_cast<AST::CompoundStmt*>(stmt->kids[3].get()), table);
    }
}

void Analyzer::process_ret_stmt(AST::RetStmt* stmt, SymbolTable& table) {
    if (stmt->kids.empty()) return;
    const auto& kid = stmt->kids[0];
    if (kid->type == AST::REF_VAR_DECL) {
        const auto& name = source_manager.get(kid->ref_idx);
        find_ref_meta(name, table); 
    } else if (kid->type == AST::INT_LITERAL_DECL) {
        // Литерал всегда будет нормик
    }
}