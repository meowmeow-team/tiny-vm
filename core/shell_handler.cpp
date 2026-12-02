#include "shell_handler.hpp"

#include <filesystem>
#include <iostream>

#include "exception.hpp"

ShellHandler::ShellHandler() : file_path(""), is_debug(false) {}

void ShellHandler::handle_tag(const std::string& arg) {
    if (arg.size() < 3 || arg[1] != '-')
        throw vm::shell_error("wrong tag syntax, usage: meowc --tag file_path");

    std::cout << "arg: " << arg << std::endl;
    std::string fi = arg.substr(2, arg.size());
    std::cout << "fi: " << fi << std::endl;
    if (fi == "help") {
        send_help_desu();
    } else if (fi == "debug_on") {
        is_debug = true;
    } else {
        throw vm::shell_error("unknown tag");
    }
}

void ShellHandler::handle_path(const std::string& arg) {
    if (arg.empty()) throw vm::shell_error("path is empty");

    if (arg[0] == '~') {
        file_path = arg;
    } else {
        std::filesystem::path raw = std::filesystem::current_path();
        file_path = raw.string() + "/" + arg;
    }
}

void ShellHandler::send_help_desu() {
    std::cout << "usage: meowc --tag <file_path> " << std::endl;
    std::cout << "tags: " << std::endl;
    std::cout << " --help -> send this message" << std::endl;
    std::cout << " --debug_on -> enable debug loggin into the shell"
              << std::endl;
}
