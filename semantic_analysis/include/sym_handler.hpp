#pragma once

#include "symbol_table.hpp"

// local/global states only obviously lol
struct SymHandler {
    void push_vr(const std::string& name, const std::string& type) {
        vrs.push(name, {convert_type(type), semantic::Group::VARIABLE});
    }

    void push_fn(const std::string& name, const std::string& type) {
        fncs.push(name, {convert_type(type), semantic::Group::FUNCTION});
    }

    void push_par(const std::string& name, const std::string& type) {
        auto& func = fncs.get(name);
        func.pars.push_back(convert_type(type));
    }

    SymbolTable<semantic::Var>  vrs;
    SymbolTable<semantic::Func> fncs;
    bool                        is_global = false;

    static semantic::Type convert_type(const std::string& type) {
        if (type == "int") {
            return semantic::Type::INT;
        } else if (type == "char") {
            return semantic::Type::CHAR;
        } else if (type == "void") {
            return semantic::Type::VOID;
        } else {
            throw vm::semantic_error("failed to get type of somethign");
        }
    }
};
