#include "shell_handler.hpp"

#include <filesystem>
#include <iostream>

#include "exception.hpp"

ShellHandler::ShellHandler()
    : file_path(""),
      is_debug(false),
      enable_opt(true),
      verify_only(false),
      disasm(false),
      disasm_pc(false),
      trace_exec(false) {}

void ShellHandler::handle_tag(const std::string& arg) {
    if (arg.size() < 3 || arg[1] != '-')
        throw vm::shell_error("wrong tag syntax, usage: meowc --tag file_path");

    std::string fi = arg.substr(2, arg.size());
    if (fi == "help") {
        send_help_desu();
    } else if (fi == "debug_on") {
        is_debug = true;
    } else if (fi == "opt_off") {
        enable_opt = false;
    } else if (fi == "verify_only") {
        verify_only = true;
    } else if (fi == "disasm") {
        disasm = true;
    } else if (fi == "disasm_pc") {
        disasm = true;
        disasm_pc = true;
    } else if (fi == "trace") {
        trace_exec = true;
    } else {
        throw vm::shell_error("unknown tag");
    }
}

void ShellHandler::handle_path(const std::string& arg) {
    if (arg.empty()) throw vm::shell_error("path is empty");

    std::filesystem::path path(arg);

    if (arg[0] == '~') {
        const char* home = getenv("HOME");
        path = std::filesystem::path(home) / arg.substr(1);
    }

    if (path.is_relative()) path = std::filesystem::current_path() / path;

    file_path = path.lexically_normal().string();
}

void ShellHandler::send_help_desu() {
    std::cout << "usage: meowc --tag <file_path> " << std::endl;
    std::cout << "tags: " << std::endl;
    std::cout << " --help -> send this message" << std::endl;
    std::cout << " --debug_on -> enable debug loggin into the shell"
              << std::endl;
    std::cout << " --opt_off -> disable meowc optimizations" << std::endl;
    std::cout << " --verify_only -> run static bytecode verifier without executing VM"
              << std::endl;
    std::cout << " --disasm -> print .masm disassembly without executing VM"
              << std::endl;
    std::cout << " --disasm_pc -> print .masm disassembly with PC comments"
              << std::endl;
    std::cout << " --trace -> trace VM instruction execution without AST/token dump"
              << std::endl;
}
