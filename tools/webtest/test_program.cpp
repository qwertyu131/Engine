// The trivial program of the browser harness tests (plan F10 Task 12a, test_run.mjs): one case per way to end.
#include <emscripten/emscripten.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace {

void trapHere() { __builtin_trap(); }
void (*volatile trapCase)() = trapHere; // keeps the function: the linker inlines a direct call, noinline or not

// First run in a profile: "cookie: none". Cookies do not depend on the port, so a profile that is used again shows them.
void cookie() {
    EM_ASM({
        out('cookie: ' + (document.cookie || 'none'));
        document.cookie = 'eng=used; max-age=86400';
    });
}

int copyFile(const char* from, const char* to) {
    std::ifstream in(from, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "cannot read %s\n", from);
        return 2;
    }
    std::stringstream data;
    data << in.rdbuf();
    std::filesystem::create_directories(std::filesystem::path(to).parent_path());
    std::ofstream(to, std::ios::binary) << data.str();
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    emscripten_sleep(1); // every case suspends once: the harness has to wait for the promise (JSPI)
    const std::string_view mode = argc > 1 ? argv[1] : "";
    if (mode == "exit") {
        for (int i = 3; i < argc; ++i) {
            std::printf("argument: %s\n", argv[i]);
        }
        std::fprintf(stderr, "to stderr\n");
        std::printf("no newline at the end");
        std::exit(std::atoi(argv[2]));
    }
    if (mode == "lines") {
        for (int i = 0; i < 500; ++i) {
            std::printf("line %d\n", i);
        }
        return 0;
    }
    if (mode == "trap") {
        std::printf("before the trap\n");
        trapCase();
    }
    if (mode == "throw") {
        throw std::runtime_error("nobody catches this");
    }
    if (mode == "callback") { // an error outside of main: the program itself ends with 0
        EM_ASM({ Promise.reject(new Error('lost in a callback')); });
        emscripten_sleep(1);
        return 0;
    }
    if (mode == "hang") {
        std::printf("before the hang\n");
        for (volatile int i = 0;; i = i + 1) {
        }
    }
    if (mode == "cookie") {
        cookie();
        return 0;
    }
    if (mode == "copy" && argc == 4) {
        return copyFile(argv[2], argv[3]);
    }
    std::fprintf(stderr, "unknown case\n");
    return 2;
}
