#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {
unsigned checks = 0, unlinkCalls = 0, failUnlink = 0, statCalls = 0, failStat = 0;
unsigned readCalls = 0, failRead = 0;
bool failOpen = false, failClose = false;
std::vector<std::string> removed;
void check(bool value, const char* why) {
    ++checks;
    if (!value) { std::fprintf(stderr, "scene_source_cache: %s\n", why); std::abort(); }
}
int hookedUnlink(const char* path) {
    if (++unlinkCalls == failUnlink) { errno = EIO; return -1; }
    removed.emplace_back(path);
    return ::unlink(path);
}
int hookedStat(const char* path, struct stat* info) {
    if (++statCalls == failStat) { errno = EIO; return -1; }
    return ::lstat(path, info);
}
DIR* hookedOpen(const char* path) {
    if (failOpen) { errno = EIO; return nullptr; }
    return ::opendir(path);
}
struct dirent* hookedRead(DIR* dir) {
    if (++readCalls == failRead) { errno = EIO; return nullptr; }
    return ::readdir(dir);
}
int hookedClose(DIR* dir) {
    const int result = ::closedir(dir);
    if (failClose) { errno = EIO; return -1; }
    return result;
}
}
#define unlink hookedUnlink
#define lstat hookedStat
#define opendir hookedOpen
#define readdir hookedRead
#define closedir hookedClose
#include "../src/liveshell_scene_source_cache.hpp"
#undef unlink
#undef lstat
#undef opendir
#undef readdir
#undef closedir

namespace {
using liveshell_scene_source::cleanup_cache;
void reset() {
    unlinkCalls = failUnlink = statCalls = failStat = readCalls = failRead = 0;
    failOpen = failClose = false; removed.clear();
}
struct Fixture {
    std::string parent, root;
    Fixture() {
        char pattern[] = "/tmp/liveshell-cache-test.XXXXXXXX";
        const char* made = mkdtemp(pattern);
        check(made != nullptr, "temporary fixture directory");
        parent = made; root = parent + "/.gpu";
        check(::mkdir(root.c_str(), 0700) == 0, "fixture cache directory");
    }
    // Test-only cleanup of fixtures this test created, including negative dirs.
    static void erase(const std::string& path) {
        struct stat info {};
        if (::lstat(path.c_str(), &info) != 0) return;
        if (!S_ISDIR(info.st_mode)) { check(::unlink(path.c_str()) == 0, "fixture unlink"); return; }
        DIR* dir = ::opendir(path.c_str()); check(dir != nullptr, "fixture enumerate");
        while (const auto* entry = ::readdir(dir)) {
            if (!std::strcmp(entry->d_name, ".") || !std::strcmp(entry->d_name, "..")) continue;
            erase(path + '/' + entry->d_name);
        }
        check(::closedir(dir) == 0 && ::rmdir(path.c_str()) == 0, "fixture directory cleanup");
    }
    ~Fixture() { erase(parent); }
    void file(const std::string& name, const std::string& data = "partial crash bytes") {
        const std::string path = root + '/' + name;
        const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
        check(fd >= 0, "fixture create file");
        check(::write(fd, data.data(), data.size()) == static_cast<ssize_t>(data.size()), "fixture write");
        check(::close(fd) == 0, "fixture close");
    }
    bool exists(const std::string& name) const {
        struct stat info {}; return ::lstat((root + '/' + name).c_str(), &info) == 0;
    }
};
std::string source(unsigned id) {
    char name[30]; std::snprintf(name, sizeof(name), "source-%016x.lsw", id); return name;
}
void ordinary() {
    Fixture f; reset(); std::string error = "old error";
    check(cleanup_cache(f.root, error) && error.empty(), "empty cleanup success");
    f.file(source(1), ""); f.file("selected-ffffffffffffffff.tmp", "x"); f.file("selected.txt", "broken descriptor");
    const std::string original = f.parent + "/original.lsw";
    const int fd = ::open(original.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    check(fd >= 0 && ::close(fd) == 0, "parent original fixture"); reset();
    check(cleanup_cache(f.root, error) && error.empty(), "partial crash contents cleaned");
    check(removed.size() == 3 && removed.front() == f.root + "/selected.txt", "descriptor removed first");
    struct stat info {}; check(::lstat(original.c_str(), &info) == 0, "parent original preserved");
    check(!f.exists(source(1)) && !f.exists("selected-ffffffffffffffff.tmp") && !f.exists("selected.txt"), "owned files removed");
    reset(); check(cleanup_cache(f.root, error) && removed.empty(), "idempotent empty retry");
    for (unsigned i = 1; i <= 64; ++i) f.file(source(i));
    reset(); check(cleanup_cache(f.root, error) && removed.size() == 64, "64 entry boundary accepted");
    for (unsigned i = 1; i <= 65; ++i) f.file(source(i));
    reset(); check(!cleanup_cache(f.root, error) && !error.empty() && removed.empty(), "65 entries refused before deletion");
    for (unsigned i = 1; i <= 65; ++i) check(f.exists(source(i)), "overflow preserves all");
}
void unsafe_entries() {
    const std::vector<std::string> names = {"original.lsw", "source-0000000000000000.lsw", "selected-0000000000000000.tmp",
        "source-000000000000000A.lsw", "source-000000000000001.lsw", "source-00000000000000001.lsw",
        "selected-0000000000000001.lsw", "source-0000000000000001.tmp", "selected.txt.extra", std::string(150, 'a')};
    for (const auto& name : names) {
        Fixture f; f.file("selected.txt"); f.file(source(1)); f.file(name); reset(); std::string error;
        check(!cleanup_cache(f.root, error) && !error.empty() && removed.empty(), "unknown filename refuses all");
        check(f.exists("selected.txt") && f.exists(source(1)) && f.exists(name), "unknown preserves descriptor and source");
    }
    for (bool symlink : {false, true}) {
        Fixture f; f.file("selected.txt"); f.file(source(1)); const auto path = f.root + '/' + source(2);
        check(symlink ? ::symlink("../original.lsw", path.c_str()) == 0 : ::mkdir(path.c_str(), 0700) == 0, "nonregular fixture");
        reset(); std::string error;
        check(!cleanup_cache(f.root, error) && removed.empty(), "reserved nonregular refuses all");
        check(f.exists("selected.txt") && f.exists(source(1)) && f.exists(source(2)), "nonregular preserves all");
    }
}
void passive_reader() {
    Fixture f;
    // An old UI/native consumer can survive the owning daemon's crash. Its
    // already-open source remains valid even though restart cleanup unlinks it.
    const std::string bytes = std::string("old source\0bytes", 16) + std::string(8192, 'x');
    f.file(source(1), bytes); f.file("selected.txt", "old descriptor");
    f.file("selected-0000000000000001.tmp", "partial");
    const int fd = ::open((f.root + '/' + source(1)).c_str(), O_RDONLY);
    check(fd >= 0, "passive source reader open");
    reset(); std::string error;
    check(cleanup_cache(f.root, error) && error.empty() && removed.size() == 3, "cleanup permits open reader");
    check(!f.exists(source(1)) && !f.exists("selected.txt") && !f.exists("selected-0000000000000001.tmp"), "all old reader filenames removed");
    errno = 0;
    const int reopened = ::open((f.root + '/' + source(1)).c_str(), O_RDONLY);
    check(reopened < 0 && errno == ENOENT, "later filename lookup fails closed");
    std::string observed;
    char chunk[777];
    for (;;) {
        const auto count = ::read(fd, chunk, sizeof(chunk));
        check(count >= 0, "unlinked passive reader remains readable");
        if (!count) break;
        observed.append(chunk, static_cast<std::size_t>(count));
    }
    check(observed == bytes, "unlinked reader retains exact original binary contents");
    check(::close(fd) == 0, "passive reader close");
    reset(); check(cleanup_cache(f.root, error) && removed.empty(), "passive reader cleanup retry empty");
}
void roots() {
    Fixture f; f.file("selected.txt"); std::string error;
    const std::vector<std::string> bad = {"", ".gpu", "relative/.gpu", "/", f.parent, f.root + '/',
        f.parent + "//.gpu", f.parent + "/./.gpu", f.parent + "/../.gpu", f.root + "/child",
        f.parent + "/missing/.gpu", std::string("/bad\0/.gpu", 10), "/" + std::string(5000, 'a') + "/.gpu"};
    for (const auto& root : bad) {
        reset(); check(!cleanup_cache(root, error) && !error.empty() && removed.empty(), "invalid root rejected");
        check(f.exists("selected.txt"), "root rejection preserves valid cache");
    }
    const auto other = f.parent + "/other"; check(::mkdir(other.c_str(), 0700) == 0, "other directory");
    const auto link = other + "/.gpu"; check(::symlink(f.root.c_str(), link.c_str()) == 0, "root symlink fixture");
    reset(); check(!cleanup_cache(link, error) && removed.empty() && f.exists("selected.txt"), "final root symlink rejected");
    const auto reg = f.parent + "/regular"; check(::mkdir(reg.c_str(), 0700) == 0, "regular parent");
    const int fd = ::open((reg + "/.gpu").c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    check(fd >= 0 && ::close(fd) == 0, "regular root fixture");
    reset(); check(!cleanup_cache(reg + "/.gpu", error) && removed.empty(), "regular root rejected");
}
void faults() {
    Fixture f; f.file(source(1)); f.file("selected.txt"); f.file("selected-0000000000000002.tmp"); std::string error;
    for (unsigned which = 0; which < 5; ++which) {
        reset();
        if (which == 0) failOpen = true;
        if (which == 1) failRead = 4;
        if (which == 2) failClose = true;
        if (which == 3) failStat = 1;
        if (which == 4) failStat = 3;
        check(!cleanup_cache(f.root, error) && !error.empty() && removed.empty(), "validation syscall failure deletes nothing");
        check(f.exists("selected.txt") && f.exists(source(1)), "fault preserves descriptor and source");
    }
    reset(); failUnlink = 1;
    check(!cleanup_cache(f.root, error) && removed.empty() && f.exists("selected.txt") && f.exists(source(1)), "failed descriptor unlink prevents snapshot removal");
    reset(); failUnlink = 2;
    check(!cleanup_cache(f.root, error) && removed.size() == 1 && removed.front() == f.root + "/selected.txt", "later unlink failure follows descriptor first");
    check(!f.exists("selected.txt") && f.exists(source(1)), "partial cleanup leaves own data for retry");
    reset(); check(cleanup_cache(f.root, error) && error.empty() && removed.size() == 2, "partial cleanup retry succeeds");
}
}
int main() {
    ordinary(); unsafe_entries(); passive_reader(); roots(); faults();
    std::printf("scene_source_cache PASS checks=%u\n", checks);
}
