#include "../include/ast_visitor.hpp"

void ASTOptimizerVisitor::run(AST::UnitDecl& unit) { visit_children(unit); }

void ASTOptimizerVisitor::visit_children(AST::Node& node) {
    for (auto& kid : node.kids) {
        if (kid) {
            visit(kid);
        }
    }
}

void ASTOptimizerVisitor::visit(std::unique_ptr<AST::Node>& node) {
    if (!node) return;
    visit_children(*node);

    switch (node->type) {
        case AST::BINARY_OPERATION:
            on_binary(node);
            break;
        case AST::UNARY_OPERATION:
            on_unary(node);
            break;
        case AST::REF_VAR_DECL:
            on_ref_var(node);
            break;
        case AST::ASSIGN_STMT:
            on_assign(node);
            break;
        case AST::IF_STMT:
            on_if(node);
            break;
        case AST::WHILE_STMT:
            on_while(node);
            break;
        case AST::FOR_STMT:
            on_for(node);
            break;
        case AST::RET_STMT:
            on_return(node);
            break;
        default:
            break;
    }
}

void ASTOptimizerVisitor::on_binary(std::unique_ptr<AST::Node>&) {}
void ASTOptimizerVisitor::on_unary(std::unique_ptr<AST::Node>&) {}
void ASTOptimizerVisitor::on_ref_var(std::unique_ptr<AST::Node>&) {}
void ASTOptimizerVisitor::on_assign(std::unique_ptr<AST::Node>&) {}
void ASTOptimizerVisitor::on_if(std::unique_ptr<AST::Node>&) {}
void ASTOptimizerVisitor::on_while(std::unique_ptr<AST::Node>&) {}
void ASTOptimizerVisitor::on_for(std::unique_ptr<AST::Node>&) {}
void ASTOptimizerVisitor::on_return(std::unique_ptr<AST::Node>&) {}
