#pragma once
// glTF loads on the job system (plan F7 Task 7): loadGltf (reading, parsing, decoding, tangents) on a worker, the result
// back to the owner thread. No GPU and no cvar access: the caller passes the LoadOptions (loadOptionsFromCVars on its own
// thread). One owner thread calls every function.
#include "asset/GltfLoader.h"
#include "core/JobSystem.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <vector>

namespace eng::asset {

struct LoadedAsset {
    ModelData model;
    std::vector<Diagnostic> diagnostics;
};

// Error{2, what}; when there is no memory for the text: "out of memory", which fits into the string object.
Error loadFailure(const char* what) noexcept;

class AsyncLoader {
public:
    explicit AsyncLoader(jobs::JobSystem& jobs); // `jobs` must outlive the loader
    ~AsyncLoader();                              // cancels every load; does not wait for the running ones
    AsyncLoader(const AsyncLoader&) = delete;
    AsyncLoader& operator=(const AsyncLoader&) = delete;

    // Returns a ticket (never 0). `options.cancel` is replaced by the load's own token.
    // `then` runs on the worker after a load that succeeded and was not cancelled, before its result can be returned; what it
    // writes is visible to the owner thread after poll() or wait() returned that result. An exception fails the load.
    uint64_t start(const std::filesystem::path& path, const LoadOptions& options,
                   std::function<void(const ModelData&)> then = {});
    void cancel(uint64_t ticket); // its result is never returned; an unknown ticket is ignored
    struct Done {
        uint64_t ticket = 0;
        Result<LoadedAsset> result;
    };
    // Every finished load that was not cancelled, in the order of start(); each is returned once.
    // The warnings of a load that failed are logged by the worker: the Error has no room for them.
    std::vector<Done> poll();
    // Blocks until the load is finished and returns it (poll() does not return it again). Error{2} for a ticket that is
    // unknown, cancelled or already returned, and for a load whose job the job system dropped when it stopped.
    Result<LoadedAsset> wait(uint64_t ticket);

private:
    struct Shared;
    jobs::JobSystem& jobs_;
    std::shared_ptr<Shared> shared_; // the jobs hold it too: the loader may go first
    uint64_t next_ = 1;
};

} // namespace eng::asset
