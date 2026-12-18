#pragma once

#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

#include "../../core/exception.hpp"
#include "../../lexer/include/token.hpp"

template <typename T>
class SymbolTable {
   public:
    SymbolTable() : src{} {}

    void push(const std::string& name, const T& t) {
        if (contains(name))
            throw vm::semantic_error(
                "something with that name already exists in the sym table");

        src.emplace(name, t);
    }

    const T& get(const std::string& name) const {
        auto it = src.find(name);
        if (it == src.end()) {
            std::cout << name << std::endl;
            throw vm::semantic_error("failed to get unknown name of var");
        }

        return it->second;
    }

    T& get_raw(const std::string& name) {
        auto it = src.find(name);
        if (it == src.end()) {
            std::cout << "raw: " << name << std::endl;
            throw vm::semantic_error("faled to get unknown name of var");
        }

        return it->second;
    }

    T& get(const std::string& name) {
        auto it = src.find(name);
        if (it == src.end()) {
            std::cout << "non const: " << name << std::endl;
            throw vm::semantic_error("failed to get unknown name of var");
        }
        return it->second;
    }

    bool contains(const std::string& name) const {
        auto it = src.find(name);
        return it != src.end();
    }

   private:
    // -> name, type
    std::unordered_map<std::string, T> src;
};

namespace semantic {

enum Type { INT, CHAR, VOID };
enum Group { VARIABLE, FUNCTION };

struct Var {
    Var() = default;
    Var(Type type, Group group, bool is_const = false)
        : type(type), group(group), is_const(is_const) {}
    Type  type;   // type of variable
    Group group;  // just indentifier of the class, instead of static_cast or
                  // typeid
    bool  is_const = false;
};

struct Func : public Var {
    // @type - here its a returning value of function
    // @group - same
    Func() = default;
    Func(Type type, Group group, const std::vector<Type> pars)
        : Var(type, group), pars(pars) {}
    std::vector<Type> pars;  // parameters amount and their types
};

struct Murrspace {
    SymbolTable<semantic::Func> src;
};

}  // namespace semantic
