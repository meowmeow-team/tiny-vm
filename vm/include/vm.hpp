#pragma once

#include <istream>
#include <sstream>
#include <stack>

#include "../../codegen/include/chunk.hpp"
#include "frame.hpp"

#define ENTRY_POINT "meow"

class VM {
   public:
    VM();
    VM(Chunk chunk);

    void load(Chunk chunk);
    void enable_logging(std::ostream* out);
    void disable_logging() noexcept;
    void set_input(std::istream* in);

    void run();  // executing chunk

   private:
    std::ostream* out;
    std::istream* in;

    Chunk chunk;

    size_t            func_nesting;  // 0 -> global scope
                                     // 1 -> main
                                     // 2...inf -> another funcs
    std::stack<Frame> fm_stack;
    Frame*            cur_fm;

    std::any ret_value;

   private:
    /*
     * pipeline idea:
     * > vm starts;
     * > 1. @crawling() -> vm scans through all instruction trying to find entry
     *                  point and skipping all funcs defs and global variables
     *                  defs;
     *                  when the vm finds entry point, it goes to @execute()
     *                  func and makes func_nestring = 1;
     * > 2. @execute() -> vm starts to execute entry point, goes through
     *                  instruction vector and executes all intructions
     *                  when the vm meets function calling, it goes into it,
     *                  making func_nesting++;
     *                  executing works until the vm meets RET in the @main func
     *                  or byte code bounds;
     * > 3. @out_exit_code() -> getting the value of @return operation in the
     *                  entry point, outputs it if logging is enabled
     * > vm sayonara;
     */
    void crawling();
    void execute();  // returning return instruction idx
    void out_exit_code();

    int handle_input();

    template <typename... targs>
    void log(const targs&... args) noexcept {
        if (out) {
            std::ostringstream ss;
            (ss << ... << args);

            static const char* next = "\n";
            *out << ss.str() << next;
        }
    }
};
