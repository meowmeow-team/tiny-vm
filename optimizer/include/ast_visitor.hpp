#pragma once

#include <memory>

#include "../../parser/include/ast.hpp"

class ASTOptimizerVisitor {
   public:
    virtual ~ASTOptimizerVisitor() = default;

    void run(AST::UnitDecl& unit);

   protected:
    void         visit_children(AST::Node& node);
    virtual void visit(std::unique_ptr<AST::Node>& node);

    virtual void on_binary(std::unique_ptr<AST::Node>& node);
    virtual void on_unary(std::unique_ptr<AST::Node>& node);
    virtual void on_ref_var(std::unique_ptr<AST::Node>& node);
    virtual void on_assign(std::unique_ptr<AST::Node>& node);
    virtual void on_if(std::unique_ptr<AST::Node>& node);
    virtual void on_while(std::unique_ptr<AST::Node>& node);
    virtual void on_for(std::unique_ptr<AST::Node>& node);
    virtual void on_return(std::unique_ptr<AST::Node>& node);
};
