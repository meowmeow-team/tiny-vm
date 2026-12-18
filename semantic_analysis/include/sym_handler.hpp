#pragma once

#include "symbol_table.hpp"

// local/global states only obviously lol
struct SymHandler {
    void push_vr(const std::string& name, const std::string& type,
                 bool is_const = false) {
        vrs.push(name,
                 {convert_type(type), semantic::Group::VARIABLE, is_const});
    }

    void push_fn(const std::string& name, const std::string& type) {
        fncs.push(name, {convert_type(type), semantic::Group::FUNCTION, {}});
    }

    void push_par(const std::string& name, const std::string& type) {
        auto& func = fncs.get(name);
        func.pars.push_back(convert_type(type));
    }

    void push_ms(const std::string& name) { mss.push(name, {}); }

    void push_fn_ms(const std::string& ms_name, const std::string& fn_name,
                    const std::string& type) {
        auto& ms = mss.get_raw(ms_name);
        ms.src.push(fn_name,
                    {convert_type(type), semantic::Group::FUNCTION, {}});
    }

    void push_par_ms(const std::string& ms_name, const std::string& fn_name,
                     const std::string& type) {
        auto& ms = mss.get_raw(ms_name);
        auto& func = ms.src.get(fn_name);
        func.pars.push_back(convert_type(type));
    }

    SymbolTable<semantic::Var>       vrs;
    SymbolTable<semantic::Func>      fncs;
    SymbolTable<semantic::Murrspace> mss;
    bool                             is_global = false;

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
