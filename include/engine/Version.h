#pragma once
// The version of the library's public headers (plan F7 Task 9, spec K-D). Semantic versioning of the source interface, the
// headers of include/engine: a host that compiles against x.y compiles against every later x.z.
//   MAJOR  a declaration was removed or changed;
//   MINOR  declarations were only added: functions, new struct members (appended), new enumerators;
//   PATCH  no declaration differs.
// So a host must handle unknown enumerators (a `default:` in a switch). The binary interface is not covered: the library is
// static, a host is rebuilt with it and with the same toolchain. docs/facade-changelog.md (CHANGELOG.md in an installed
// package) lists the changes of every version, scripts/facade_api.py enforces the rule.
#include <string_view>

#define ENG_VERSION_MAJOR 1
#define ENG_VERSION_MINOR 0
#define ENG_VERSION_PATCH 0

namespace eng {

// "<major>.<minor>.<patch>" of the linked library, from its own build: compare it with the macros to find a library that
// does not belong to the headers. Any thread.
std::string_view versionString();

} // namespace eng
