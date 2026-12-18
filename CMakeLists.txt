cmake_minimum_required(VERSION 3.20)
project(tiny-vm VERSION 0.4.5 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_program(COMPILER_CACHE NAMES ccache sccache)
if(COMPILER_CACHE)
    set(CMAKE_CXX_COMPILER_LAUNCHER "${COMPILER_CACHE}")
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    include(CheckLinkerFlag)
    foreach(linker IN ITEMS mold lld)
        check_linker_flag(CXX "-fuse-ld=${linker}" HAVE_LINKER_FLAG_${linker})
        if(HAVE_LINKER_FLAG_${linker})
            add_link_options("-fuse-ld=${linker}")
            break()
        endif()
    endforeach()
endif()

option(ENABLE_UNITY_BUILD "Combine translation units for faster clean builds" OFF)
if(ENABLE_UNITY_BUILD)
    set(CMAKE_UNITY_BUILD ON)
endif()

add_library(core STATIC
    core/logger.cpp
    core/exception.cpp
    core/source_manager.cpp
    core/shell_handler.cpp
    core/msl.cpp
)
target_include_directories(core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_compile_features(core PUBLIC cxx_std_23)

add_subdirectory(lexer)
add_subdirectory(parser)
add_subdirectory(semantic_analysis)
add_subdirectory(optimizer)
add_subdirectory(codegen)
add_subdirectory(asm)
add_subdirectory(verifier)
add_subdirectory(vm)

set(COMMON_PCH
    <cstdint>
    <iostream>
    <memory>
    <optional>
    <sstream>
    <string>
    <string_view>
    <unordered_map>
    <vector>
)
foreach(target IN ITEMS core lexer parser semantic_analysis optimizer codegen-module assembler verifier virtual-machine)
    target_precompile_headers(${target} PRIVATE ${COMMON_PCH})
endforeach()

add_executable(tiny-vm core/main.cpp)
target_link_libraries(tiny-vm PRIVATE
    lexer
    parser
    semantic_analysis
    optimizer
    virtual-machine
    verifier
    assembler
    codegen-module
    core
)


add_custom_command(
    TARGET tiny-vm POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/code.meow"
        "$<TARGET_FILE_DIR:tiny-vm>/code.meow"
)

if(BUILD_TESTING)
    include(CTest)
    enable_testing()

    find_package(Catch2 3 QUIET)
    if(NOT Catch2_FOUND)
        include(FetchContent)
        FetchContent_Declare(
            Catch2
            GIT_REPOSITORY https://github.com/catchorg/Catch2.git
            GIT_TAG        v3.5.2
            GIT_SHALLOW    TRUE
            SYSTEM
        )
        FetchContent_MakeAvailable(Catch2)
    endif()

    add_subdirectory(tests)
endif()
