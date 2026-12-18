#pragma once

#include <array>

#include "../../core/exception.hpp"
#include "../../core/source_manager.hpp"
#include "../../parser/include/ast.hpp"
#include "chunk.hpp"
#include "var_meta.hpp"

class CodeGen {
   public:
    using VarUsageMap =
        std::unordered_map<std::string,
                           std::unordered_map<std::string, size_t>>;

    struct ScopeMeta {
        std::unordered_map<std::string, uint8_t>   src;
        std::unordered_map<uint8_t, VarMeta::Type> types;
        std::unordered_map<std::string, size_t>    remaining_uses;
        std::vector<std::string>                   dead_vars;
        std::vector<std::vector<std::string>>      block_scopes;
        std::array<bool, 32>                       used_regs{};
    };

   public:
    CodeGen(SourceManager&     source_manager,
            const VarUsageMap* var_usage = nullptr);

    Chunk gen(AST::Node* node);

   private:
    SourceManager&     source_manager;
    const VarUsageMap* var_usage;

    bool        is_murrspace;
    std::string cur_ms;

    int next_arg;
    int loop_depth;

    bool      cur_is_func;
    ScopeMeta cur_meta;
    Chunk     chunk;

    struct PendingCall {
        size_t      ins_idx;
        std::string func_name;
    };
    std::vector<PendingCall> pending_calls;

   private:
    void gen_generic(AST::Node* node);

    void gen_unit(AST::UnitDecl* unit);
    void gen_murrspace(AST::MurrspaceDecl* decl);
    void gen_compound(AST::CompoundStmt* stmt);
    void gen_func(AST::FunctionDecl* func);
    void gen_func_call(AST::FuncCallDecl* decl, uint8_t* dest_reg);
    void gen_param(AST::ParamDecl* param);
    void gen_var_decl(AST::VariableDecl* decl);
    void gen_assign_decl(AST::AssignStmt* stmt);
    void gen_ret_stmt(AST::RetStmt* stmt);
    void gen_if(AST::IfStmt* stmt);
    void gen_while(AST::WhileStmt* stmt);
    void gen_for(AST::ForStmt* stmt);

    void gen_expression(AST::Node* stmt, VarMeta& var_meta);

    uint8_t claim_reg();
    void    release_reg(uint8_t reg);

    void consume_var(const std::string& name);
    void flush_dead_vars();
    void push_block_scope();
    void pop_block_scope();

    void push_scope_meta(const std::string& name, const std::string& type);

    VarMeta       find_var_meta(const std::string& name);
    void          gen_expr_to_reg(AST::Node* stmt, uint8_t target_reg);
    uint8_t       eval_operand(AST::Node* node, bool& is_temp);
    void          emit_int_const(int64_t val, uint8_t target_reg);
    static Opcode op_to_opcode(std::string_view op);

   private:
    void     gen_msl_func(const std::string& name, uint8_t* dest_reg);
    std::any eval_global_init(AST::Node* node, const std::string& type_lex);
    int32_t  eval_global_int(AST::Node* node);

    static std::any convert_lexeme(const Token& type, Token* value);
};
