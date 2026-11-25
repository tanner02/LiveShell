// Caller-owned transient POSIX snapshots; no transport or directory traversal. GPL-3.0.
#pragma once
#include "liveshell_scene_source.hpp"
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <limits.h>
#include <memory>
#include <new>
#include <sys/stat.h>
#include <unistd.h>

namespace liveshell_scene_source {
class Store {
public:
    explicit Store(const std::string& root) {
        next_id_ = static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
        if (!next_id_) next_id_ = 1;
        if (!path_valid(root)) return;
        std::string normalized = root;
        while (normalized.size() > 1 && normalized.back() == '/') normalized.pop_back();
        const auto separator = normalized == "/" ? 0u : 1u;
        if (normalized.size() + separator + 29 >= path_limit()) return;
        struct stat directory {};
        if (lstat(normalized.c_str(), &directory) != 0 || !S_ISDIR(directory.st_mode)) return;
        prefix_ = std::move(normalized);
        if (separator) prefix_ += '/';
        selected_ = prefix_ + "selected.txt";
        ready_ = true;
    }
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;
    // Caller keeps this directory path (and relative-path CWD) stable. Ordinary
    // path calls intentionally require no *at APIs or privilege workarounds.
    ~Store() = default;

    const Descriptor& current() const { return current_; }
    // Post-commit cleanup never converts successful publication into failure.
    // A retained retired path blocks further growth until cleanup succeeds.
    int cleanup_errno() const { return cleanup_errno_; }

    bool publish(const std::string& sourcePath, const std::string& name, Kind kind,
                 Descriptor& out, std::string& error) {
        if (!basename(name)) return detail::reject(error, "Invalid source basename");
        if (kind != Descriptor::Scene && kind != Descriptor::Web)
            return detail::reject(error, "Unknown source kind");
        if (!path_valid(sourcePath)) return detail::reject(error, "Invalid source path");
        if (!ready_) return detail::reject(error, "Snapshot directory unavailable");
        cleanup_errno_ = 0;
        prune(retired_); prune(temporary_);
        if (!current_.id) { prune(current_file_); prune(previous_); }
        if (!retired_.empty() || !temporary_.empty() ||
            (!current_.id && (!current_file_.empty() || !previous_.empty())))
            return detail::reject(error, "Owned snapshot cleanup pending");

        Fd source(open(sourcePath.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW));
        struct stat initial {};
        if (source.value < 0 || fstat(source.value, &initial) != 0 || !S_ISREG(initial.st_mode) ||
            initial.st_size < 12 || initial.st_size > 32 * 1024 * 1024)
            return detail::reject(error, "Invalid snapshot source file");
        unsigned char header[12];
        if (!read_exact(source.value, header, sizeof(header)) || std::memcmp(header, "LSWALL01", 8) != 0)
            return detail::reject(error, "Invalid snapshot bundle header");
        const std::uint32_t manifest = std::uint32_t(header[8]) | (std::uint32_t(header[9]) << 8) |
            (std::uint32_t(header[10]) << 16) | (std::uint32_t(header[11]) << 24);
        if (!manifest || manifest > 4u * 1024u * 1024u || manifest > std::uint64_t(initial.st_size) - 12)
            return detail::reject(error, "Invalid snapshot manifest length");
        std::unique_ptr<unsigned char[]> buffer(new (std::nothrow) unsigned char[65536]);
        if (!buffer) return detail::reject(error, "Snapshot buffer allocation failed");

        // Allocate all commit metadata before creating an owned candidate file.
        for (unsigned attempt = 0; attempt < 32; ++attempt) {
            const auto id = next_id_;
            if (++next_id_ == 0) ++next_id_;
            Descriptor candidate{id, static_cast<std::uint32_t>(initial.st_size), kind, name};
            Descriptor output = candidate;
            std::string wire;
            if (!encode(candidate, wire, error)) return false;
            const std::string basename = snapshot_filename(id);
            std::string filename = prefix_ + basename;
            std::string temporary = prefix_ + "selected-" + basename.substr(7, 16) + ".tmp";
            const int file = open(filename.c_str(),
                O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
            if (file < 0) {
                if (errno == EEXIST) continue;
                return detail::reject(error, "Cannot create snapshot");
            }
            Owned candidate_file(*this, filename, false);
            Fd snapshot(file);
            if (!write_exact(snapshot.value, header, sizeof(header)))
                return detail::reject(error, "Cannot write snapshot");
            std::uint64_t remaining = static_cast<std::uint64_t>(initial.st_size) - sizeof(header);
            while (remaining) {
                const auto count = static_cast<std::size_t>(remaining < 65536 ? remaining : 65536);
                if (!read_exact(source.value, buffer.get(), count) || !write_exact(snapshot.value, buffer.get(), count))
                    return detail::reject(error, "Snapshot source/copy failed");
                remaining -= count;
            }
            unsigned char extra;
            ssize_t tail;
            do { tail = read(source.value, &extra, 1); } while (tail < 0 && errno == EINTR);
            struct stat after_copy {};
            if (tail != 0 || fstat(source.value, &after_copy) != 0 || after_copy.st_size != initial.st_size)
                return detail::reject(error, "Snapshot source size changed");
            if (fchmod(snapshot.value, 0644) != 0 || !snapshot.finish() || !source.finish())
                return detail::reject(error, "Cannot finish snapshot");

            Fd descriptor(open(temporary.c_str(),
                O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600));
            if (descriptor.value < 0) return detail::reject(error, "Cannot create descriptor temporary");
            Owned descriptor_file(*this, temporary, true);
            struct stat identity {};
            if (!write_exact(descriptor.value, wire.data(), wire.size()) || fchmod(descriptor.value, 0644) != 0 ||
                fstat(descriptor.value, &identity) != 0 || !descriptor.finish())
                return detail::reject(error, "Cannot finish source descriptor");
            if (rename(temporary.c_str(), selected_.c_str()) != 0)
                return detail::reject(error, "Cannot commit source descriptor");

            // After this atomic commit, only noexcept moves/scalars and cleanup.
            descriptor_file.active = false;
            candidate_file.active = false;
            retired_ = std::move(previous_);
            previous_ = std::move(current_file_);
            current_file_ = std::move(filename);
            current_wire_ = std::move(wire);
            current_ = std::move(candidate);
            out = std::move(output);
            device_ = identity.st_dev;
            inode_ = identity.st_ino;
            prune(retired_);
            error.clear();
            return true;
        }
        return detail::reject(error, "Snapshot ID collision limit");
    }

    bool clear(std::string& error) {
        if (!ready_) return detail::reject(error, "Snapshot directory unavailable");
        struct stat entry {};
        if (lstat(selected_.c_str(), &entry) == 0) {
            if (!current_.id || entry.st_dev != device_ || entry.st_ino != inode_ || !S_ISREG(entry.st_mode))
                return detail::reject(error, "Selected descriptor is not owned");
            Fd descriptor(open(selected_.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW));
            struct stat opened {};
            char text[128], extra;
            if (descriptor.value < 0 || fstat(descriptor.value, &opened) != 0 ||
                opened.st_dev != device_ || opened.st_ino != inode_ ||
                opened.st_size != static_cast<off_t>(current_wire_.size()))
                return detail::reject(error, "Selected descriptor changed");
            if (!read_exact(descriptor.value, text, current_wire_.size()) ||
                std::memcmp(text, current_wire_.data(), current_wire_.size()) != 0)
                return detail::reject(error, "Selected descriptor changed");
            ssize_t count;
            do { count = read(descriptor.value, &extra, 1); } while (count < 0 && errno == EINTR);
            if (count != 0 || !descriptor.finish()) return detail::reject(error, "Selected descriptor changed");
            // Caller owns the directory/thread. External check/unlink races are
            // outside that contract; an already changed inode/text is refused.
            if (unlink(selected_.c_str()) != 0)
                return detail::reject(error, "Cannot remove source descriptor");
        } else if (errno != ENOENT) return detail::reject(error, "Cannot inspect source descriptor");
        current_ = Descriptor{};
        current_wire_.clear();
        cleanup_errno_ = 0;
        prune(current_file_); prune(previous_); prune(retired_); prune(temporary_);
        error.clear();
        return true;
    }

private:
    struct Fd {
        int value;
        explicit Fd(int fd) : value(fd) {}
        ~Fd() { if (value >= 0) close(value); }
        bool finish() { const int fd = value; value = -1; return close(fd) == 0; }
    };
    struct Owned {
        Store& owner;
        std::string& name;
        bool temporary;
        bool active = true;
        Owned(Store& store, std::string& path, bool temp) : owner(store), name(path), temporary(temp) {}
        ~Owned() {
            if (active && unlink(name.c_str()) != 0 && errno != ENOENT) {
                if (!owner.cleanup_errno_) owner.cleanup_errno_ = errno;
                (temporary ? owner.temporary_ : owner.retired_) = std::move(name);
            }
        }
    };
    static constexpr std::size_t path_limit() {
#ifdef PATH_MAX
        return PATH_MAX;
#else
        return 4096;
#endif
    }
    static bool path_valid(const std::string& path) {
        return !path.empty() && path.size() < path_limit() && path.find('\0') == std::string::npos;
    }
    static bool read_exact(int fd, void* buffer, std::size_t size) {
        auto* bytes = static_cast<unsigned char*>(buffer);
        while (size) {
            const auto count = read(fd, bytes, size);
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) return false;
            bytes += count; size -= static_cast<std::size_t>(count);
        }
        return true;
    }
    static bool write_exact(int fd, const void* buffer, std::size_t size) {
        auto* bytes = static_cast<const unsigned char*>(buffer);
        while (size) {
            const auto count = write(fd, bytes, size);
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) return false;
            bytes += count; size -= static_cast<std::size_t>(count);
        }
        return true;
    }
    void prune(std::string& name) {
        if (name.empty()) return;
        if (unlink(name.c_str()) == 0 || errno == ENOENT) name.clear();
        else if (!cleanup_errno_) cleanup_errno_ = errno;
    }
    bool ready_ = false;
    std::string prefix_, selected_;
    std::uint64_t next_id_ = 1;
    Descriptor current_;
    std::string current_file_, previous_, retired_, temporary_, current_wire_;
    dev_t device_ = 0;
    ino_t inode_ = 0;
    int cleanup_errno_ = 0;
};
} // namespace liveshell_scene_source
