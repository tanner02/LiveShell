// Bounded previous-run selected-source cleanup in an exclusive owned namespace. GPL-3.0.
#pragma once
#include <array>
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <limits.h>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>

namespace liveshell_scene_source {
namespace cache_detail {
inline bool reject(std::string& error, const char* reason) { error = reason; return false; }
inline constexpr std::size_t path_limit() {
#ifdef PATH_MAX
    return PATH_MAX;
#else
    return 4096;
#endif
}
inline bool root_valid(const std::string& root) {
    if (root.size() < 5 || root.size() >= path_limit() - 30 || root.front() != '/' ||
        root.find('\0') != std::string::npos || root.compare(root.size() - 5, 5, "/.gpu") != 0) return false;
    std::size_t begin = 1;
    while (begin < root.size()) {
        const auto end = root.find('/', begin);
        const auto component = std::string_view(root).substr(begin,
            end == std::string::npos ? root.size() - begin : end - begin);
        if (component.empty() || component == "." || component == "..") return false;
        if (end == std::string::npos) return true;
        begin = end + 1;
    }
    return false;
}
inline bool owned_name(std::string_view name) {
    if (name == "selected.txt") return true;
    std::size_t start = 0;
    if (name.size() == 27 && name.substr(0, 7) == "source-" && name.substr(23) == ".lsw") start = 7;
    else if (name.size() == 29 && name.substr(0, 9) == "selected-" && name.substr(25) == ".tmp") start = 9;
    else return false;
    bool nonzero = false;
    for (std::size_t i = start; i < start + 16; ++i) {
        const char c = name[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
        nonzero = nonzero || c != '0';
    }
    return nonzero;
}
}

// Startup only, BEFORE constructing Store. Caller owns an existing absolute .gpu
// directory and keeps its entire namespace/ancestors stable and exclusive for
// this call: no active Store, writers, or external namespace changes. Passive
// readers may retain open file descriptors across unlink; later filename lookups
// can fail and must fail closed. No reader acknowledgement is required. Intermediate
// symlinks are not resolved/guarded by these ordinary POSIX path calls.
// Reserved names establish ownership; crash-truncated contents are not parsed.
// Validation failure deletes nothing. Unlink failure can leave partial cleanup;
// retry is idempotent. No directory removal, recursion, fsync, or durability claim.
// error must not alias root. Success clears error; errno is not preserved.
inline bool cleanup_cache(const std::string& root, std::string& error) {
    if (!cache_detail::root_valid(root)) return cache_detail::reject(error, "Invalid cache root");
    struct stat info {};
    if (lstat(root.c_str(), &info) != 0 || !S_ISDIR(info.st_mode))
        return cache_detail::reject(error, "Cache directory unavailable");
    // Fixed metadata: at most 64 names, each at most 29 bytes plus NUL.
    std::array<std::array<char, 30>, 64> names {};
    std::size_t count = 0;
    std::string path = root + '/';
    path.reserve(root.size() + 30);
    DIR* directory = opendir(root.c_str());
    if (!directory) return cache_detail::reject(error, "Cannot open cache directory");
    const char* failure = nullptr;
    for (;;) {
        errno = 0;
        const auto* entry = readdir(directory);
        if (!entry) { if (errno) failure = "Cannot read cache directory"; break; }
        if (std::strcmp(entry->d_name, ".") == 0 || std::strcmp(entry->d_name, "..") == 0) continue;
        const auto length = strnlen(entry->d_name, 30);
        if (count == names.size()) { failure = "Cache entry limit exceeded"; break; }
        if (!cache_detail::owned_name(std::string_view(entry->d_name, length))) {
            failure = "Unknown cache entry"; break;
        }
        path.resize(root.size() + 1);
        path.append(entry->d_name, length);
        if (lstat(path.c_str(), &info) != 0 || !S_ISREG(info.st_mode)) {
            failure = "Cache entry is not a regular file"; break;
        }
        std::memcpy(names[count++].data(), entry->d_name, length + 1);
    }
    if (closedir(directory) != 0 && !failure) failure = "Cannot close cache directory";
    if (failure) return cache_detail::reject(error, failure);
    // Two passes guarantee descriptor removal before any source/temp deletion.
    for (unsigned pass = 0; pass < 2; ++pass) {
        for (std::size_t i = 0; i < count; ++i) {
            const bool descriptor = std::strcmp(names[i].data(), "selected.txt") == 0;
            if (descriptor != (pass == 0)) continue;
            path.resize(root.size() + 1);
            path += names[i].data();
            if (unlink(path.c_str()) != 0) return cache_detail::reject(error, "Cannot remove cache entry");
        }
    }
    error.clear();
    return true;
}
}
