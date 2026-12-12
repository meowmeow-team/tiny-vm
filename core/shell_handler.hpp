#pragma once

#include <string>

struct ShellHandler {
    ShellHandler();

    std::string file_path;
    bool        is_debug;
    bool        enable_opt;
    bool        verify_only;
    bool        disasm;
    bool        disasm_pc;
    bool        trace_exec;

    void handle_tag(const std::string& arg);
    void handle_path(const std::string& arg);

    void send_help_desu();
};
