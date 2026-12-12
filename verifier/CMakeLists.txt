add_library(verifier STATIC
    src/verifier.cpp
)

target_include_directories(verifier PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(verifier PUBLIC
    codegen-module
    core
)

target_compile_features(verifier PUBLIC cxx_std_23)
