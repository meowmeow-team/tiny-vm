#include "../include/parser.hpp"

#include "../../core/exception.hpp"

std::unordered_map<std::string, uint8_t> Parser::pratt_priorities = {
    {"||", 2}, {"&&", 3}, {"|", 4},  {"^", 5},  {"&", 6},
    {"==", 7}, {"!=", 7}, {"<", 8},  {">", 8},  {"<=", 8},
    {">=", 8}, {"+", 9},  {"-", 9},  {"*", 10}, {"/", 10}};

Parser::Parser(SourceManager& source_manager, Logger& logger)
    : source_manager(source_manager), logger(logger) {}

AST::UnitDecl Parser::parse_unit(const std::string& file_name) {
    AST::UnitDecl unit{};
    unit.file_name = file_name;

    uint32_t idx = 0;
    while (idx < source_manager.size()) {
        auto node = resolve(idx);
        unit.kids.push_back(std::move(node));
    }

    return unit;
}

// resolving the problem what exactly are we parsing
std::unique_ptr<AST::Node> Parser::resolve(uint32_t& idx) {
    if (idx >= source_manager.size())
        throw vm::syntax_error("unit decl eof", 0, 0);

    const auto& first = source_manager.get(idx);
    if (first.get_type() == TokenType::KEYWORD_MURRSPACE) {
        // murrspace
        return parse_murrspace(idx);
    }
    if (first.get_type() == TokenType::KEYWORD_CONST) {
        // const global variable
        return parse_global_var(idx);
    }
    if (first.get_type() == TokenType::KEYWORD_TYPE) {
        // or global var decl or function
        if (idx + 2 >= source_manager.size())
            throw vm::syntax_error("incomplete decl", first.get_pos().row,
                                   first.get_pos().column);

        const auto& as = source_manager.get(idx + 2);
        if (as.get_type() == TokenType::SYMBOL_ASSIGN ||
            as.get_type() == TokenType::SEMICOLON) {
            // global variable
            return parse_global_var(idx);
        }
        if (as.get_type() == TokenType::SYMBOL) {
            // function decl
            return parse_func(idx);
        }
    }

    throw vm::syntax_error("unexpected token in unit parsing",
                           first.get_pos().row, first.get_pos().column);
}

std::unique_ptr<AST::Node> Parser::parse_global_var(uint32_t& idx) {
    check_eof(idx);
    bool is_const = false;
    if (source_manager.get(idx).get_type() == TokenType::KEYWORD_CONST) {
        is_const = true;
        idx++;
        check_eof(idx);
    }

    const auto& type_tok = source_manager.get(idx);
    if (type_tok.get_type() != TokenType::KEYWORD_TYPE) {
        throw vm::syntax_error("expected type in global var decl",
                               type_tok.get_pos().row,
                               type_tok.get_pos().column);
    }
    const uint32_t type_idx = idx++;

    check_eof(idx);
    const auto& name_tok = source_manager.get(idx);
    if (name_tok.get_type() != TokenType::IDENTIFIER) {
        throw vm::syntax_error("expected identifier in global var decl",
                               name_tok.get_pos().row,
                               name_tok.get_pos().column);
    }
    const uint32_t name_idx = idx++;

    auto var = std::make_unique<AST::VariableDecl>();
    var->ref_type = type_idx;
    var->ref_idx = name_idx;
    var->is_const = is_const;

    check_eof(idx);
    const auto& next = source_manager.get(idx);
    if (next.get_type() == TokenType::SEMICOLON) {
        if (is_const) {
            throw vm::syntax_error("const global variable must be initialized",
                                   next.get_pos().row, next.get_pos().column);
        }
        idx++;
        return var;
    }

    if (next.get_type() != TokenType::SYMBOL_ASSIGN) {
        throw vm::syntax_error("expected '=' or ';' in global var decl",
                               next.get_pos().row, next.get_pos().column);
    }
    idx++;

    auto expr = pratt_parse(idx, 0);
    check_eof(idx);
    check_semicolon(idx++);

    auto assign = std::make_unique<AST::AssignStmt>();
    assign->kids.push_back(std::move(var));
    assign->kids.push_back(std::move(expr));
    return assign;
}

std::unique_ptr<AST::FunctionDecl> Parser::parse_func(uint32_t& idx) {
    if (idx >= source_manager.size())
        throw vm::syntax_error("unexpected end of file", 0, 0);

    if (source_manager.size() - idx < MIN_FUNC_DECL)
        throw vm::syntax_error("func syntax parsing error",
                               source_manager.get(idx).get_pos().row,
                               source_manager.get(idx).get_pos().column);

    std::unique_ptr<AST::FunctionDecl> func =
        std::make_unique<AST::FunctionDecl>();

    // function parsing pipeline lol (kms)
    try {
        parse_func_def(idx, *func);
        parse_func_params(idx, func->kids);
        parse_func_body(idx, *func);
    } catch (const vm::syntax_error& e) {
        logger.log(Logger::ERROR, "func parsing pipeline failed:\n", e.what());
        throw;
    }

    return func;
}

std::unique_ptr<AST::MurrspaceDecl> Parser::parse_murrspace(uint32_t& idx) {
    auto murrspace = std::make_unique<AST::MurrspaceDecl>();

    idx++;
    const auto& name = source_manager.get(idx);
    if (name.get_type() != TokenType::IDENTIFIER)
        throw vm::syntax_error("expected the name of murrspace",
                               name.get_pos().row, name.get_pos().column);

    murrspace->ref_idx = idx++;
    auto body = parse_murrspace_block(idx);
    murrspace->kids.push_back(std::move(body));

    return murrspace;
}

// example: int main(
void Parser::parse_func_def(uint32_t& idx, AST::FunctionDecl& func) {
    uint8_t words = 0;
    while (idx < source_manager.size()) {
        const auto& token = source_manager.get(idx);
        switch (words) {
            case 0:
                if (token.get_type() != TokenType::KEYWORD_TYPE)
                    throw vm::syntax_error(
                        "func parsing: first one is not a keyword",
                        token.get_pos().row, token.get_pos().column);
                func.ref_type = idx;
                break;
            case 1:
                if (token.get_type() != TokenType::IDENTIFIER)
                    throw vm::syntax_error(
                        "func parsing: second one is not an identifier",
                        token.get_pos().row, token.get_pos().column);

                func.ref_idx = idx;
                break;
            case 2:
                if (token.get_type() != TokenType::SYMBOL)
                    throw vm::syntax_error("func parsing: there is no ()",
                                           token.get_pos().row,
                                           token.get_pos().column);
                if (token.get_lexeme()[0] != '(')
                    throw vm::syntax_error("func parsing: wrong symbol",
                                           token.get_pos().row,
                                           token.get_pos().column);
                idx++;
                return;
            default:
                throw vm::syntax_error("func def parsing ub", 0, 0);
        }

        words++;
        idx++;
    }

    throw vm::syntax_error("func def parsing failed", 0, 0);
}

// example: int a, int b)
void Parser::parse_func_params(uint32_t&                                idx,
                               std::vector<std::unique_ptr<AST::Node>>& res) {
    check_eof(idx);
    if (source_manager.get(idx).get_type() == TokenType::SYMBOL &&
        source_manager.get(idx).get_lexeme() == ")") {
        idx++;
        return;
    }

    while (idx < source_manager.size()) {
        const auto& type_tok = source_manager.get(idx);
        if (type_tok.get_type() != TokenType::KEYWORD_TYPE) {
            throw vm::syntax_error("func pars parsing: variable without type",
                                   type_tok.get_pos().row,
                                   type_tok.get_pos().column);
        }
        const uint32_t type_idx = idx++;

        check_eof(idx);
        const auto& name_tok = source_manager.get(idx);
        if (name_tok.get_type() != TokenType::IDENTIFIER) {
            throw vm::syntax_error("func pars parsing: variable without name",
                                   name_tok.get_pos().row,
                                   name_tok.get_pos().column);
        }

        auto param = std::make_unique<AST::ParamDecl>();
        param->ref_type = type_idx;
        param->ref_idx = idx++;
        res.push_back(std::move(param));

        check_eof(idx);
        const auto& sep = source_manager.get(idx);
        if (sep.get_type() == TokenType::SYMBOL && sep.get_lexeme() == ")") {
            idx++;
            return;
        }
        if (sep.get_type() == TokenType::SYMBOL && sep.get_lexeme() == ",") {
            idx++;
            continue;
        }

        throw vm::syntax_error("func pars parsing: expected ',' or ')'",
                               sep.get_pos().row, sep.get_pos().column);
    }

    throw vm::syntax_error("func pars parsing failed", 0, 0);
}

// example: {
//     int a = 10;
//     int b = 20;
//     int c = a + b;
//     return c;
// }
void Parser::parse_func_body(uint32_t& idx, AST::FunctionDecl& func) {
    auto body = parse_block(idx);
    func.kids.push_back(std::move(body));
}

// example: int a = 10;
//          int a = func();
//          b = 20;
//          b = a;
//          TODO func(); -> parse_func_call
//          TODO for(...)
//          TODO while(...)
void Parser::parse_func_decl(uint32_t& idx, AST::CompoundStmt& cstmt) {
    if (idx >= source_manager.size())
        throw vm::syntax_error("end of file", 0, 0);

    const auto& token = source_manager.get(idx);
    auto        type = token.get_type();

    if (type == TokenType::KEYWORD) {
        if (token.get_lexeme() == "if") {
            parse_if(idx, cstmt);
            return;
        }
        if (token.get_lexeme() == "while") {
            parse_while(idx, cstmt);
            return;
        }
        if (token.get_lexeme() == "for") {
            parse_for(idx, cstmt);
            return;
        }

        if (token.get_lexeme() == "return") {
            parse_ret(idx, cstmt);
            return;
        }

        throw vm::syntax_error("unknown keyword in block", token.get_pos().row,
                               token.get_pos().column);
    }

    if (type == TokenType::KEYWORD_TYPE || type == TokenType::KEYWORD_CONST) {
        parse_func_assign(idx, cstmt);
        return;
    }

    if (type == TokenType::IDENTIFIER) {
        if (check_func_decl(idx) || check_namespace_decl(idx)) {
            // just func calling, like > func();
            parse_func_call(idx, cstmt);
            return;
        }

        parse_func_assign(idx, cstmt);
        return;
    }

    if (type == TokenType::KEYWORD_RET) {
        if (token.get_lexeme() == "return") {
            parse_ret(idx, cstmt);
            return;
        }

        throw vm::syntax_error("unknown keyword_ret in block",
                               token.get_pos().row, token.get_pos().column);
    }

    throw vm::syntax_error("unexpected token in block", token.get_pos().row,
                           token.get_pos().column);
}

// example: int a = 10;
//          int a = func(); (on the last one we call parse_func_call yo)
//          b = 20;
//          b = a;
void Parser::parse_func_assign(uint32_t& idx, AST::CompoundStmt& cstmt) {
    std::unique_ptr<AST::AssignStmt> astmt =
        std::make_unique<AST::AssignStmt>();

    if (idx >= source_manager.size())
        throw vm::syntax_error("incorrect end of file", 0, 0);

    bool is_const = false;
    if (source_manager.get(idx).get_type() == TokenType::KEYWORD_CONST) {
        is_const = true;
        idx++;
        check_eof(idx);
    }

    // left side of assigning operation
    const auto& f = source_manager.get(idx);
    if (f.get_type() == TokenType::KEYWORD_TYPE) {
        // [const] int a = ...
        const uint32_t idx_type = idx++;
        if (idx >= source_manager.size())
            throw vm::syntax_error("no variable name", f.get_pos().row,
                                   f.get_pos().column);

        const auto& n = source_manager.get(idx);
        if (n.get_type() != TokenType::IDENTIFIER)
            throw vm::syntax_error("no variable name was found",
                                   f.get_pos().row, f.get_pos().column);

        auto var = std::make_unique<AST::VariableDecl>();
        var->ref_type = idx_type;
        var->ref_idx = idx;
        var->is_const = is_const;
        astmt->kids.push_back(std::move(var));
        idx++;

    } else if (!is_const && f.get_type() == TokenType::IDENTIFIER) {
        // a = ...
        auto ref_var = std::make_unique<AST::RefVarDecl>();
        ref_var->ref_idx = idx;
        astmt->kids.push_back(std::move(ref_var));
        idx++;
    } else {
        throw vm::syntax_error("expected var decl", f.get_pos().row,
                               f.get_pos().column);
    }

    if (idx >= source_manager.size())
        throw vm::syntax_error("expected assgin symbol", f.get_pos().row,
                               f.get_pos().column);

    const auto& at = source_manager.get(idx);
    auto        at_type = at.get_type();

    if (at_type != TokenType::SYMBOL_ASSIGN)
        throw vm::syntax_error("expected assign symbol bro", at.get_pos().row,
                               at.get_pos().column);
    idx++;

    auto expression = pratt_parse(idx, 0);
    astmt->kids.push_back(std::move(expression));

    if (idx >= source_manager.size())
        throw vm::syntax_error("unexpected end of file", 0, 0);

    if (source_manager.get(idx).get_type() != TokenType::SEMICOLON)
        throw vm::syntax_error("expected semiclon after the expression",
                               source_manager.get(idx).get_pos().row,
                               source_manager.get(idx).get_pos().column);

    idx++;
    cstmt.kids.push_back(std::move(astmt));
}

// TODO make it possible to call some functions
std::unique_ptr<AST::Node> Parser::pratt_parse(uint32_t& idx,
                                               uint8_t   priority) {
    check_eof(idx);
    std::unique_ptr<AST::Node> fuck = nullptr;

    const auto& token = source_manager.get(idx);
    auto        type = token.get_type();
    if (type == TokenType::IDENTIFIER) {
        if (check_namespace_decl(idx)) {
            auto temp = std::make_unique<AST::FuncCallDecl>();
            temp->has_namespace = true;
            temp->ref_ns = idx++;
            check_eof(idx);
            idx++;  // skip '$'
            check_eof(idx);
            temp->ref_idx = idx++;
            check_eof(idx);
            const auto& lp = source_manager.get(idx++);
            if (lp.get_lexeme() != "(") {
                throw vm::syntax_error("expected '(' after namespaced call",
                                       lp.get_pos().row, lp.get_pos().column);
            }
            parse_func_args(idx, *temp);
            fuck = std::move(temp);
        } else if (check_func_decl(idx)) {
            auto t_idx = idx;
            idx += 2;

            auto temp = std::make_unique<AST::FuncCallDecl>();
            temp->ref_idx = t_idx;

            parse_func_args(idx, *temp);
            fuck = std::move(temp);
        } else {
            fuck = std::make_unique<AST::RefVarDecl>();
            fuck->ref_idx = idx++;
        }
    } else if (type == TokenType::NUMBER) {
        fuck = std::make_unique<AST::IntLiteralDecl>();
        fuck->ref_idx = idx++;
    } else if (type == TokenType::CHAR_LITERAL) {
        fuck = std::make_unique<AST::CharLiteralDecl>();
        fuck->ref_idx = idx++;
    } else if (type == TokenType::OPERATOR &&
               (token.get_lexeme() == "-" || token.get_lexeme() == "+" ||
                token.get_lexeme() == "!" || token.get_lexeme() == "~")) {
        const uint32_t    op_idx = idx++;
        constexpr uint8_t UNARY_PRIORITY = 11;
        auto              operand = pratt_parse(idx, UNARY_PRIORITY);
        auto              unary = std::make_unique<AST::UnaryOperation>();
        unary->ref_idx = op_idx;
        unary->kids.push_back(std::move(operand));
        fuck = std::move(unary);
    } else
        throw vm::syntax_error("pratt expected variable or identifier",
                               token.get_pos().row, token.get_pos().column);

    while (idx < source_manager.size()) {
        const auto& t = source_manager.get(idx);
        if (t.get_lexeme() == ";") break;

        auto it = pratt_priorities.find(t.get_lexeme());
        if (it == pratt_priorities.end() || it->second <= priority) break;

        uint32_t op_idx = idx++;

        auto rhs = pratt_parse(idx, it->second);

        std::unique_ptr<AST::BinaryOperation> op =
            std::make_unique<AST::BinaryOperation>();
        op->ref_idx = op_idx;
        op->kids.push_back(std::move(fuck));
        op->kids.push_back(std::move(rhs));

        fuck = std::move(op);
    }

    if (!fuck) throw vm::syntax_error("pratt is returning an nullptr", 0, 0);

    return fuck;
}

void Parser::parse_if(uint32_t& idx, AST::CompoundStmt& cstmt) {
    idx++;

    check_eof(idx);

    if (source_manager.get(idx).get_lexeme() != "(")
        throw vm::syntax_error("expected '(' after if", 0, 0);

    idx++;

    auto condition = pratt_parse(idx, 0);

    check_eof(idx);

    if (source_manager.get(idx).get_lexeme() != ")")
        throw vm::syntax_error("expected ')' after if condition", 0, 0);

    idx++;

    auto body = parse_block(idx);

    auto if_node = std::make_unique<AST::IfStmt>();
    if_node->kids.push_back(std::move(condition));
    if_node->kids.push_back(std::move(body));

    cstmt.kids.push_back(std::move(if_node));
}

std::unique_ptr<AST::CompoundStmt> Parser::parse_block(uint32_t& idx) {
    auto block = std::make_unique<AST::CompoundStmt>();

    check_eof(idx);

    if (source_manager.get(idx).get_lexeme() != "{") {
        throw vm::syntax_error("expected '{' to start block",
                               source_manager.get(idx).get_pos().row,
                               source_manager.get(idx).get_pos().column);
    }

    idx++;

    while (idx < source_manager.size()) {
        if (source_manager.get(idx).get_lexeme() == "}") {
            idx++;
            return block;
        }
        parse_func_decl(idx, *block);
    }

    throw vm::syntax_error("expected '}' to close block", 0, 0);
}

std::unique_ptr<AST::CompoundStmt> Parser::parse_murrspace_block(
    uint32_t& idx) {
    check_eof(idx);

    const auto& sym = source_manager.get(idx++);
    if (sym.get_lexeme() != "{")
        throw vm::syntax_error("expected { to start block", sym.get_pos().row,
                               sym.get_pos().column);

    auto block = std::make_unique<AST::CompoundStmt>();

    while (idx < source_manager.size()) {
        if (source_manager.get(idx).get_lexeme() == "}") {
            idx++;
            return block;
        }

        auto func = parse_func(idx);
        block->kids.push_back(std::move(func));
    }

    throw vm::syntax_error("expected '}' to close block", 0, 0);
}

void Parser::parse_while(uint32_t& idx, AST::CompoundStmt& cstmt) {
    idx++;

    check_eof(idx);

    if (source_manager.get(idx).get_lexeme() != "(") {
        throw vm::syntax_error("expected '(' after while",
                               source_manager.get(idx).get_pos().row,
                               source_manager.get(idx).get_pos().column);
    }
    idx++;
    auto condition = pratt_parse(idx, 0);

    check_eof(idx);

    if (source_manager.get(idx).get_lexeme() != ")") {
        throw vm::syntax_error("expected ')' after while condition",
                               source_manager.get(idx).get_pos().row,
                               source_manager.get(idx).get_pos().column);
    }
    idx++;

    auto body = parse_block(idx);

    auto while_node = std::make_unique<AST::WhileStmt>();
    while_node->kids.push_back(std::move(condition));
    while_node->kids.push_back(std::move(body));

    cstmt.kids.push_back(std::move(while_node));
}

void Parser::parse_for(uint32_t& idx, AST::CompoundStmt& cstmt) {
    idx++;  // skip 'for'

    check_eof(idx);
    if (source_manager.get(idx).get_lexeme() != "(") {
        throw vm::syntax_error("expected '(' after for",
                               source_manager.get(idx).get_pos().row,
                               source_manager.get(idx).get_pos().column);
    }
    idx++;

    auto for_node = std::make_unique<AST::ForStmt>();

    // 1. init (поддерживает и 'int i = 0;', и 'i = 0;', сам съедает ';')
    AST::CompoundStmt init_block;
    parse_func_assign(idx, init_block);
    if (init_block.kids.empty()) {
        throw vm::syntax_error("expected init statement in for", 0, 0);
    }
    for_node->kids.push_back(std::move(init_block.kids[0]));

    // 2. condition
    auto condition = pratt_parse(idx, 0);
    for_node->kids.push_back(std::move(condition));

    check_eof(idx);
    if (source_manager.get(idx).get_lexeme() != ";") {
        throw vm::syntax_error("expected ';' after for condition",
                               source_manager.get(idx).get_pos().row,
                               source_manager.get(idx).get_pos().column);
    }
    idx++;

    // 3. step (без ';' в конце: 'i = i + 1')
    check_eof(idx);
    const auto& step_var = source_manager.get(idx);
    if (step_var.get_type() != TokenType::IDENTIFIER) {
        throw vm::syntax_error("expected identifier in for step",
                               step_var.get_pos().row,
                               step_var.get_pos().column);
    }
    auto step_assign = std::make_unique<AST::AssignStmt>();
    auto ref_var = std::make_unique<AST::RefVarDecl>();
    ref_var->ref_idx = idx++;
    step_assign->kids.push_back(std::move(ref_var));

    check_eof(idx);
    if (source_manager.get(idx).get_type() != TokenType::SYMBOL_ASSIGN) {
        throw vm::syntax_error("expected '=' in for step",
                               source_manager.get(idx).get_pos().row,
                               source_manager.get(idx).get_pos().column);
    }
    idx++;

    auto step_expr = pratt_parse(idx, 0);
    step_assign->kids.push_back(std::move(step_expr));
    for_node->kids.push_back(std::move(step_assign));

    check_eof(idx);
    if (source_manager.get(idx).get_lexeme() != ")") {
        throw vm::syntax_error("expected ')' after for step",
                               source_manager.get(idx).get_pos().row,
                               source_manager.get(idx).get_pos().column);
    }
    idx++;

    // 4. body
    auto body = parse_block(idx);
    for_node->kids.push_back(std::move(body));

    cstmt.kids.push_back(std::move(for_node));
}

void Parser::parse_ret(uint32_t& idx, AST::CompoundStmt& cstmt) {
    auto ret = std::make_unique<AST::RetStmt>();
    ret->ref_idx = idx++;

    check_eof(idx);
    auto expr = pratt_parse(idx, 0);

    check_eof(idx);
    check_semicolon(idx++);

    ret->kids.push_back(std::move(expr));
    cstmt.kids.push_back(std::move(ret));
}

void Parser::parse_func_call(uint32_t& idx, AST::CompoundStmt& cstmt) {
    auto call = std::make_unique<AST::FuncCallDecl>();
    if (check_namespace_decl(idx)) {
        call->has_namespace = true;
        call->ref_ns = idx++;
        check_eof(idx);
        idx++;
        call->ref_idx = idx++;
    } else {
        // global func
        call->ref_idx = idx++;
    }

    check_eof(idx);
    const auto& s = source_manager.get(idx++);
    if (s.get_lexeme() != "(") {
        throw vm::syntax_error("expected '(' after func call", s.get_pos().row,
                               s.get_pos().column);
    }

    parse_func_args(idx, *call);

    check_eof(idx);
    check_semicolon(idx++);

    cstmt.kids.push_back(std::move(call));
}

void Parser::parse_func_args(uint32_t& idx, AST::FuncCallDecl& decl) {
    check_eof(idx);
    if (source_manager.get(idx).get_type() == TokenType::SYMBOL &&
        source_manager.get(idx).get_lexeme() == ")") {
        idx++;
        return;
    }

    while (idx < source_manager.size()) {
        check_eof(idx);

        const auto& sep = source_manager.get(idx);
        if (sep.get_type() == TokenType::SYMBOL && sep.get_lexeme() == ")") {
            idx++;
            return;
        }
        if (sep.get_type() == TokenType::SYMBOL && sep.get_lexeme() == ",") {
            idx++;
            continue;
        }

        auto arg = pratt_parse(idx, 0);
        if (!arg) throw vm::syntax_error("pratt parse returned nullptr", 0, 0);

        decl.kids.push_back(std::move(arg));
    }

    throw vm::syntax_error("unexpected end of file while parsing func args", 0,
                           0);
}

void Parser::check_semicolon(uint32_t idx) {
    const auto& r = source_manager.get(idx);
    if (r.get_lexeme() != ";")
        throw vm::syntax_error("expected semicolon", r.get_pos().row,
                               r.get_pos().column);
}

void Parser::check_eof(uint32_t idx) {
    if (idx >= source_manager.size())
        throw vm::syntax_error("unexpected end of file", 0, 0);
}

bool Parser::check_func_decl(uint32_t idx) {
    if (idx + 1 >= source_manager.size()) return false;

    const auto& p = source_manager.get(idx + 1);
    return p.get_type() == TokenType::SYMBOL && p.get_lexeme() == "(";
}

bool Parser::check_namespace_decl(uint32_t idx) {
    if (idx + 1 >= source_manager.size()) return false;

    const auto& p = source_manager.get(idx + 1);
    return p.get_type() == TokenType::MURRSPACE_SYMBOL;
}
