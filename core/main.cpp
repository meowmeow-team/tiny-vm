#include <iostream>

#include "../codegen/include/codegen.hpp"
#include "../lexer/include/lexer.hpp"
#include "../parser/include/parser.hpp"
#include "../semantic_analysis/include/analyzer.hpp"
#include "../vm/include/vm.hpp"
#include "logger.hpp"
#include "source_manager.hpp"
#include "../optimizer/include/constant_folding.hpp"

int main(int argc, char* argv[]) {
    // const char* path = getenv("HOME");
    // std::string fr = std::string(path) + "/tiny-vm/code.meow";
    bool enable_opt = true;
    std::string fr = "code.meow";
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--no-opt") enable_opt = false;
        else fr = argv[i];
    }

    Logger log;
    log.enable_log_shell();

    Lexer lexer;
    auto  vec = lexer.load_file(fr);
    std::cout << "tokens size: " << vec.size() << std::endl;
    std::cout << "tokens: " << std::endl;
    for (const auto& t : vec) {
        std::cout << t << std::endl;
    }

    SourceManager src(vec);

    Parser parser(src, log);
    auto   ast = parser.parse_unit("code_example");
    ast.print(&ast);

    Analyzer analyzer(src);
    analyzer.process_unit(&ast);
    if (enable_opt) {
        ConstantFoldingPass optimizer(src);
        optimizer.run(ast);
        std::cout << "folded nodes: " << optimizer.get_folded_count() << "\n";
    }

    CodeGen codegen(src, &analyzer.get_var_usage());
    auto    chunk = codegen.gen(&ast);
    std::cout << chunk << std::endl;

    VM vm;
    vm.load(std::move(chunk));
    vm.enable_logging(&std::cout);

    vm.run();

    return 0;
}
