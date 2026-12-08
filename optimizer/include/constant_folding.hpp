#pragma once

#include <cstddef>

#include "../../core/source_manager.hpp"
#include "ast_visitor.hpp"
#include "constant_evaluator.hpp"

class ConstantFoldingPass : public ASTOptimizerVisitor {
   public:
    explicit ConstantFoldingPass(SourceManager& source);

    size_t get_folded_count() const noexcept;

   protected:
    void on_binary(std::unique_ptr<AST::Node>& node) override;
    void on_unary(std::unique_ptr<AST::Node>& node) override;

   private:
    SourceManager&    source;
    ConstantEvaluator evaluator;
    size_t            folded_count;

    void try_fold(std::unique_ptr<AST::Node>& node);
};
