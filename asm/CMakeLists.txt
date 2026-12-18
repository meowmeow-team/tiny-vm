add_library(assembler STATIC
    src/assembler.cpp
    src/disassembler.cpp
)

target_include_directories(assembler PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(assembler PUBLIC
    codegen-module
    core
)

target_compile_features(assembler PUBLIC cxx_std_23)
