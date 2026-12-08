#include "../include/constant_folding.hpp"

#include <stdexcept>
#include <string>

ConstantFoldingPass::ConstantFoldingPass(SourceManager& source)
    : source(source), evaluator(source), folded_count(0) {}

size_t ConstantFoldingPass::get_folded_count() const noexcept {
    return folded_count;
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
