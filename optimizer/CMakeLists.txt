add_library(optimizer STATIC
    src/ast_visitor.cpp
    src/constant_evaluator.cpp
    src/constant_folding.cpp
    src/dead_code_elimination.cpp
)

target_include_directories(optimizer PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(optimizer PUBLIC
    parser
)

target_compile_features(optimizer PUBLIC cxx_std_23)
