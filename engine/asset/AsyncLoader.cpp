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

    void store(uint64_t ticket, Result<LoadedAsset> result) { // the first result of a slot stays
        {
            std::lock_guard lock(mutex);
            const auto it = slots.find(ticket);
            if (it == slots.end() || it->second.result) { // cancelled, or the loader is gone; or stored before
                return;
            }
            it->second.result = std::move(result);
        }
        finished.notify_all();
    }
};

namespace {

// Owned by a load's job: a job that goes without a result (dropped by the job system, or never run) still ends the load,
// because wait() would block forever.
template <class Shared>
struct EndOfJob {
    std::shared_ptr<Shared> shared;
    uint64_t ticket;
    EndOfJob(std::shared_ptr<Shared> s, uint64_t t) : shared(std::move(s)), ticket(t) {}
    ~EndOfJob() { shared->store(ticket, std::unexpected(Error{2, "load cancelled"})); }
    EndOfJob(const EndOfJob&) = delete;
    EndOfJob& operator=(const EndOfJob&) = delete;
};

} // namespace

Error loadFailure(const char* what) noexcept {
    try {
        return Error{2, what};
    } catch (...) {
        return Error{2, "out of memory"};
    }
}

AsyncLoader::AsyncLoader(jobs::JobSystem& jobs) : jobs_(jobs), shared_(std::make_shared<Shared>()) {}

AsyncLoader::~AsyncLoader() {
    std::map<uint64_t, Shared::Slot> dropped; // results are freed after the lock is released
    std::lock_guard lock(shared_->mutex);
    dropped.swap(shared_->slots);
    for (auto& [ticket, slot] : dropped) {
        slot.token.cancel();
    }
}

uint64_t AsyncLoader::start(const std::filesystem::path& path, const LoadOptions& options,
                            std::function<void(const ModelData&)> then) {
    const uint64_t ticket = next_++;
    {
        std::lock_guard lock(shared_->mutex);
        shared_->slots[ticket]; // before submit(): the job finds its slot
    }
    // Without the lock: a stopping job system destroys the job here, which stores its result (EndOfJob).
    const jobs::CancelToken token = jobs_.submit([end = std::make_shared<EndOfJob<Shared>>(shared_, ticket), path,
                                                  options, then = std::move(then)](const jobs::CancelToken& cancel) {
        Result<LoadedAsset> result;
        try {
            LoadOptions o = options;
            o.cancel = &cancel;
            LoadedAsset loaded;
            auto model = loadGltf(path, o, &loaded.diagnostics);
            if (model) {
                loaded.model = std::move(*model);
                if (then && !cancel.cancelled()) {
                    then(loaded.model);
                }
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
            result = std::unexpected(loadFailure(e.what()));
        } catch (...) {
            result = std::unexpected(loadFailure("load failed: unknown exception"));
        }
        end->shared->store(end->ticket, std::move(result));
    });
    std::lock_guard lock(shared_->mutex);
    shared_->slots.at(ticket).token = token; // still there: only this thread erases slots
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
    while (!it->second.result) { // inline jobs run here, one at a time; with worker threads pump() returns 0
        lock.unlock();
        const size_t ran = jobs_.pump(0.0);
        lock.lock();
        if (ran == 0) {
            break;
        }
    }
    shared_->finished.wait(lock, [&] { return it->second.result.has_value(); }); // only this thread erases slots
    Result<LoadedAsset> result = std::move(*it->second.result);
    shared_->slots.erase(it);
    return result;
}

} // namespace eng::asset
