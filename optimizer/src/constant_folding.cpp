#include "../include/constant_folding.hpp"

#include <stdexcept>
#include <string>

namespace {

bool is_pure_expr(const AST::Node* node, const SourceManager& source) {
    if (!node) return true;
    if (node->type == AST::FUNC_CALL_DECL) return false;
    if (node->type == AST::BINARY_OPERATION &&
        source.get(node->ref_idx).get_lexeme() == "/") {
        return false;
    }
    for (const auto& kid : node->kids) {
        if (!is_pure_expr(kid.get(), source)) return false;
    }
    return true;
}

}  // namespace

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
    if (node && node->type == AST::BINARY_OPERATION) {
        try_simplify_algebraic(node);
    }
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

void ConstantFoldingPass::try_simplify_algebraic(
    std::unique_ptr<AST::Node>& node) {
    if (!node || node->kids.size() != 2 || !node->kids[0] || !node->kids[1]) {
        return;
    }

    auto eval_const = [&](const AST::Node* n) -> std::optional<int64_t> {
        if (!n || n->type != AST::INT_LITERAL_DECL) return std::nullopt;
        try {
            return evaluator.evaluate(n);
        } catch (const std::exception&) {
            return std::nullopt;
        }
    };

    const auto        lval = eval_const(node->kids[0].get());
    const auto        rval = eval_const(node->kids[1].get());
    const std::string op = source.get(node->ref_idx).get_lexeme();

    auto replace_with_int = [&](int64_t val) {
        const Position pos = source.get(node->ref_idx).get_pos();
        const uint32_t ref =
            source.push(Token(TokenType::NUMBER, pos, std::to_string(val)));
        auto lit = std::make_unique<AST::IntLiteralDecl>();
        lit->ref_idx = ref;
        node = std::move(lit);
        folded_count++;
    };

    if (op == "+") {
        if (rval && *rval == 0) {
            node = std::move(node->kids[0]);
            folded_count++;
            return;
        }
        if (lval && *lval == 0) {
            node = std::move(node->kids[1]);
            folded_count++;
            return;
        }
    } else if (op == "-") {
        if (rval && *rval == 0) {
            node = std::move(node->kids[0]);
            folded_count++;
            return;
        }
    } else if (op == "*") {
        if (rval && *rval == 1) {
            node = std::move(node->kids[0]);
            folded_count++;
            return;
        }
        if (lval && *lval == 1) {
            node = std::move(node->kids[1]);
            folded_count++;
            return;
        }
        if (rval && *rval == 0 && is_pure_expr(node->kids[0].get(), source)) {
            replace_with_int(0);
            return;
        }
        if (lval && *lval == 0 && is_pure_expr(node->kids[1].get(), source)) {
            replace_with_int(0);
            return;
        }
    } else if (op == "/") {
        if (rval && *rval == 1) {
            node = std::move(node->kids[0]);
            folded_count++;
            return;
        }
    } else if (op == "|" || op == "^") {
        if (rval && *rval == 0) {
            node = std::move(node->kids[0]);
            folded_count++;
            return;
        }
        if (lval && *lval == 0) {
            node = std::move(node->kids[1]);
            folded_count++;
            return;
        }
    } else if (op == "&" || op == "&&") {
        if (rval && *rval == 0 && is_pure_expr(node->kids[0].get(), source)) {
            replace_with_int(0);
            return;
        }
        if (lval && *lval == 0 && is_pure_expr(node->kids[1].get(), source)) {
            replace_with_int(0);
            return;
        }
    } else if (op == "||") {
        if (rval && *rval != 0 && is_pure_expr(node->kids[0].get(), source)) {
            replace_with_int(1);
            return;
        }
        if (lval && *lval != 0 && is_pure_expr(node->kids[1].get(), source)) {
            replace_with_int(1);
            return;
        }
    }
}
