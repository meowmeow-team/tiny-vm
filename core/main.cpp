#include <iostream>

#include "../asm/include/assembler.hpp"
#include "../asm/include/disassembler.hpp"
#include "../codegen/include/codegen.hpp"
#include "../lexer/include/lexer.hpp"
#include "../optimizer/include/constant_folding.hpp"
#include "../optimizer/include/dead_code_elimination.hpp"
#include "../parser/include/parser.hpp"
#include "../semantic_analysis/include/analyzer.hpp"
#include "../verifier/include/verifier.hpp"
#include "../vm/include/vm.hpp"
#include "logger.hpp"
#include "shell_handler.hpp"
#include "source_manager.hpp"

int main(int argc, char* argv[]) {
    if (argc < 2) throw vm::shell_error("not enough args, usage: meowc --help");
    if (std::string(argv[1]) != "meowc")
        throw vm::shell_error("wrong first arg, usage: meowc --help");

    ShellHandler shell;
    for (int i = 2; i < argc; i++) {
        std::string arg(argv[i]);

        if (!arg.empty() && arg[0] == '-') {
            shell.handle_tag(arg);
        } else {
            shell.handle_path(arg);
        }
    }

    if (shell.file_path.empty())
        throw vm::shell_error("usage: meowc --tag <file_path>");

    Chunk chunk;
    if (shell.file_path.ends_with(".masm")) {
        chunk = assembler::Assembler::assemble_file(shell.file_path);
    } else {
        Logger log;
        if (shell.is_debug) {
            log.enable_log_shell();
        }

        Lexer lexer;
        auto  vec = lexer.load_file(shell.file_path);

        if (shell.is_debug) {
            std::cout << "tokens size: " << vec.size() << std::endl;
            std::cout << "tokens: " << std::endl;
            for (const auto& t : vec) {
                std::cout << t << std::endl;
            }
        }

        SourceManager src(vec);

        Parser parser(src, log);
        auto   ast = parser.parse_unit("code_example");
        if (shell.is_debug) ast.print(&ast);

        Analyzer analyzer(src);
        analyzer.process_unit(&ast);
        if (shell.enable_opt) {
            ConstantFoldingPass optimizer(src);
            optimizer.run(ast);
            DeadCodeEliminationPass dce(src);
            dce.run(ast);
            if (shell.is_debug) {
                std::cout << "folded nodes: " << optimizer.get_folded_count()
                          << ", eliminated dead nodes: "
                          << dce.get_eliminated_count() << "\n";
            }
        }

        CodeGen codegen(src, &analyzer.get_var_usage());
        chunk = codegen.gen(&ast);
    }

    if (shell.disasm) {
        assembler::DisasmOptions dopts{};
        dopts.show_pc = shell.disasm_pc;
        std::cout << assembler::Disassembler::disassemble(chunk, dopts);
        return 0;
    }

    if (shell.is_debug) std::cout << chunk << std::endl;

    if (shell.verify_only || shell.is_debug) {
        const auto report = verifier::BytecodeVerifier::verify(chunk);
        if (shell.verify_only || !report.ok() || shell.is_debug) {
            std::cout << report;
        }
        if (shell.verify_only) {
            return report.ok() ? 0 : 1;
        }
    }

    VM vm;
    vm.load(std::move(chunk));
    if (shell.is_debug || shell.trace_exec) vm.enable_logging(&std::cout);

    vm.run();

    return 0;
}
