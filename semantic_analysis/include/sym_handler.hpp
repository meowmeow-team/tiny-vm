#pragma once

#include "symbol_table.hpp"

// local/global states only obviously lol
struct SymHandler {
    SymbolTable<semantic::Var>  vrs;
    SymbolTable<semantic::Func> fncs;
};
