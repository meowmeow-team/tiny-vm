#include <iostream>

#include "../codegen/include/codegen.hpp"
#include "../lexer/include/lexer.hpp"
#include "../optimizer/include/constant_folding.hpp"
#include "../parser/include/parser.hpp"
#include "../semantic_analysis/include/analyzer.hpp"
#include "../vm/include/vm.hpp"
#include "logger.hpp"
#include "shell_handler.hpp"
#include "source_manager.hpp"

int main(int argc, char* argv[]) {
    if (argc < 2) throw vm::shell_error("not enough args, usage: meowc --help");
    if (std::string(argv[1]) != "meowc")
        throw vm::shell_error("wrong first arg, usage: meowc --help");

    ShellHandler shell;
    for (size_t i = 0; i < argc; i++) {
        std::string arg(argv[i]);

        if (arg[0] == '-') {
            shell.handle_tag(arg);
        } else {
            shell.handle_path(arg);
        }
    }

    std::cout << 1 << std::endl;
    if (shell.file_path.empty())
        throw vm::shell_error("usage: meowc --tag <file_path>");

    Logger log;
    if (shell.is_debug) {
        log.enable_log_shell();
    }

    std::cout << 2 << std::endl;

    Lexer lexer;
    auto  vec = lexer.load_file(shell.file_path);

    if (shell.is_debug) {
        std::cout << "tokens size: " << vec.size() << std::endl;
        std::cout << "tokens: " << std::endl;
        for (const auto& t : vec) {
            std::cout << t << std::endl;
        }
    }

    std::cout << 3 << std::endl;

    SourceManager src(vec);

    Parser parser(src, log);
    auto   ast = parser.parse_unit("code_example");
    if (shell.is_debug) ast.print(&ast);

    std::cout << 4 << std::endl;

    Analyzer analyzer(src);
    analyzer.process_unit(&ast);
    if (shell.enable_opt) {
        ConstantFoldingPass optimizer(src);
        optimizer.run(ast);
        std::cout << "folded nodes: " << optimizer.get_folded_count() << "\n";
    }

    std::cout << 5 << std::endl;

    CodeGen codegen(src, &analyzer.get_var_usage());
    auto    chunk = codegen.gen(&ast);
    if (shell.is_debug) std::cout << chunk << std::endl;

    std::cout << 6 << std::endl;

    VM vm;
    vm.load(std::move(chunk));
    if (shell.is_debug) vm.enable_logging(&std::cout);

    vm.run();

    return 0;
}
