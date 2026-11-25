// Best-effort application evidence with bounded existing-stdout fallback. GPL-3.0.
#pragma once
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __PROSPERO__
extern "C" int _openat(int, const char*, int, ...);
#endif

namespace liveshell_prepared {
class SourceTransitionTrace {
public:
    static constexpr unsigned slotBytes = 256, slots = 48;
    static constexpr unsigned stdoutSourceLimit = 96, stdoutSessionLimit = 384, stdoutExitReserve = 8;
    // The producer uses only this app-owned path. An explicit directory allows
    // isolated host tests; paths are never supplied by scene/request contents.
    explicit SourceTransitionTrace(const char* directory = "/data/LiveShell/video/.content/.gpu") noexcept {
        const int saved = errno;
        int dir = -1;
        fileReason_ = "invalid_directory"; fileError_ = EINVAL;
        if (directory && directory[0] == '/') {
            dir = open("/", O_RDONLY | O_DIRECTORY | O_NONBLOCK | O_NOFOLLOW);
            if (dir < 0) file_failure("root_open", errno);
            const char* part = directory + 1;
            while (dir >= 0 && *part) {
                const char* end = std::strchr(part, '/');
                const auto length = end ? std::size_t(end - part) : std::strlen(part);
                char name[256];
                if (!length || length >= sizeof(name)) {
                    file_failure("directory_component", EINVAL); close(dir); dir = -1; break;
                }
                std::memcpy(name, part, length); name[length] = 0;
                if (!std::strcmp(name, ".") || !std::strcmp(name, "..")) {
                    file_failure("directory_component", EINVAL); close(dir); dir = -1; break;
                }
                const int next = open_at(dir, name, O_RDONLY | O_DIRECTORY | O_NONBLOCK | O_NOFOLLOW);
                if (next < 0) file_failure("directory_open", errno);
                close(dir); dir = next;
                part = end ? end + 1 : part + length;
            }
        }
        if (dir >= 0) {
            fd_ = open_at(dir, "source-transition.log", O_WRONLY | O_CREAT | O_NONBLOCK | O_NOFOLLOW, 0600);
            if (fd_ < 0) file_failure("log_open", errno);
            close(dir);
            struct stat st{};
            if (fd_ >= 0) {
                if (fstat(fd_, &st)) { file_failure("log_stat", errno); disable(); }
                else if (!S_ISREG(st.st_mode) || st.st_nlink != 1) {
                    file_failure("log_type", EINVAL); disable();
                } else if (ftruncate(fd_, 0)) { file_failure("log_truncate", errno); disable(); }
                else { fileReason_ = "none"; fileError_ = 0; }
            }
        }
        if (fd_ < 0) prepare_stdout();
        errno = saved;
    }
    ~SourceTransitionTrace() noexcept { const int saved = errno; disable(); errno = saved; }
    SourceTransitionTrace(const SourceTransitionTrace&) = delete;
    SourceTransitionTrace& operator=(const SourceTransitionTrace&) = delete;
    bool available() const noexcept { return fd_ >= 0; }
    const char* mode() const noexcept { return fd_ >= 0 ? "file" : stdoutOkay_ ? "stdout" : "unavailable"; }
    const char* file_reason() const noexcept { return fileReason_; }
    int file_error() const noexcept { return fileError_; }
    void transition(std::uint64_t oldSource, std::uint64_t newSource, std::uint32_t sequence) noexcept {
        old_ = oldSource; source_ = newSource; sequence_ = sequence; frame_ = 0;
        event("switch");
    }
    // Only the first frame and sparse post-selection checkpoints touch disk.
    void begin_frame(std::uint32_t sequence) noexcept {
        sequence_ = sequence;
        if (frame_ < 1025) ++frame_;
        sample_ = frame_ <= 1024 && (frame_ & (frame_ - 1)) == 0;
    }
    void stage(const char* name) noexcept { if (sample_) event(name); }
    void event(const char* name, const char* reason = "none") noexcept {
        const int saved = errno;
        if (fd_ >= 0 || stdoutOkay_) {
            char clean[97]{};
            if (reason) for (unsigned i = 0; i < sizeof(clean) - 1 && reason[i]; ++i)
                clean[i] = reason[i] >= 33 && reason[i] <= 126 ? reason[i] : '_';
            char row[slotBytes]; std::memset(row, ' ', sizeof(row));
            const int count = std::snprintf(row, sizeof(row),
                "n=%llu pid=%ld event=%.32s old=%llu new=%llu seq=%u frame=%u reason=%s",
                static_cast<unsigned long long>(++serial_), static_cast<long>(getpid()), name,
                static_cast<unsigned long long>(old_), static_cast<unsigned long long>(source_),
                sequence_, frame_, clean);
            if (count >= 0) {
                const auto length = std::size_t(count) < sizeof(row) ? std::size_t(count) : sizeof(row) - 1;
                std::memset(row + length, ' ', sizeof(row) - length);
                row[sizeof(row) - 1] = '\n';
                // No retries, explicit allocation, or fsync. Failure switches
                // to the bounded existing-stdout sink.
                if (fd_ >= 0) {
                    const auto wrote = pwrite(fd_, row, sizeof(row), off_t((serial_ - 1) % slots) * slotBytes);
                    if (wrote == ssize_t(sizeof(row))) { errno = saved; return; }
                    file_failure("log_write", wrote < 0 ? errno : EIO);
                    disable(); prepare_stdout();
                }
                if (stdoutOkay_) fallback(name, row, length);
            }
        }
        errno = saved;
    }
private:
    void file_failure(const char* stage, int error) noexcept { fileReason_ = stage; fileError_ = error; }
    void prepare_stdout() noexcept {
#if defined(__PROSPERO__) && defined(LIVESHELL_PS5_OFFSCREEN_PROBE)
        // The title's existing printf diagnostics use this FILE*, which need
        // not correspond to POSIX fd 1. Do not require fd metadata to use it.
        stdoutOkay_ = stdout != nullptr;
#else
        struct stat st{};
        // The title runtime already routes stdout to its application log. Use
        // only that existing regular-file sink: never risk SIGPIPE on a pipe,
        // change stdout flags, install signal handlers, or open another path.
        stdoutOkay_ = fstat(STDOUT_FILENO, &st) == 0 && S_ISREG(st.st_mode);
#endif
    }
    void fallback(const char* event, const char* row, std::size_t length) noexcept {
        const bool final = !std::strcmp(event, "terminal") || !std::strcmp(event, "before_cleanup") ||
            !std::strcmp(event, "after_cleanup") || !std::strcmp(event, "normal_exit") ||
            !std::strcmp(event, "exit_failure");
        if (stdoutLines_ >= stdoutSessionLimit) return;
        if (final) {
            if (stdoutExitLines_ >= stdoutExitReserve) return;
            ++stdoutExitLines_;
        } else {
            if (stdoutRegularLines_ >= stdoutSessionLimit - stdoutExitReserve) return;
            // Fixed storage also bounds accounting when requests select many
            // identities. Once full, untracked identities get no regular lines.
            unsigned* sourceLines = nullptr;
            for (auto& budget : sourceBudgets_) {
                if (!budget.used) { budget.used = true; budget.source = source_; }
                if (budget.source == source_) { sourceLines = &budget.lines; break; }
            }
            if (!sourceLines || *sourceLines >= stdoutSourceLimit) return;
            ++*sourceLines; ++stdoutRegularLines_;
        }
        ++stdoutLines_;
        char line[448];
        const int count = std::snprintf(line, sizeof(line),
            "selected_server trace=source_transition mode=stdout file_reason=%s file_errno=%d %.*s\n",
            fileReason_, fileError_, int(length), row);
        if (count < 0) { stdoutOkay_ = false; return; }
        const auto bytes = std::size_t(count) < sizeof(line) ? std::size_t(count) : sizeof(line) - 1;
#if defined(__PROSPERO__) && defined(LIVESHELL_PS5_OFFSCREEN_PROBE)
        if (std::fwrite(line, 1, bytes, stdout) != bytes || std::fflush(stdout)) stdoutOkay_ = false;
#else
        if (write(STDOUT_FILENO, line, bytes) != ssize_t(bytes)) stdoutOkay_ = false;
#endif
    }
    static int open_at(int dir, const char* name, int flags, mode_t mode = 0) noexcept {
#ifdef __PROSPERO__
        return ::_openat(dir, name, flags, mode);
#else
        return ::openat(dir, name, flags, mode);
#endif
    }
    void disable() noexcept { if (fd_ >= 0) close(fd_); fd_ = -1; }
    int fd_ = -1;
    const char* fileReason_ = "none";
    int fileError_ = 0;
    struct SourceBudget { std::uint64_t source = 0; unsigned lines = 0; bool used = false; } sourceBudgets_[16];
    unsigned stdoutLines_ = 0, stdoutRegularLines_ = 0, stdoutExitLines_ = 0;
    std::uint64_t serial_ = 0, old_ = 0, source_ = 0;
    std::uint32_t sequence_ = 0;
    unsigned frame_ = 0;
    bool sample_ = false, stdoutOkay_ = false;
};
inline SourceTransitionTrace& source_transition_trace() noexcept {
    static SourceTransitionTrace trace;
    return trace;
}
} // namespace liveshell_prepared
