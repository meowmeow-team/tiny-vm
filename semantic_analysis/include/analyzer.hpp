#pragma once

#include <stack>

#include "../../core/source_manager.hpp"
#include "../../parser/include/ast.hpp"
#include "sym_handler.hpp"

class Analyzer {
   public:
    Analyzer(SourceManager& source_manager);
    using VarUsageMap =
        std::unordered_map<std::string,
                           std::unordered_map<std::string, size_t>>;

    void               process_unit(AST::UnitDecl* unit);
    const VarUsageMap& get_var_usage() const noexcept;

   private:
    SourceManager& source_manager;
    SymHandler     gl_sym;

    bool        is_murrspace;
    std::string cur_ms_name;

    VarUsageMap var_usage;
    std::string cur_var_name;
    bool        is_var_decl;

    std::string cur_func_name;

   private:
    void process_murrspace(AST::MurrspaceDecl* decl);
    void process_func(AST::FunctionDecl* func);
    void process_param(AST::ParamDecl* param, SymHandler& lc_sym);
    void process_body(AST::CompoundStmt* stmt, SymHandler& lc_sym);

    void process_var_decl(AST::VariableDecl* decl, SymHandler& lc_sym);
    void process_ref_var_decl(AST::RefVarDecl* decl, SymHandler& lc_sym);
    void process_assign_decl(AST::AssignStmt* stmt, SymHandler& lc_sym);
    void process_expression(AST::Node* node, SymHandler& lc_sym,
                            semantic::Type type);

    semantic::Type process_func_call(AST::FuncCallDecl* decl,
                                     SymHandler&        lc_sym);
    void           process_ret_stmt(AST::RetStmt* stmt, SymHandler& table);
    void           process_if(AST::IfStmt* stmt, SymHandler& lc_sym);
    void           process_while(AST::WhileStmt* stmt, SymHandler& lc_sym);
    void           process_for(AST::ForStmt* stmt, SymHandler& lc_sym);

    void                 remb_funcs(AST::UnitDecl* unit);
    void                 save_func(AST::FunctionDecl* func);
    void                 save_murrspace_funcs(AST::MurrspaceDecl* decl);
    const semantic::Type find_ref_meta(const Token& name,
                                       SymHandler&  sym) const;
    semantic::Func       find_func_meta(const std::string& name) const;
    semantic::Func       find_func_meta(const std::string& ms,
                                        const std::string& name) const;
    std::string          qualified_func_name() const;
    bool                 is_ref_const(const Token&      name,
                                      const SymHandler& sym) const;
};
