#include "../src/liveshell_scene_source.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <vector>

using namespace liveshell_scene_source;
namespace {
unsigned checks = 0;
void check(bool ok, const char* message) {
    ++checks;
    if (!ok) { std::fprintf(stderr, "scene_source: %s\n", message); std::exit(1); }
}
bool same(const Descriptor& a, const Descriptor& b) {
    return a.id == b.id && a.bytes == b.bytes && a.kind == b.kind && a.name == b.name;
}
Descriptor sentinel() { return {99, 1234, Descriptor::Web, "Keep_this-9.lsw"}; }
void rejected(const char* data, std::size_t size) {
    Descriptor out = sentinel();
    const Descriptor previous = out;
    std::string error = "old error";
    check(!parse(data, size, out, error), "invalid wire accepted");
    check(!error.empty(), "parse failure lacks reason");
    check(same(out, previous), "parse failure changed output");
}
void rejected(const std::string& wire) { rejected(wire.data(), wire.size()); }
void reject_encode(const Descriptor& input) {
    std::string out = "preserve encoded output", error = "old error";
    check(!encode(input, out, error), "invalid descriptor encoded");
    check(out == "preserve encoded output", "encode failure changed output");
    check(!error.empty(), "encode failure lacks reason");
}
std::string roundtrip(const Descriptor& input) {
    std::string wire = "replace me", error = "old error";
    check(encode(input, wire, error) && error.empty(), "valid encode/error clear");
    check(wire.size() <= 128 && wire.back() == '\n', "wire bounds/newline");
    const std::string original = wire;
    Descriptor out = sentinel();
    error = "old parse error";
    check(parse(wire.data(), wire.size(), out, error) && error.empty(), "valid parse/error clear");
    check(same(input, out), "roundtrip changed descriptor");
    check(wire == original, "parse modified input bytes");
    std::string again;
    check(encode(out, again, error) && again == wire, "noncanonical re-encoding");
    return wire;
}
void valid_cases() {
    check(roundtrip({1, 12, Descriptor::Scene, "a.lsw"}) == "LSGS1 1 12 scene a.lsw\n", "canonical minimal scene");
    check(roundtrip({2, 13, Kind::Web, "X_9-.lsw"}) == "LSGS1 2 13 web X_9-.lsw\n", "canonical web");
    const std::string longest = std::string(76, 'Z') + ".lsw";
    const auto max = std::numeric_limits<std::uint64_t>::max();
    const std::string wire = roundtrip({max, 32u * 1024u * 1024u, Descriptor::Scene, longest});
    check(longest.size() == 80 && wire.size() == 123, "maximum descriptor bounds");
    check(wire == "LSGS1 18446744073709551615 33554432 scene " + longest + "\n", "maximum decimal spelling");
    for (const auto id : std::array<std::uint64_t, 5>{1, 9, 10, UINT64_C(1) << 63, max})
        for (const auto bytes : std::array<std::uint32_t, 3>{12, 13, 32u * 1024u * 1024u})
            for (const auto kind : {Descriptor::Scene, Descriptor::Web}) roundtrip({id, bytes, kind, "A_z-019.lsw"});
    for (std::size_t size = 1; size <= 76; ++size) check(basename(std::string(size, 'a') + ".lsw"), "legal basename length");
    check(basename("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.lsw"), "ASCII stem alphabet");
}
void invalid_names_and_values() {
    const std::vector<std::string> names{
        "", ".lsw", "a.LSW", "a.lsW", "a.lswx", "a.lsw.lsw", "a b.lsw", "a.b.lsw",
        "../a.lsw", "/a.lsw", "a/b.lsw", "a\\b.lsw", "C:a.lsw", "a%2fb.lsw", "a+.lsw",
        std::string(77, 'a') + ".lsw", std::string("a\0b.lsw", 7), "a\tb.lsw", "a\nb.lsw", "\xc3\xa9.lsw"
    };
    for (const auto& name : names) {
        check(!basename(name), "unsafe basename accepted");
        reject_encode({1, 12, Descriptor::Scene, name});
        rejected("LSGS1 1 12 scene " + name + "\n");
    }
    reject_encode({0, 12, Descriptor::Scene, "a.lsw"});
    for (const auto bytes : std::array<std::uint32_t, 4>{0, 11, 33554433, UINT32_MAX})
        reject_encode({1, bytes, Descriptor::Scene, "a.lsw"});
    reject_encode({1, 12, static_cast<Descriptor::Kind>(255), "a.lsw"});
}
void malformed_wire() {
    const std::vector<std::string> wires{
        "", "\n", "LSGS1 1 12 scene a.lsw", "LSGS0 1 12 scene a.lsw\n", "lsgs1 1 12 scene a.lsw\n",
        "LSGS1 0 12 scene a.lsw\n", "LSGS1 01 12 scene a.lsw\n", "LSGS1 +1 12 scene a.lsw\n",
        "LSGS1 -1 12 scene a.lsw\n", "LSGS1 1x 12 scene a.lsw\n", "LSGS1 1.0 12 scene a.lsw\n",
        "LSGS1 18446744073709551616 12 scene a.lsw\n", "LSGS1 999999999999999999999999 12 scene a.lsw\n",
        "LSGS1 1 0 scene a.lsw\n", "LSGS1 1 11 scene a.lsw\n", "LSGS1 1 012 scene a.lsw\n",
        "LSGS1 1 +12 scene a.lsw\n", "LSGS1 1 -12 scene a.lsw\n", "LSGS1 1 12.0 scene a.lsw\n",
        "LSGS1 1 33554433 scene a.lsw\n", "LSGS1 1 4294967296 scene a.lsw\n",
        "LSGS1 1 18446744073709551615 scene a.lsw\n", "LSGS1 1 12 Scene a.lsw\n",
        "LSGS1 1 12 WEB a.lsw\n", "LSGS1 1 12 other a.lsw\n", "LSGS1 1 12 scene\n",
        " LSGS1 1 12 scene a.lsw\n", "LSGS1  1 12 scene a.lsw\n", "LSGS1 1  12 scene a.lsw\n",
        "LSGS1 1 12  scene a.lsw\n", "LSGS1 1 12 scene  a.lsw\n", "LSGS1 1 12 scene a.lsw \n",
        "LSGS1 1 12 scene a.lsw extra\n", "LSGS1 1 12 scene scene a.lsw\n",
        "LSGS1 1 12 scene a.lsw\r\n", "LSGS1 1 12 scene a.lsw\n\n",
        "LSGS1 1 12 scene a.lsw\nLSGS1 2 12 web b.lsw\n"
    };
    for (const auto& wire : wires) rejected(wire);
    rejected(nullptr, 0);
    rejected(nullptr, 1);
    const char tiny = 'L';
    rejected(&tiny, 129); // Must reject size before dereferencing beyond tiny.
    rejected(std::string(127, 'a') + "\n"); // Exactly the input cap, invalid grammar.
    rejected(std::string(128, 'a') + "\n");
    const std::string valid = "LSGS1 123 33554432 scene A_9-.lsw\n";
    for (std::size_t size = 0; size < valid.size(); ++size) rejected(valid.data(), size);
    for (std::size_t at = 0; at < valid.size(); ++at) {
        for (const char c : std::array<char, 6>{'\0', '\r', '\t', '\v', '\x1f', static_cast<char>(0xff)}) {
            std::string mutation = valid;
            mutation[at] = c;
            rejected(mutation);
        }
        if (at + 1 < valid.size()) {
            std::string mutation = valid;
            mutation[at] = '\n';
            rejected(mutation);
        }
    }
    rejected(valid + std::string(1, '\0'));
    // A success after failures replaces the sentinel and clears a stale error.
    roundtrip({42, 12, Descriptor::Web, "recovered.lsw"});
}
void filenames() {
    check(snapshot_filename(0).empty(), "zero ID must not name a snapshot");
    check(snapshot_filename(1) == "source-0000000000000001.lsw", "minimal snapshot spelling");
    check(snapshot_filename(UINT64_C(0x0123456789abcdef)) == "source-0123456789abcdef.lsw", "hex order/case");
    check(snapshot_filename(UINT64_MAX) == "source-ffffffffffffffff.lsw", "maximum snapshot spelling");
    check(basename(snapshot_filename(UINT64_MAX)), "snapshot must satisfy basename grammar");
    check(snapshot_filename(123) == snapshot_filename(123), "snapshot name is deterministic");
}
} // namespace

int main() {
    valid_cases();
    invalid_names_and_values();
    malformed_wire();
    filenames();
    std::printf("scene_source result=PASS checks=%u canonical_wire=1 output_preservation=1 no_io=1\n", checks);
}
