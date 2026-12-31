// pathsFromUriList (plan F12 Task 5): the files of a drop, text/uri-list as in RFC 2483 and RFC 8089.
#include "platform/linux/XkbKeys.h"

#include <doctest/doctest.h>

#include <unistd.h>

#include <string>
#include <vector>

using eng::platform::pathsFromUriList;
using Paths = std::vector<std::string>;

TEST_SUITE("platform.uri_list") {

TEST_CASE("local files, percent-decoded; comments and other schemes are left out") {
    CHECK(pathsFromUriList("file:///tmp/a%20b.glb\r\n#c\r\nhttp://x/y\r\n") == Paths{"/tmp/a b.glb"});
    CHECK(pathsFromUriList("file:///1\r\nfile:///2\r\n") == Paths{"/1", "/2"});
    CHECK(pathsFromUriList("file:///%C3%A7%C4%B1kt%C4%B1.gltf") == Paths{"/\xC3\xA7\xC4\xB1kt\xC4\xB1.gltf"}); // UTF-8
    CHECK(pathsFromUriList("file:///a%2fb%2FC%7e") == Paths{"/a/b/C~"});
}

TEST_CASE("line ends: CRLF, LF, none, a NUL at the end of the list") {
    CHECK(pathsFromUriList("file:///1\nfile:///2") == Paths{"/1", "/2"});
    CHECK(pathsFromUriList(std::string_view("file:///1\r\n\0", 12)) == Paths{"/1"});
    CHECK(pathsFromUriList("\r\n\r\nfile:///1\r\n\r\n") == Paths{"/1"});
    CHECK(pathsFromUriList("").empty());
}

TEST_CASE("the host must be this machine") {
    CHECK(pathsFromUriList("file://localhost/tmp/x") == Paths{"/tmp/x"});
    CHECK(pathsFromUriList("file://another-host.example/tmp/x").empty());
    char name[256] = {};
    REQUIRE(gethostname(name, sizeof(name) - 1) == 0);
    CHECK(pathsFromUriList("file://" + std::string(name) + "/tmp/x") == Paths{"/tmp/x"});
}

TEST_CASE("a malformed line is left out, the others stay") {
    CHECK(pathsFromUriList("file:///a%\r\nfile:///a%2\r\nfile:///a%zz\r\nfile:///a%00b\r\nfile://\r\nfile:///ok\r\n") == Paths{"/ok"});
}

} // TEST_SUITE
