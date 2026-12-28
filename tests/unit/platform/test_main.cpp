// platform_unit_tests (plan F12 Tasks 5 and 6). `--needs-window-manager`: exit 77 (skipped) on a display without one.
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include "X11TestClient.h"

#include <cstdio>
#include <cstring>

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--needs-window-manager") == 0 && !eng::platform::test::X11TestClient().hasWindowManager()) {
            std::puts("SKIP: no window manager on this display (_NET_SUPPORTING_WM_CHECK)");
            return 77;
        }
    }
    return doctest::Context(argc, argv).run();
}
