#pragma once

#include <cstddef>

#include "../../core/source_manager.hpp"
#include "../../parser/include/ast.hpp"

class DeadCodeEliminationPass {
   public:
    explicit DeadCodeEliminationPass(const SourceManager& source);

    void   run(AST::UnitDecl& unit);
    size_t get_eliminated_count() const noexcept;

   private:
    const SourceManager& source;
    size_t               eliminated_count;

    void optimize_function(AST::FunctionDecl& func);
};
