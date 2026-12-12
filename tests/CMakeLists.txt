add_executable(unit_tests
    test_main.cpp
    test_core.cpp
    test_lexer.cpp
    test_parser.cpp
    test_parser_randomized_incremental.cpp
    test_parser_control_flow.cpp
    test_codegen_randomized.cpp
    test_vm_and_returns_randomized.cpp
    test_semantic_analysis.cpp
    test_semantic_randomized.cpp
    test_optimizer_randomized.cpp
    test_verifier_randomized.cpp
    test_asm_disasm_randomized.cpp
    test_polish_features.cpp
)

target_include_directories(unit_tests PRIVATE 
    ${CMAKE_SOURCE_DIR}/core
    ${CMAKE_SOURCE_DIR}/lexer/include
    ${CMAKE_SOURCE_DIR}/parser/include
    ${CMAKE_SOURCE_DIR}/semantic_analysis/include
    ${CMAKE_SOURCE_DIR}/codegen/include
    ${CMAKE_SOURCE_DIR}/asm/include
    ${CMAKE_SOURCE_DIR}/verifier/include
    ${CMAKE_SOURCE_DIR}/vm/include
)

target_link_libraries(unit_tests PRIVATE 
    Catch2::Catch2WithMain
    lexer
    parser
    optimizer
    semantic_analysis
    virtual-machine
    verifier
    assembler
    codegen-module
    core
)

include(Catch)
catch_discover_tests(unit_tests)