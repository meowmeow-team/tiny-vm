#include "../include/dead_code_elimination.hpp"

#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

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

std::optional<int64_t> parse_const_int(const AST::Node*     node,
                                       const SourceManager& source) {
    if (!node || node->type != AST::INT_LITERAL_DECL) return std::nullopt;
    const auto& text = source.get(node->ref_idx).get_lexeme();
    int64_t     val = 0;
    auto [ptr, ec] =
        std::from_chars(text.data(), text.data() + text.size(), val);
    if (ec != std::errc{} || ptr != text.data() + text.size()) {
        return std::nullopt;
    }
    return val;
}

void collect_reads(const AST::Node* node, const SourceManager& source,
                   std::unordered_set<std::string>& reads) {
    if (!node) return;

    if (node->type == AST::ASSIGN_STMT) {
        if (node->kids.size() >= 2 && node->kids[1]) {
            collect_reads(node->kids[1].get(), source, reads);
        }
        return;
    }

    if (node->type == AST::REF_VAR_DECL || node->type == AST::ARG_DECL) {
        reads.insert(source.get(node->ref_idx).get_lexeme());
        return;
    }

    for (const auto& kid : node->kids) {
        collect_reads(kid.get(), source, reads);
    }
}

bool is_in_local_scopes(
    const std::string&                                  name,
    const std::vector<std::unordered_set<std::string>>& scopes) {
    for (auto it = scopes.rbegin(); it != scopes.rend(); ++it) {
        if (it->contains(name)) return true;
    }
    return false;
}

bool prune_compound(AST::CompoundStmt&                            stmt,
                    const SourceManager&                          source,
                    const std::unordered_set<std::string>&        reads,
                    std::vector<std::unordered_set<std::string>>& scopes,
                    size_t&                                       eliminated) {
    bool changed = false;
    scopes.emplace_back();

    std::vector<std::unique_ptr<AST::Node>> kept;
    kept.reserve(stmt.kids.size());

    bool after_return = false;
    for (auto& kid : stmt.kids) {
        if (!kid) continue;

        if (after_return) {
            eliminated++;
            changed = true;
            continue;
        }

        if (kid->type == AST::IF_STMT && kid->kids.size() >= 2) {
            const auto cond = parse_const_int(kid->kids[0].get(), source);
            if (cond && *cond == 0) {
                eliminated++;
                changed = true;
                continue;
            }
            if (kid->kids[1] && kid->kids[1]->type == AST::COMPOUND_STMT) {
                changed |= prune_compound(
                    *static_cast<AST::CompoundStmt*>(kid->kids[1].get()),
                    source, reads, scopes, eliminated);
            }
            kept.push_back(std::move(kid));
            continue;
        }

        if (kid->type == AST::WHILE_STMT && kid->kids.size() >= 2) {
            const auto cond = parse_const_int(kid->kids[0].get(), source);
            if (cond && *cond == 0) {
                eliminated++;
                changed = true;
                continue;
            }
            if (kid->kids[1] && kid->kids[1]->type == AST::COMPOUND_STMT) {
                changed |= prune_compound(
                    *static_cast<AST::CompoundStmt*>(kid->kids[1].get()),
                    source, reads, scopes, eliminated);
            }
            kept.push_back(std::move(kid));
            continue;
        }

        if (kid->type == AST::FOR_STMT && kid->kids.size() == 4) {
            scopes.emplace_back();
            if (kid->kids[0] && kid->kids[0]->type == AST::ASSIGN_STMT &&
                !kid->kids[0]->kids.empty() &&
                kid->kids[0]->kids[0]->type == AST::VARIABLE_DECL) {
                scopes.back().insert(
                    source.get(kid->kids[0]->kids[0]->ref_idx).get_lexeme());
            }
            if (kid->kids[3] && kid->kids[3]->type == AST::COMPOUND_STMT) {
                changed |= prune_compound(
                    *static_cast<AST::CompoundStmt*>(kid->kids[3].get()),
                    source, reads, scopes, eliminated);
            }
            scopes.pop_back();
            kept.push_back(std::move(kid));
            continue;
        }

        if (kid->type == AST::ASSIGN_STMT && kid->kids.size() == 2 &&
            kid->kids[0] && kid->kids[1]) {
            const auto& lhs = kid->kids[0];
            const auto& rhs = kid->kids[1];
            const auto& name = source.get(lhs->ref_idx).get_lexeme();

            if (lhs->type == AST::VARIABLE_DECL) {
                scopes.back().insert(name);
                if (!reads.contains(name) && is_pure_expr(rhs.get(), source)) {
                    eliminated++;
                    changed = true;
                    continue;
                }
            } else if (lhs->type == AST::REF_VAR_DECL) {
                if (is_in_local_scopes(name, scopes) && !reads.contains(name) &&
                    is_pure_expr(rhs.get(), source)) {
                    eliminated++;
                    changed = true;
                    continue;
                }
            }
            kept.push_back(std::move(kid));
            continue;
        }

        if (kid->type == AST::RET_STMT) {
            after_return = true;
        }

        kept.push_back(std::move(kid));
    }

    stmt.kids = std::move(kept);
    scopes.pop_back();
    return changed;
}

}  // namespace

DeadCodeEliminationPass::DeadCodeEliminationPass(const SourceManager& source)
    : source(source), eliminated_count(0) {}

size_t DeadCodeEliminationPass::get_eliminated_count() const noexcept {
    return eliminated_count;
}

void DeadCodeEliminationPass::run(AST::UnitDecl& unit) {
    for (auto& kid : unit.kids) {
        if (!kid) continue;
        if (kid->type == AST::FUNC_DECL) {
            optimize_function(*static_cast<AST::FunctionDecl*>(kid.get()));
        } else if (kid->type == AST::MURRSPACE_DECL && !kid->kids.empty() &&
                   kid->kids[0]) {
            for (auto& mkid : kid->kids[0]->kids) {
                if (mkid && mkid->type == AST::FUNC_DECL) {
                    optimize_function(
                        *static_cast<AST::FunctionDecl*>(mkid.get()));
                }
            }
        }
    }
}

void DeadCodeEliminationPass::optimize_function(AST::FunctionDecl& func) {
    AST::CompoundStmt*              body = nullptr;
    std::unordered_set<std::string> param_names;

    for (auto& kid : func.kids) {
        if (!kid) continue;
        if (kid->type == AST::PARAM_DECL) {
            param_names.insert(source.get(kid->ref_idx).get_lexeme());
        } else if (kid->type == AST::COMPOUND_STMT) {
            body = static_cast<AST::CompoundStmt*>(kid.get());
        }
    }
    if (!body) return;

    bool changed = true;
    while (changed) {
        std::unordered_set<std::string> reads;
        collect_reads(body, source, reads);

        std::vector<std::unordered_set<std::string>> scopes;
        scopes.push_back(param_names);
        changed = prune_compound(*body, source, reads, scopes, eliminated_count);
    }
}
