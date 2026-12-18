#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "../../core/source_manager.hpp"
#include "ast_visitor.hpp"
#include "constant_evaluator.hpp"

class ConstantFoldingPass : public ASTOptimizerVisitor {
   public:
    explicit ConstantFoldingPass(SourceManager& source);

    size_t get_folded_count() const noexcept;

   protected:
    void visit(std::unique_ptr<AST::Node>& node) override;
    void on_binary(std::unique_ptr<AST::Node>& node) override;
    void on_unary(std::unique_ptr<AST::Node>& node) override;
    void on_ref_var(std::unique_ptr<AST::Node>& node) override;

   private:
    using ConstScope = std::unordered_map<std::string, std::optional<int64_t>>;

    SourceManager&          source;
    ConstantEvaluator       evaluator;
    size_t                  folded_count;
    std::vector<ConstScope> const_scopes;

    void                   try_fold(std::unique_ptr<AST::Node>& node);
    void                   try_simplify_algebraic(std::unique_ptr<AST::Node>& node);
    std::optional<int64_t> lookup_const(const std::string& name) const;
};
