#include "asset/AsyncLoader.h"

#include "core/Log.h"

#include <condition_variable>
#include <format>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

namespace eng::asset {

struct AsyncLoader::Shared {
    struct Slot {
        jobs::CancelToken token;
        std::optional<Result<LoadedAsset>> result; // empty while the load runs
    };
    std::mutex mutex;
    std::condition_variable finished;
    std::map<uint64_t, Slot> slots; // started, not cancelled, not returned; made in start(), so storing a result allocates nothing
};

AsyncLoader::AsyncLoader(jobs::JobSystem& jobs) : jobs_(jobs), shared_(std::make_shared<Shared>()) {}

AsyncLoader::~AsyncLoader() {
    std::map<uint64_t, Shared::Slot> dropped; // results are freed after the lock is released
    std::lock_guard lock(shared_->mutex);
    dropped.swap(shared_->slots);
    for (auto& [ticket, slot] : dropped) {
        slot.token.cancel();
    }
}

uint64_t AsyncLoader::start(const std::filesystem::path& path, const LoadOptions& options) {
    const uint64_t ticket = next_++;
    std::lock_guard lock(shared_->mutex); // held over submit: the job finds its slot
    Shared::Slot& slot = shared_->slots[ticket];
    slot.token = jobs_.submit([shared = shared_, ticket, path, options](const jobs::CancelToken& cancel) {
        Result<LoadedAsset> result;
        try {
            LoadOptions o = options;
            o.cancel = &cancel;
            LoadedAsset loaded;
            auto model = loadGltf(path, o, &loaded.diagnostics);
            if (model) {
                loaded.model = std::move(*model);
                result = std::move(loaded);
            } else {
                if (!cancel.cancelled()) {
                    for (const Diagnostic& d : loaded.diagnostics) {
                        if (d.level == Diagnostic::Warning) {
                            const std::u8string name = path.u8string();
                            ENG_LOG_WARN("{}: {}", std::string(name.begin(), name.end()), d.message);
                        }
                    }
                }
                result = std::unexpected(std::move(model.error()));
            }
        } catch (const std::exception& e) { // out of memory outside loadGltf: wait() must still end
            result = std::unexpected(Error{2, e.what()});
        } catch (...) {
            result = std::unexpected(Error{2, "load failed: unknown exception"});
        }
        {
            std::lock_guard storeLock(shared->mutex);
            const auto it = shared->slots.find(ticket);
            if (it == shared->slots.end()) {
                return; // cancelled, or the loader is gone
            }
            it->second.result = std::move(result);
        }
        shared->finished.notify_all();
    });
    if (slot.token.cancelled()) { // the job system is stopping: the job may never run, and wait() must still end
        slot.result = std::unexpected(Error{2, "load cancelled"});
    }
    return ticket;
}

void AsyncLoader::cancel(uint64_t ticket) {
    std::map<uint64_t, Shared::Slot>::node_type dropped; // freed after the lock is released
    std::lock_guard lock(shared_->mutex);
    dropped = shared_->slots.extract(ticket);
    if (dropped) {
        dropped.mapped().token.cancel();
    }
}

std::vector<AsyncLoader::Done> AsyncLoader::poll() {
    std::vector<Done> done;
    std::lock_guard lock(shared_->mutex);
    for (auto it = shared_->slots.begin(); it != shared_->slots.end();) {
        if (it->second.result) {
            done.push_back({it->first, std::move(*it->second.result)});
            it = shared_->slots.erase(it);
        } else {
            ++it;
        }
    }
    return done;
}

Result<LoadedAsset> AsyncLoader::wait(uint64_t ticket) {
    std::unique_lock lock(shared_->mutex);
    const auto it = shared_->slots.find(ticket);
    if (it == shared_->slots.end()) {
        return std::unexpected(Error{2, std::format("no asset load with ticket {}", ticket)});
    }
    shared_->finished.wait(lock, [&] { return it->second.result.has_value(); }); // only this thread erases slots
    Result<LoadedAsset> result = std::move(*it->second.result);
    shared_->slots.erase(it);
    return result;
}

} // namespace eng::asset
