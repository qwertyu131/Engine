#pragma once
// The answer of the bodies that a later task of plan F17 fills. Deleted with its last use.
#include <engine/Result.h>

#include <format>

namespace eng::audio {

inline std::unexpected<Error> notBuilt(int task) {
    return std::unexpected(Error{3, std::format("audio: not built yet (F17 Task {})", task)});
}

} // namespace eng::audio
