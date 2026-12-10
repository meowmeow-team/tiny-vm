#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace AST {

enum NodeType {
    BASE,  // 0
    UNIT_DECL,
    MURRSPACE_DECL,
    FUNC_DECL,
    PARAM_DECL,
    ARG_DECL,  // 5
    COMPOUND_STMT,
    ASSIGN_STMT,
    VARIABLE_DECL,
    REF_VAR_DECL,
    INT_LITERAL_DECL,  // 10
    FUNC_CALL_DECL,
    BINARY_OPERATION,
    ARRAY_DECL,
    ARRAY_REF_DECL,
    IF_STMT,  // 15
    WHILE_STMT,
    FOR_STMT,
    RET_STMT,
    CHAR_LITERAL_DECL,
    UNARY_OPERATION  // 20
};

struct Node {
    Node(NodeType type);
    virtual ~Node() = default;

    Node(const Node& other) = delete;
    Node& operator=(const Node& other) = delete;

    Node(Node&& other) = default;
    Node& operator=(Node&& other) noexcept = default;

    NodeType type;
    uint32_t ref_idx;  // an index of corresponding element (lexeme) in the
                       // tokens vector for example: if this node contains
                       // variable a (int a = 10), ref_idx gonna be reference to
                       // the token with 'a' lexeme, damn

    std::vector<std::unique_ptr<Node>> kids;
};

// root of the unit (ex. file)
struct UnitDecl : public Node {
    UnitDecl();
    UnitDecl(const std::string& file_name);

    std::string file_name;

    // dumb debug thing
    void print(UnitDecl* unit) const noexcept;
    // TODO delete it then parser is gonna be ready, or make it cooler
};

// murrspace decl
// kids are functions and only functions
struct MurrspaceDecl : public Node {
    MurrspaceDecl();
};

// funcition declaration
// contains: ref_idx - to the name,
// ref_type - to the type, param structs in the kids
struct FunctionDecl : public Node {
    FunctionDecl();
    uint32_t ref_type;
};

// param declaration inside the function
// contains: ref_idx - to the name, ref_type - to the type
struct ParamDecl : public Node {
    ParamDecl();

    uint32_t ref_type;
};

// arg means param in a function calling
struct ArgDecl : public Node {
    ArgDecl();
};

// body of the fucntion, like  { ... }
struct CompoundStmt : public Node {
    CompoundStmt();
};

struct AssignStmt : public Node {
    AssignStmt();
};

// variable declaration
// contains ref to the type(token) and to the value (token)
struct VariableDecl : public Node {
    VariableDecl();

    uint32_t ref_type;  // identical shithole like the ref_idx, but this thing
                        // is a reference to the token with this variable type
};

// just a reference to the another variable
// contains as a ref_idx, but this is not a reference to previous token
struct RefVarDecl : public Node {
    RefVarDecl();
};

struct IntLiteralDecl : public Node {
    IntLiteralDecl();
};

// function calling
// example: larp();
// should be able to contain kids like func pars (args)
struct FuncCallDecl : public Node {
    FuncCallDecl();

    bool     has_namespace;
    uint32_t ref_ns;
};

struct BinaryOperation : public Node {
    BinaryOperation();
};

// kids are arg decl
struct ArrayDecl : public Node {
    ArrayDecl();
    uint32_t ref_type;
    uint32_t size;
};

// kids are arg decl too
struct ArrayRefDecl : public Node {
    ArrayRefDecl();
    uint32_t idx;
};

// for if-statements if (cond) {...} else {...}
// kids[0] - BinaryOperation
// kids[1] - CompoundStmt
// kids[2] - CompoundStmt
struct IfStmt : public Node {
    IfStmt();
};

// for while-statements while (cond) {...}
// kids[0] - BinaryOperation
// kids[1] - CompoundStmt
struct WhileStmt : public Node {
    WhileStmt();
};

// for for (init; condition; step) { ... }
// kids[0] - assignStmt (?)
// kids[1] - BinaryOperation
// kids[2] - assignStmt (?)
// kids[3] - CompoundStmt
struct ForStmt : public Node {
    ForStmt();
};

// for 'return' keyword
// has only one kid -> returning value
struct RetStmt : public Node {
    RetStmt();
};

struct CharLiteralDecl : public Node {
    CharLiteralDecl();
};

struct UnaryOperation : public Node {
    UnaryOperation();
};

};  // namespace AST
