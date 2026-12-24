#pragma once
// The error / result type of every function that can fail. eng::rhi::Error and eng::rhi::Result name the same types.
//
// exitCode, meant as the exit code of a program that stops on the error: 2 = usage / IO / malformed input, 3 = backend not
// available, 4 = validation error, 5 = device lost / GPU error (0 = success, never in an Error).
//
// Needs C++23 (<expected>).
#include <expected>
#include <string>

namespace eng {

struct Error {
    int exitCode = 2;
    std::string message;
};

template <class T>
using Result = std::expected<T, Error>;

} // namespace eng
