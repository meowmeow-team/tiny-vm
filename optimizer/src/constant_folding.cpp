#include "../include/constant_folding.hpp"

#include <stdexcept>
#include <string>

ConstantFoldingPass::ConstantFoldingPass(SourceManager& source)
    : source(source), evaluator(source), folded_count(0), const_scopes(1) {}

size_t ConstantFoldingPass::get_folded_count() const noexcept {
    return folded_count;
}

std::optional<int64_t> ConstantFoldingPass::lookup_const(
    const std::string& name) const {
    for (auto it = const_scopes.rbegin(); it != const_scopes.rend(); ++it) {
        auto found = it->find(name);
        if (found != it->end()) {
            return found->second;
        }
    }
    return std::nullopt;
}

void ConstantFoldingPass::visit(std::unique_ptr<AST::Node>& node) {
    if (!node) return;

    if (node->type == AST::FUNC_DECL || node->type == AST::COMPOUND_STMT ||
        node->type == AST::FOR_STMT) {
        const_scopes.emplace_back();
        ASTOptimizerVisitor::visit(node);
        const_scopes.pop_back();
        return;
    }

    if (node->type == AST::PARAM_DECL) {
        const_scopes.back()[source.get(node->ref_idx).get_lexeme()] =
            std::nullopt;
        return;
    }

    if (node->type == AST::VARIABLE_DECL) {
        const_scopes.back()[source.get(node->ref_idx).get_lexeme()] =
            std::nullopt;
        return;
    }

    if (node->type == AST::ASSIGN_STMT && node->kids.size() == 2) {
        if (node->kids[1]) {
            visit(node->kids[1]);
        }

        if (node->kids[0] && node->kids[0]->type == AST::VARIABLE_DECL) {
            auto*       var = static_cast<AST::VariableDecl*>(node->kids[0].get());
            const auto& name = source.get(var->ref_idx).get_lexeme();
            if (var->is_const) {
                std::optional<int64_t> val;
                try {
                    val = evaluator.evaluate(node->kids[1].get());
                } catch (const std::exception&) {
                    val = std::nullopt;
                }
                const_scopes.back()[name] = val;
            } else {
                const_scopes.back()[name] = std::nullopt;
            }
        }
        return;
    }

    ASTOptimizerVisitor::visit(node);
}

void ConstantFoldingPass::on_ref_var(std::unique_ptr<AST::Node>& node) {
    if (!node) return;
    const auto& name = source.get(node->ref_idx).get_lexeme();
    const auto  val = lookup_const(name);
    if (!val) return;

    const Position pos = source.get(node->ref_idx).get_pos();
    const uint32_t new_ref =
        source.push(Token(TokenType::NUMBER, pos, std::to_string(*val)));
    auto folded = std::make_unique<AST::IntLiteralDecl>();
    folded->ref_idx = new_ref;
    node = std::move(folded);
    folded_count++;
}

void ConstantFoldingPass::on_binary(std::unique_ptr<AST::Node>& node) {
    try_fold(node);
}

void ConstantFoldingPass::on_unary(std::unique_ptr<AST::Node>& node) {
    try_fold(node);
}

void ConstantFoldingPass::try_fold(std::unique_ptr<AST::Node>& node) {
    if (!node) return;

    std::optional<int64_t> result;
    try {
        result = evaluator.evaluate(node.get());
    } catch (const std::domain_error&) {
        return;
    } catch (const std::overflow_error&) {
        return;
    }

    if (!result) return;

    const Position pos = source.get(node->ref_idx).get_pos();
    const uint32_t new_ref =
        source.push(Token(TokenType::NUMBER, pos, std::to_string(*result)));

    auto folded = std::make_unique<AST::IntLiteralDecl>();
    folded->ref_idx = new_ref;
    node = std::move(folded);
    folded_count++;
}
