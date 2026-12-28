// runProcess on Linux (posix_spawn). Process.cpp is the Windows one, ProcessCommon.cpp the shared part.
#include "Process.h"

#include <cerrno>
#include <system_error>

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace fs = std::filesystem;

namespace eng::sc {

namespace {

std::string errorText(const std::string& what, int error) {
    return what + " failed (" + std::generic_category().message(error) + ")";
}

// posix_spawn_file_actions_t of one child: stdout and stderr into `out`, then the working directory.
class FileActions {
public:
    FileActions(int out, const fs::path& cwd) {
        error_ = posix_spawn_file_actions_init(&actions_);
        if (error_ != 0) {
            return;
        }
        initialized_ = true;
        error_ = posix_spawn_file_actions_adddup2(&actions_, out, STDOUT_FILENO);
        if (error_ == 0) {
            error_ = posix_spawn_file_actions_adddup2(&actions_, out, STDERR_FILENO);
        }
        if (error_ == 0 && !cwd.empty()) {
            error_ = posix_spawn_file_actions_addchdir_np(&actions_, cwd.c_str());
        }
    }
    ~FileActions() {
        if (initialized_) {
            posix_spawn_file_actions_destroy(&actions_);
        }
    }
    FileActions(const FileActions&) = delete;
    FileActions& operator=(const FileActions&) = delete;
    int error() const { return error_; }
    const posix_spawn_file_actions_t* get() const { return &actions_; }

private:
    posix_spawn_file_actions_t actions_;
    int error_ = 0;
    bool initialized_ = false;
};

} // namespace

std::expected<ProcessResult, std::string> runProcess(const fs::path& exe, const std::vector<Arg>& args, const fs::path& cwd) {
    // Like CreateProcessW: a relative `exe` is relative to this process, not to `cwd`, and PATH is not searched.
    std::error_code ec;
    const fs::path program = fs::absolute(exe, ec);
    if (ec) {
        return std::unexpected("cannot resolve '" + toUtf8(exe) + "': " + ec.message());
    }
    std::string name = exe.native();
    std::vector<std::string> values;
    values.reserve(args.size());
    for (const Arg& a : args) {
        values.push_back(a.value);
    }
    std::vector<char*> argv{name.data()};
    for (std::string& v : values) {
        argv.push_back(v.data());
    }
    argv.push_back(nullptr);

    int fds[2];
    if (pipe2(fds, O_CLOEXEC) != 0) { // the child gets only the copies on 1 and 2
        return std::unexpected(errorText("pipe2", errno));
    }
    pid_t pid = -1;
    int error = 0;
    {
        const FileActions actions(fds[1], cwd);
        error = actions.error();
        if (error == 0) {
            error = posix_spawn(&pid, program.c_str(), actions.get(), nullptr, argv.data(), environ);
        }
    }
    close(fds[1]);
    if (error != 0) {
        close(fds[0]);
        return std::unexpected(errorText("posix_spawn", error) + " for '" + toUtf8(exe) + "'");
    }

    ProcessResult result;
    int readError = 0;
    char buf[4096];
    for (;;) {
        const ssize_t n = read(fds[0], buf, sizeof(buf));
        if (n > 0) {
            result.output.append(buf, static_cast<size_t>(n));
        } else if (n == 0) {
            break;
        } else if (errno != EINTR) {
            readError = errno;
            break;
        }
    }
    close(fds[0]);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            return std::unexpected(errorText("waitpid", errno) + " for '" + toUtf8(exe) + "'");
        }
    }
    if (readError != 0) {
        return std::unexpected(errorText("read", readError) + " for the output of '" + toUtf8(exe) + "'");
    }
    result.exitCode = WIFSIGNALED(status) ? 128 + WTERMSIG(status) : WEXITSTATUS(status);
    return result;
}

} // namespace eng::sc
