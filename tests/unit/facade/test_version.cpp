// The version of the library (plan F7 Task 9): versionString() (compiled into the library), the macros of Version.h and the
// version of the CMake project are the same.
#include <engine/Version.h>

#include <cstdio>
#include <string>

int main() {
    const std::string header = std::to_string(ENG_VERSION_MAJOR) + "." + std::to_string(ENG_VERSION_MINOR) + "." +
                               std::to_string(ENG_VERSION_PATCH);
    const std::string library(eng::versionString());
    std::printf("library %s, header %s, CMake project %s\n", library.c_str(), header.c_str(), ENG_TEST_PROJECT_VERSION);
    return library == header && header == ENG_TEST_PROJECT_VERSION ? 0 : 1;
}
