#include "../src/liveshell_scene_source.hpp"
#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <memory>
#include <new>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {
bool allocationWatch = false;
bool denyCopyBuffer = false;
std::size_t largestAllocation = 0;
}
void* operator new(std::size_t size) {
    if (denyCopyBuffer && size == 65536) throw std::bad_alloc();
    if (allocationWatch) {
        largestAllocation = std::max(largestAllocation, size);
        if (size > 65536) throw std::bad_alloc();
    }
    if (void* memory = std::malloc(size ? size : 1)) return memory;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    try { return ::operator new(size); } catch (...) { return nullptr; }
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    try { return ::operator new[](size); } catch (...) { return nullptr; }
}
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete[](void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void* memory, std::size_t) noexcept { std::free(memory); }
void operator delete(void* memory, const std::nothrow_t&) noexcept { std::free(memory); }
void operator delete[](void* memory, const std::nothrow_t&) noexcept { std::free(memory); }

namespace {
using namespace liveshell_scene_source;
long writeBudget = -1;
std::size_t readChunk = 0, writeChunk = 0;
unsigned closeCalls = 0, failClose = 0, chmodCalls = 0, failChmod = 0;
unsigned lstatCalls = 0;
bool interruptRead = false, interruptWrite = false, failRename = false;
std::string blockedUnlink, actionPath, replacementPath, expectedOld;
enum class Action { None, Replace, Grow, Shrink };
Action readAction = Action::None;
off_t changedSize = 0;
bool actionOk = true, observeRename = false, atomicObserved = false;
unsigned checks = 0;
void check(bool ok, const char* reason) {
    ++checks;
    if (!ok) { std::fprintf(stderr, "scene_source_store: %s\n", reason); std::abort(); }
}
bool same(const Descriptor& a, const Descriptor& b) {
    return a.id == b.id && a.bytes == b.bytes && a.kind == b.kind && a.name == b.name;
}
std::string fdText(int fd) {
    char data[129];
    const auto count = ::read(fd, data, sizeof(data));
    return count < 0 ? std::string() : std::string(data, static_cast<std::size_t>(count));
}
ssize_t hookedRead(int fd, void* buffer, std::size_t size) {
    if (interruptRead) { interruptRead = false; errno = EINTR; return -1; }
    if (readChunk) size = std::min(size, readChunk);
    const auto count = ::read(fd, buffer, size);
    if (count > 0 && readAction != Action::None) {
        const Action action = readAction; readAction = Action::None;
        actionOk = action == Action::Replace ? ::rename(replacementPath.c_str(), actionPath.c_str()) == 0 :
            ::truncate(actionPath.c_str(), action == Action::Shrink ? 12 : changedSize) == 0;
    }
    return count;
}
ssize_t hookedWrite(int fd, const void* buffer, std::size_t size) {
    if (interruptWrite) { interruptWrite = false; errno = EINTR; return -1; }
    if (writeBudget == 0) { errno = ENOSPC; return -1; }
    if (writeBudget > 0) size = std::min(size, static_cast<std::size_t>(writeBudget));
    if (writeChunk) size = std::min(size, writeChunk);
    const auto count = ::write(fd, buffer, size);
    if (count > 0 && writeBudget > 0) writeBudget -= count;
    return count;
}
int hookedClose(int fd) {
    const int result = ::close(fd);
    if (++closeCalls == failClose) { errno = EIO; return -1; }
    return result;
}
int hookedChmod(int fd, mode_t mode) {
    if (++chmodCalls == failChmod) { errno = EACCES; return -1; }
    return ::fchmod(fd, mode);
}
int hookedRename(const char* oldname, const char* newname) {
    if (observeRename) {
        const int old = ::open(newname, O_RDONLY | O_NOFOLLOW);
        const int next = ::open(oldname, O_RDONLY | O_NOFOLLOW);
        if (old >= 0 && next >= 0) {
            const auto prior = fdText(old), wire = fdText(next);
            Descriptor candidate; std::string error;
            atomicObserved = prior == expectedOld && parse(wire.data(), wire.size(), candidate, error);
        }
        if (old >= 0) ::close(old);
        if (next >= 0) ::close(next);
    }
    if (failRename) { errno = EACCES; return -1; }
    return ::rename(oldname, newname);
}
int hookedUnlink(const char* name) {
    const char* base = std::strrchr(name, '/'); base = base ? base + 1 : name;
    if (blockedUnlink == base) { errno = EACCES; return -1; }
    return ::unlink(name);
}
int hookedLstat(const char* path, struct stat* status) {
    ++lstatCalls;
    return ::lstat(path, status);
}
}

// Pass-through fault observation in the test only; production has no hooks.
#define read hookedRead
#define write hookedWrite
#define close hookedClose
#define fchmod hookedChmod
#define rename hookedRename
#define unlink hookedUnlink
#define lstat hookedLstat
#include "../src/liveshell_scene_source_store.hpp"
#undef read
#undef write
#undef close
#undef fchmod
#undef rename
#undef unlink
#undef lstat

namespace {
void resetFaults() {
    writeBudget = -1; readChunk = writeChunk = 0;
    closeCalls = failClose = chmodCalls = failChmod = 0;
    interruptRead = interruptWrite = failRename = observeRename = atomicObserved = false;
    blockedUnlink.clear(); readAction = Action::None; actionOk = true;
}
struct Directory {
    std::string path;
    Directory() {
        char name[] = "/tmp/liveshell-source-store.XXXXXX";
        const auto made = ::mkdtemp(name); check(made != nullptr, "temporary directory"); path = made;
    }
    ~Directory() {
        resetFaults();
        DIR* directory = ::opendir(path.c_str());
        if (directory) {
            while (auto* entry = ::readdir(directory)) {
                if (std::strcmp(entry->d_name, ".") == 0 || std::strcmp(entry->d_name, "..") == 0) continue;
                const auto file = path + "/" + entry->d_name;
                struct stat st {};
                if (::lstat(file.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) ::rmdir(file.c_str());
                else ::unlink(file.c_str());
            }
            ::closedir(directory);
        }
        ::rmdir(path.c_str()); // Flat, uniquely test-owned directory; no recursive cleanup.
    }
    std::string file(const std::string& name) const { return path + "/" + name; }
};
void writeAll(int fd, const void* data, std::size_t size) {
    const auto* p = static_cast<const unsigned char*>(data);
    while (size) { const auto n = ::write(fd, p, size); check(n > 0, "fixture write"); p += n; size -= std::size_t(n); }
}
void textFile(const std::string& path, const std::string& text) {
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644); check(fd >= 0, "fixture open");
    writeAll(fd, text.data(), text.size()); check(::close(fd) == 0, "fixture close");
}
std::string textFile(const std::string& path) {
    const int fd = ::open(path.c_str(), O_RDONLY); check(fd >= 0, "text open");
    auto text = fdText(fd); check(::close(fd) == 0, "text close"); return text;
}
void bundle(const std::string& path, off_t size, unsigned char value = 37, std::uint32_t manifest = 1) {
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644); check(fd >= 0, "bundle open");
    unsigned char header[12] = {'L','S','W','A','L','L','0','1',0,0,0,0};
    for (unsigned i = 0; i < 4; ++i) header[8 + i] = static_cast<unsigned char>(manifest >> (i * 8));
    writeAll(fd, header, sizeof(header));
    if (size <= 4096 && size > 12) { std::array<unsigned char, 4096> data {}; data.fill(value); writeAll(fd, data.data(), std::size_t(size - 12)); }
    check(::ftruncate(fd, size) == 0 && ::close(fd) == 0, "bundle length");
}
bool exists(const std::string& path) { struct stat st {}; return ::lstat(path.c_str(), &st) == 0; }
bool equalFiles(const std::string& a, const std::string& b) {
    const int left = ::open(a.c_str(), O_RDONLY), right = ::open(b.c_str(), O_RDONLY);
    check(left >= 0 && right >= 0, "comparison open"); bool sameBytes = true;
    std::array<unsigned char, 8192> x {}, y {};
    for (;;) { const auto n = ::read(left, x.data(), x.size()), m = ::read(right, y.data(), y.size());
        if (n < 0 || m != n || (n > 0 && std::memcmp(x.data(), y.data(), std::size_t(n)) != 0)) { sameBytes = false; break; }
        if (!n) break;
    }
    ::close(left); ::close(right); return sameBytes;
}
std::size_t snapshots(const Directory& root) {
    std::size_t count = 0; DIR* dir = ::opendir(root.path.c_str()); check(dir != nullptr, "count directory");
    while (auto* e = ::readdir(dir)) if (std::strncmp(e->d_name, "source-", 7) == 0) ++count;
    ::closedir(dir); return count;
}
Descriptor publish(Store& store, const std::string& source, const char* name = "Input.lsw") {
    Descriptor out; std::string error = "old error";
    check(store.publish(source, name, Descriptor::Scene, out, error) && error.empty(), "valid publication");
    check(same(out, store.current()), "current/output identity"); return out;
}
void failed(Store& store, const Directory& root, const std::string& source) {
    const Descriptor before = store.current(); const std::string selected = textFile(root.file("selected.txt"));
    Descriptor out{999, 12, Descriptor::Web, "Preserve.lsw"}; const Descriptor sentinel = out; std::string error;
    check(!store.publish(source, "Input.lsw", Descriptor::Scene, out, error) && !error.empty(), "publication must fail");
    check(same(out, sentinel) && same(store.current(), before), "failure preserves descriptor/output");
    check(textFile(root.file("selected.txt")) == selected, "failure preserves exact selected descriptor");
}
void ordinaryLifecycle() {
    Directory root; const auto input = root.file("input.lsw"), reference = root.file("reference.lsw");
    bundle(input, 75, 17); bundle(reference, 75, 17);
    Store store(root.path); check(store.current().id == 0, "initially no descriptor");
    const mode_t mask = ::umask(0077);
    const auto first = publish(store, input);
    ::umask(mask);
    const auto firstPath = root.file(snapshot_filename(first.id));
    check(first.bytes == 75 && equalFiles(input, firstPath), "exact initial snapshot bytes");
    struct stat st {};
    check(::stat(firstPath.c_str(), &st) == 0 && (st.st_mode & 0777) == 0644, "snapshot shared-read mode");
    check(::stat(root.file("selected.txt").c_str(), &st) == 0 && (st.st_mode & 0777) == 0644, "descriptor shared-read mode");
    Descriptor parsed; std::string error;
    auto wire = textFile(root.file("selected.txt"));
    check(parse(wire.data(), wire.size(), parsed, error) && same(parsed, first), "published canonical descriptor");
    expectedOld = wire; observeRename = true;
    bundle(input, 91, 29);
    const auto second = publish(store, input);
    check(atomicObserved, "old metadata remained complete until canonical replacement rename");
    resetFaults();
    check(equalFiles(firstPath, reference), "previous immutable bytes unchanged");
    check(exists(firstPath) && snapshots(root) == 2, "current and previous retained");
    const auto third = publish(store, input);
    check(third.id != second.id && !exists(firstPath) && snapshots(root) == 2, "third publication prunes only oldest");
    blockedUnlink = "selected.txt";
    const auto committedWire = textFile(root.file("selected.txt"));
    check(!store.clear(error) && store.current().id == third.id && textFile(root.file("selected.txt")) == committedWire,
          "failed descriptor unlink preserves current publication");
    resetFaults();
    check(store.clear(error) && error.empty() && store.current().id == 0 && !exists(root.file("selected.txt")), "clear removes metadata first");
    check(snapshots(root) == 0 && exists(input) && exists(reference), "clear removes only owned snapshots");
    check(store.clear(error) && store.cleanup_errno() == 0, "idempotent clear");
}
void invalidInputs() {
    Directory root; const auto input = root.file("input.lsw"); bundle(input, 37);
    Store store(root.path); publish(store, input);
    denyCopyBuffer = true; failed(store, root, input); denyCopyBuffer = false;
    check(snapshots(root) == 1, "copy-buffer allocation failure does not create candidates");
    for (const off_t size : {off_t(0), off_t(11), off_t(12), off_t(33554433)}) { bundle(input, size); failed(store, root, input); }
    for (const std::uint32_t manifest : {0u, 26u, 4194305u}) { bundle(input, 37, 11, manifest); failed(store, root, input); }
    bundle(input, 37);
    { const int fd = ::open(input.c_str(), O_WRONLY); check(fd >= 0 && ::pwrite(fd, "X", 1, 0) == 1, "bad magic fixture"); ::close(fd); }
    failed(store, root, input);
    bundle(input, 37);
    const auto before = store.current(); const auto old = textFile(root.file("selected.txt"));
    Descriptor out = before; std::string error;
    for (const auto& name : {std::string("../Input.lsw"), std::string(77, 'A') + ".lsw", std::string("Input.LSW")})
        check(!store.publish(input, name, Descriptor::Scene, out, error) && same(out, before), "unsafe basename rejected before mutation");
    check(!store.publish(input, "Input.lsw", static_cast<Kind>(255), out, error), "invalid kind rejected");
    check(textFile(root.file("selected.txt")) == old && snapshots(root) == 1, "invalid metadata has no publication effect");
    failed(store, root, std::string("bad\0path", 8));
    failed(store, root, std::string(4096, 'a'));
    const auto link = root.file("link.lsw"); check(::symlink(input.c_str(), link.c_str()) == 0, "source symlink fixture");
    failed(store, root, link);
    const auto fifo = root.file("pipe.lsw"); check(::mkfifo(fifo.c_str(), 0600) == 0, "FIFO fixture");
    failed(store, root, fifo); // Source open must not block on a non-regular FIFO.
    failed(store, root, root.path);
    check(same(store.current(), before), "invalid file types preserve current");
    Store missing(root.file("missing"));
    check(!missing.publish(input, "Input.lsw", Descriptor::Scene, out, error) && !exists(root.file("missing")), "missing root not created");
    Store notDirectory(input); check(!notDirectory.publish(input, "Input.lsw", Descriptor::Scene, out, error), "file root rejected");
    Store longRoot(std::string(4096, 'r')); check(!longRoot.clear(error), "overlong root rejected");
    lstatCalls = 0;
    Store pathBudget(std::string(4095, 'r'));
    check(lstatCalls == 0 && !pathBudget.clear(error), "full generated-name path budget rejected before filesystem access");
    const auto rootLink = root.file("root-link"); check(::symlink(root.path.c_str(), rootLink.c_str()) == 0, "root symlink fixture");
    Store linkedRoot(rootLink); check(!linkedRoot.clear(error), "symlink root rejected");
    Store trailingLinkedRoot(rootLink + "/"); check(!trailingLinkedRoot.clear(error), "trailing slash does not bypass root symlink rejection");
    check(store.clear(error), "invalid fixture cleanup");
}
void coherentSourceFd() {
    Directory root; const auto input = root.file("input.lsw"), replacement = root.file("replacement.lsw"), old = root.file("old.lsw");
    bundle(input, 37, 7); bundle(old, 37, 7); bundle(replacement, 61, 9);
    Store store(root.path);
    actionPath = input; replacementPath = replacement; readAction = Action::Replace;
    const auto first = publish(store, input);
    check(actionOk && first.bytes == 37 && equalFiles(root.file(snapshot_filename(first.id)), old), "open FD coherently copies old inode across atomic replacement");
    const auto second = publish(store, input);
    check(second.bytes == 61 && equalFiles(root.file(snapshot_filename(second.id)), input), "reupload publishes new inode");
    for (const auto action : {Action::Shrink, Action::Grow}) {
        bundle(input, 75, 13); actionPath = input; changedSize = 76; readAction = action;
        failed(store, root, input); check(actionOk, "source length mutation occurred"); resetFaults();
    }
    bundle(input, 75, 13); readChunk = 3; writeChunk = 2; interruptRead = interruptWrite = true;
    const auto partial = publish(store, input);
    resetFaults();
    check(equalFiles(input, root.file(snapshot_filename(partial.id))), "partial/EINTR IO copies exact bytes");
    std::string error; check(store.clear(error), "source coherence cleanup");
}
void atomicFailures() {
    Directory root; const auto input = root.file("input.lsw"); bundle(input, 75);
    Store store(root.path); publish(store, input);
    for (const long budget : {0L, 17L, 75L}) { writeBudget = budget; failed(store, root, input); resetFaults(); check(snapshots(root) == 1, "failed writes remove candidate"); }
    for (const unsigned call : {1u, 3u}) { closeCalls = 0; failClose = call; failed(store, root, input); resetFaults(); check(snapshots(root) == 1, "close failures remove candidate/temp"); }
    for (const unsigned call : {1u, 2u}) { chmodCalls = 0; failChmod = call; failed(store, root, input); resetFaults(); }
    expectedOld = textFile(root.file("selected.txt")); observeRename = failRename = true;
    failed(store, root, input); check(atomicObserved, "failed rename preserves old metadata after complete candidate write");
    resetFaults(); check(snapshots(root) == 1, "rename failure removes owned candidate");
    std::string error; check(store.clear(error), "fault cleanup");
    Directory blocked; bundle(blocked.file("input.lsw"), 13);
    check(::mkdir(blocked.file("selected.txt").c_str(), 0700) == 0, "rename directory blocker");
    Store noCommit(blocked.path); Descriptor out;
    check(!noCommit.publish(blocked.file("input.lsw"), "Input.lsw", Descriptor::Scene, out, error), "real rename file/directory failure");
    check(snapshots(blocked) == 0 && exists(blocked.file("selected.txt")), "real rename failure preserves blocker");
}
std::uint64_t following(std::uint64_t id) { if (++id == 0) ++id; return id; }
void collisionsAndRestart() {
    Directory root; const auto input = root.file("input.lsw"); bundle(input, 13);
    Store store(root.path); const auto first = publish(store, input);
    auto collision = following(first.id);
    textFile(root.file(snapshot_filename(collision)), "foreign collision");
    const auto next = publish(store, input);
    check(next.id == following(collision) && textFile(root.file(snapshot_filename(collision))) == "foreign collision", "exclusive snapshot collision retries without overwrite");
    auto id = following(next.id);
    for (unsigned i = 0; i < 32; ++i) { textFile(root.file(snapshot_filename(id)), "unknown"); id = following(id); }
    failed(store, root, input);
    std::string error; check(store.clear(error), "collision cleanup");
    check(exists(root.file(snapshot_filename(collision))) && snapshots(root) == 33, "unknown colliders never pruned");
    Directory temporary; bundle(temporary.file("input.lsw"), 13); Store tempStore(temporary.path);
    const auto prior = publish(tempStore, temporary.file("input.lsw"));
    const auto nextName = snapshot_filename(following(prior.id));
    const auto tempName = "selected-" + nextName.substr(7, 16) + ".tmp";
    textFile(temporary.file(tempName), "unknown temporary"); failed(tempStore, temporary, temporary.file("input.lsw"));
    check(textFile(temporary.file(tempName)) == "unknown temporary", "exclusive descriptor temp not overwritten/deleted");
    check(tempStore.clear(error), "temp collision cleanup");
    Directory restart; bundle(restart.file("input.lsw"), 13); Descriptor abandoned;
    { Store old(restart.path); abandoned = publish(old, restart.file("input.lsw")); }
    Store fresh(restart.path); const auto selected = textFile(restart.file("selected.txt"));
    check(!fresh.clear(error) && textFile(restart.file("selected.txt")) == selected, "restart does not delete unknown descriptor");
    publish(fresh, restart.file("input.lsw")); check(fresh.clear(error), "new Store publication/clear");
    check(exists(restart.file(snapshot_filename(abandoned.id))), "restart retains unknown previous snapshots");
}
void cleanupAndForeignDescriptor() {
    Directory root; const auto input = root.file("input.lsw"); bundle(input, 13);
    Store store(root.path); const auto first = publish(store, input); publish(store, input);
    blockedUnlink = snapshot_filename(first.id);
    publish(store, input);
    check(store.cleanup_errno() == EACCES && snapshots(root) == 3, "postcommit cleanup failure still publishes and retains retired ownership");
    failed(store, root, input); check(snapshots(root) == 3, "pending prune blocks growth");
    std::string error;
    check(store.clear(error) && store.current().id == 0 && !exists(root.file("selected.txt")) && snapshots(root) == 1,
          "clear commits metadata removal before best-effort cleanup");
    check(store.cleanup_errno() == EACCES, "clear reports cleanup diagnostic separately");
    resetFaults(); check(store.clear(error) && snapshots(root) == 0 && store.cleanup_errno() == 0, "clear retries retained cleanup");
    const auto current = publish(store, input);
    blockedUnlink = snapshot_filename(following(current.id)); writeBudget = 0;
    failed(store, root, input);
    check(store.cleanup_errno() == EACCES && snapshots(root) == 2, "precommit cleanup failure retains candidate ownership");
    resetFaults(); publish(store, input); check(snapshots(root) == 2, "later publish retries failed candidate cleanup");
    check(store.clear(error), "retained cleanup clear");
    const auto tempPrior = publish(store, input);
    const auto tempName = "selected-" + snapshot_filename(following(tempPrior.id)).substr(7, 16) + ".tmp";
    blockedUnlink = tempName; failRename = true;
    failed(store, root, input);
    check(store.cleanup_errno() == EACCES && exists(root.file(tempName)), "failed descriptor-temp cleanup retains ownership");
    failed(store, root, input);
    resetFaults(); publish(store, input);
    check(!exists(root.file(tempName)) && snapshots(root) == 2, "publication retries retained temporary cleanup");
    check(store.clear(error), "retained temporary clear");
    const auto foreignBase = publish(store, input);
    textFile(root.file("external.txt"), "external descriptor\n");
    check(::rename(root.file("external.txt").c_str(), root.file("selected.txt").c_str()) == 0, "external descriptor replacement");
    check(!store.clear(error) && store.current().id == foreignBase.id && textFile(root.file("selected.txt")) == "external descriptor\n", "clear refuses foreign inode and preserves own snapshots");
    Directory inPlace; bundle(inPlace.file("input.lsw"), 13); Store changed(inPlace.path); publish(changed, inPlace.file("input.lsw"));
    auto modified = textFile(inPlace.file("selected.txt")); modified[0] = 'X';
    textFile(inPlace.file("selected.txt"), modified);
    check(!changed.clear(error) && snapshots(inPlace) == 1, "clear refuses changed same-inode text");
}
void boundedMaximum() {
    Directory root; const auto input = root.file("input.lsw"); bundle(input, 33554432, 0, 4194304);
    Store store(root.path); Descriptor out; std::string error;
    const std::string name = std::string(76, 'A') + ".lsw";
    largestAllocation = 0; allocationWatch = true;
    bool ok = false;
    try { ok = store.publish(input, name, Descriptor::Web, out, error); }
    catch (...) { allocationWatch = false; check(false, "bounded publication unexpectedly threw"); }
    allocationWatch = false;
    check(ok && out.bytes == 33554432 && out.name == name && out.kind == Descriptor::Web, "maximum bundle/name publication");
    check(largestAllocation == 65536, "single largest allocation is fixed 64KiB, never a full file copy");
    check(equalFiles(input, root.file(snapshot_filename(out.id))), "maximum snapshot exact bytes");
    bundle(input, 33554433); largestAllocation = 0; allocationWatch = true;
    failed(store, root, input); allocationWatch = false;
    check(largestAllocation < 65536, "oversize rejected before copy-buffer allocation");
    check(store.clear(error), "maximum fixture cleanup");
}
}

int main() {
    ordinaryLifecycle(); invalidInputs(); coherentSourceFd(); atomicFailures();
    collisionsAndRestart(); cleanupAndForeignDescriptor(); boundedMaximum();
    std::printf("scene_source_store result=PASS checks=%u\n", checks);
}
