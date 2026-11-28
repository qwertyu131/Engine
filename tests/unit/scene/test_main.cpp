// scene_unit_tests (plan F4 Task 2): doctest main. Extra option --write-guard=<file>: test_anim_guard.cpp writes the
// current instantiate hashes there instead of comparing them (used once, with the F3 code, for anim_guard_f3.json).
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <cstring>
#include <string>
#include <vector>

namespace eng::scene::test {
extern std::string g_writeGuard;
}

int main(int argc, char** argv) {
    std::vector<char*> args;
    for (int i = 0; i < argc; ++i) {
        if (std::strncmp(argv[i], "--write-guard=", 14) == 0) {
            eng::scene::test::g_writeGuard = argv[i] + 14;
        } else {
            args.push_back(argv[i]);
        }
    }
    doctest::Context ctx(static_cast<int>(args.size()), args.data());
    return ctx.run();
}
