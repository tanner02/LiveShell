#include "../src/liveshell_content_request.hpp"
#include <array>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <regex>
#include <system_error>
#include <vector>

using liveshell_content_request::Request;
namespace {
unsigned checks = 0, wireCases = 0, acceptedPrefixes = 0;
void check(bool ok, const char* message) {
    ++checks;
    if (!ok) { std::fprintf(stderr, "content_request: %s\n", message); std::abort(); }
}
bool same(const Request& a, const Request& b) {
    return a.name == b.name && a.revision == b.revision && a.source == b.source;
}
Request sentinel() { return {"Keep_this.lsw", 77, 88}; }
bool number(const std::string& text, std::uint64_t& out) {
    const auto result = std::from_chars(text.data(), text.data() + text.size(), out);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}
bool reference(const std::string& wire, Request& out) {
    if (wire.size() > 124) return false;
    static const std::regex shape("(-|[A-Za-z0-9_-]{1,76}\\.lsw) ([1-9][0-9]*)(?: (0|[1-9][0-9]*))?\n?");
    std::smatch match;
    if (!std::regex_match(wire, match, shape)) return false;
    std::uint64_t revision = 0, source = 0;
    if (!number(match[2], revision) || (match[3].matched && !number(match[3], source))) return false;
    const std::string name = match[1] == "-" ? "" : match[1].str();
    if (name.empty() && source != 0) return false;
    out = {name, revision, source}; return true;
}
bool wireCase(const std::string& wire) {
    ++wireCases;
    Request expected, out = sentinel(); const auto before = out;
    std::string error = "old error";
    const bool want = reference(wire, expected);
    const bool got = liveshell_content_request::parse(wire.data(), wire.size(), out, error);
    check(got == want, "helper/reference grammar disagreement");
    if (!got) {
        check(same(out, before) && !error.empty(), "parse failure must preserve output and explain");
        return false;
    }
    check(same(out, expected) && error.empty(), "parse fields/error clearing");
    std::string encoded = "replace output";
    check(liveshell_content_request::encode(out, encoded, error) && error.empty(), "encode parsed request");
    const auto canonical = (out.name.empty() ? std::string("-") : out.name) + " " +
        std::to_string(out.revision) + " " + std::to_string(out.source) + "\n";
    check(encoded == canonical && encoded.size() <= 124, "canonical three-field output");
    Request again; error = "stale error";
    check(liveshell_content_request::parse(encoded.data(), encoded.size(), again, error) &&
          same(again, out) && error.empty(), "canonical roundtrip");
    return true;
}
void validRequest(const Request& input) {
    const auto original = input;
    std::string output = "replace", error = "old";
    check(liveshell_content_request::encode(input, output, error) && error.empty(), "valid request encoding");
    check(same(input, original), "encode input immutability");
    check(wireCase(output), "encoded canonical request accepted");
    output.pop_back(); check(wireCase(output), "stripped canonical request accepted");
}
void invalidRequest(const Request& input) {
    const auto original = input;
    std::string output = "preserve output", error = "old";
    check(!liveshell_content_request::encode(input, output, error), "invalid request encoding rejected");
    check(output == "preserve output" && !error.empty() && same(input, original), "failed encoding preservation");
}
void boundaries() {
    const std::string longest = std::string(76, 'A') + ".lsw";
    for (const auto revision : std::array<std::uint64_t, 4>{1, 10, UINT64_C(1) << 63, UINT64_MAX}) {
        validRequest({"", revision, 0});
        for (const auto source : std::array<std::uint64_t, 5>{0, 1, 10, UINT64_C(1) << 63, UINT64_MAX})
            for (const auto& name : {std::string("a.lsw"), std::string("A_9-.lsw"), longest})
                validRequest({name, revision, source});
    }
    std::string wire, error;
    check(liveshell_content_request::encode({longest, UINT64_MAX, UINT64_MAX}, wire, error) && wire.size() == 123,
          "maximum new form is 123 bytes including newline");
    const std::string legacy = longest + " 18446744073709551615\n";
    check(legacy.size() == 102 && wireCase(legacy), "maximum legacy form");
    check(wireCase("- 1\n") && wireCase("- 1") && wireCase("- 1 0\n") && wireCase("- 1 0"), "empty legacy/new forms");
    for (std::size_t length = 1; length <= 76; ++length) validRequest({std::string(length, 'z') + ".lsw", 9, 3});
}
void invalidValues() {
    invalidRequest({"a.lsw", 0, 0}); invalidRequest({"", 0, 0});
    invalidRequest({"", 1, 1}); invalidRequest({"", 1, UINT64_MAX});
    const std::vector<std::string> names{"-", "a.LSW", ".lsw", "a.lsw.lsw", "../a.lsw", "/a.lsw",
        "a/b.lsw", "a\\b.lsw", "a b.lsw", "a.b.lsw", "C:a.lsw", "a%2fb.lsw", "a+.lsw",
        std::string("a\0b.lsw", 7), "\xc3\xa9.lsw", std::string(77, 'a') + ".lsw"};
    for (const auto& name : names) {
        invalidRequest({name, 1, 0});
        // Literal Request.name="-" is invalid, but the wire token is the
        // explicitly supported representation of an empty name.
        check(wireCase(name + " 1 0\n") == (name == "-"), "wire basename or empty sentinel");
    }
    const std::vector<std::string> malformed{"", "\n", "-", "a.lsw", "a.lsw\n", "a.lsw 0", "a.lsw 00 0",
        "a.lsw 01 0", "a.lsw +1 0", "a.lsw -1 0", "a.lsw 1.0 0", "a.lsw 1x 0",
        "a.lsw 18446744073709551616 0", "a.lsw 999999999999999999999999 0",
        "a.lsw 1 00", "a.lsw 1 01", "a.lsw 1 +0", "a.lsw 1 -1", "a.lsw 1 1.0",
        "a.lsw 1 18446744073709551616", "a.lsw 1 source", "- 1 1", "- 1 18446744073709551615",
        " a.lsw 1 0", "a.lsw  1 0", "a.lsw 1  0", "a.lsw 1 0 ", "a.lsw 1 ",
        "a.lsw 1 0 0", "a.lsw 1 0 extra", "a.lsw 1 0\r\n", "a.lsw 1 0\n\n", "a.lsw\t1 0\n"};
    for (const auto& wire : malformed) check(!wireCase(wire), "explicit malformed request rejected");
    Request out = sentinel(); const auto before = out; std::string error;
    check(!liveshell_content_request::parse(nullptr, 0, out, error) && same(out, before), "null/zero input");
    check(!liveshell_content_request::parse(nullptr, 5, out, error) && same(out, before), "null/nonzero input");
    const char tiny = '-';
    check(!liveshell_content_request::parse(&tiny, 125, out, error) && same(out, before), "oversize rejected before reading tiny buffer");
    check(!wireCase(std::string(123, 'a') + "\n"), "124-byte input bounded but invalid");
    check(!wireCase(std::string(124, 'a') + "\n"), "125-byte input oversized");
}
void truncationsAndMutations() {
    const std::string longest = std::string(76, 'A') + ".lsw";
    for (const auto& wire : {std::string("a.lsw 123 456\n"), std::string("- 123 0\n"),
            longest + " 18446744073709551615 18446744073709551615\n", longest + " 18446744073709551615\n"}) {
        // A prefix can itself be a legal stripped or legacy request. Required
        // compatibility makes universal truncation rejection impossible.
        for (std::size_t length = 0; length < wire.size(); ++length)
            if (wireCase(wire.substr(0, length))) ++acceptedPrefixes;
        for (std::size_t at = 0; at < wire.size(); ++at) {
            for (const char c : std::array<char, 7>{'\0', '\r', '\t', '\v', '\x1f', '\x7f', static_cast<char>(0xff)}) {
                auto mutation = wire; mutation[at] = c; check(!wireCase(mutation), "control mutation rejected");
            }
            if (at + 1 < wire.size()) { auto mutation = wire; mutation[at] = '\n'; check(!wireCase(mutation), "embedded newline rejected"); }
        }
        check(!wireCase(wire + std::string(1, '\0')), "appended NUL rejected");
    }
    check(acceptedPrefixes > 0, "legacy/stripped truncation semantics explicitly exercised");
    validRequest({"Recovery.lsw", UINT64_MAX, UINT64_MAX});
}
} // namespace
int main() {
    boundaries(); invalidValues(); truncationsAndMutations();
    std::printf("content_request result=PASS checks=%u wire_cases=%u accepted_grammar_prefixes=%u max_new_bytes=123 input_cap=124\n",
                checks, wireCases, acceptedPrefixes);
}
