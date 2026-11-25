#include "../src/liveshell_blur3.hpp"
#include <algorithm>
#include <array>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <vector>

using Bytes = std::vector<std::uint8_t>;
using liveshell_blur3::Axis;
static unsigned checks = 0, cases = 0;
static std::uint64_t channels = 0;
static std::array<bool, 6> distinguished {};
static void check(bool yes, const char* why) {
    ++checks;
    if (!yes) { std::fprintf(stderr, "precise_blur3 FAIL %s\n", why); std::abort(); }
}
// Independent integer oracle uses a weight loop and explicit coordinate mapping,
// with quotient/remainder rounding. It never invokes production detail/apply.
static Bytes oracle(const Bytes& source, int width, int height, bool vertical, bool wrap = false, bool wrongKernel = false) {
    Bytes result(source.size());
    const unsigned weights[3] = {1, wrongKernel ? 1u : 2u, 1};
    const unsigned divisor = wrongKernel ? 3 : 4;
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) for (int c = 0; c < 4; ++c) {
        unsigned sum = 0;
        for (int k = 0; k < 3; ++k) {
            int sx = x + (vertical ? 0 : k - 1), sy = y + (vertical ? k - 1 : 0);
            if (wrap) { sx = (sx + width) % width; sy = (sy + height) % height; }
            else { sx = std::clamp(sx, 0, width - 1); sy = std::clamp(sy, 0, height - 1); }
            sum += weights[k] * source[(std::size_t(sy) * width + sx) * 4 + c];
        }
        const unsigned rounded = sum / divisor + (2 * (sum % divisor) >= divisor ? 1 : 0);
        result[(std::size_t(y) * width + x) * 4 + c] = static_cast<std::uint8_t>(rounded);
    }
    return result;
}
static Bytes unquantizedIntermediate(const Bytes& source, int width, int height) {
    Bytes result(source.size());
    const unsigned weights[3] = {1, 2, 1};
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) for (int c = 0; c < 4; ++c) {
        unsigned sum = 0;
        for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx)
            sum += weights[dy + 1] * weights[dx + 1] * source[(std::size_t(std::clamp(y + dy, 0, height - 1)) * width + std::clamp(x + dx, 0, width - 1)) * 4 + c];
        result[(std::size_t(y) * width + x) * 4 + c] = static_cast<std::uint8_t>((sum + 8) / 16);
    }
    return result;
}
static void compare(const Bytes& actual, const Bytes& expected, const char* why) {
    check(actual.size() == expected.size(), "comparison exact byte count");
    channels += actual.size();
    check(actual == expected, why);
}
static void exercise(const Bytes& source, int width, int height) {
    ++cases;
    const auto saved = source;
    const auto horizontal = oracle(source, width, height, false);
    const auto vertical = oracle(source, width, height, true);
    const auto final = oracle(horizontal, width, height, true);
    Bytes out(source.size(), 0x5a), temp(source.size(), 0xa5);
    const char* error = "old error";
    check(liveshell_blur3::pass(source.data(), source.size(), out.data(), out.size(), width, height, Axis::Horizontal, error) && !error, "horizontal success clears error");
    compare(out, horizontal, "horizontal exact all RGBA");
    check(liveshell_blur3::pass(source.data(), source.size(), out.data(), out.size(), width, height, Axis::Vertical, error), "vertical pass");
    compare(out, vertical, "vertical exact all RGBA");
    check(liveshell_blur3::two_pass(source.data(), source.size(), temp.data(), temp.size(), out.data(), out.size(), width, height, error) && !error, "two pass");
    compare(temp, horizontal, "quantized horizontal intermediate exact"); compare(out, final, "two pass final exact all RGBA");
    check(source == saved, "disjoint API preserves input");
    Bytes inPlace = source;
    check(liveshell_blur3::two_pass(inPlace.data(), inPlace.size(), temp.data(), temp.size(), inPlace.data(), inPlace.size(), width, height, error), "exact output-input alias supported");
    compare(inPlace, final, "aliased two pass exact");
    Bytes guarded(source.size() + 2, 0xcd);
    check(liveshell_blur3::pass(source.data(), source.size(), guarded.data() + 1, source.size(), width, height, Axis::Horizontal, error), "unaligned guarded destination");
    check(guarded.front() == 0xcd && guarded.back() == 0xcd, "no writes beyond exact extent");
    check(std::equal(horizontal.begin(), horizontal.end(), guarded.begin() + 1), "guarded bytes exact");
    const std::array<Bytes, 6> mutants = {vertical, oracle(vertical, width, height, false), oracle(horizontal, width, height, false),
        unquantizedIntermediate(source, width, height), oracle(oracle(source, width, height, false, true), width, height, true, true),
        oracle(oracle(source, width, height, false, false, true), width, height, true, false, true)};
    for (std::size_t i = 0; i < mutants.size(); ++i) distinguished[i] = distinguished[i] || mutants[i] != final;
}
static void positives() {
    std::uint32_t random = 0x12345678;
    for (const auto extent : {std::pair<int,int>{1,1}, {1,9}, {11,1}, {3,5}, {8,3}, {17,9}, {64,32}}) {
        const int w = extent.first, h = extent.second;
        for (unsigned pattern = 0; pattern < 8; ++pattern) {
            Bytes source(std::size_t(w) * h * 4);
            for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) for (int c = 0; c < 4; ++c) {
                random ^= random << 13; random ^= random >> 17; random ^= random << 5;
                const unsigned value = pattern == 0 ? 73 : pattern == 1 ? unsigned(x * 19 + y * 31 + c * 53) :
                    pattern == 2 ? (x == w/2 && y == h/2 ? 255u : 0u) : pattern == 3 ? (x == 0 && y == 0 ? 255u : 0u) :
                    pattern == 4 ? (x == 0 || y == h-1 ? 255u : 0u) : pattern == 5 ? random % 4 : random % 256;
                source[(std::size_t(y) * w + x) * 4 + c] = static_cast<std::uint8_t>(pattern == 7 && c == 3 ? 0 : value);
            }
            exercise(source, w, h);
        }
    }
    for (bool saw : distinguished) check(saw, "oracle distinguishes skipped/swapped/duplicated/no-quantization/wrap/wrong-kernel mutation");
    Bytes impulse(3 * 3 * 4); for (unsigned c = 0; c < 4; ++c) impulse[16 + c] = 255;
    const auto blurred = oracle(oracle(impulse, 3, 3, false), 3, 3, true);
    const unsigned expected[9] = {16,32,16,32,64,32,16,32,16};
    for (unsigned pixel = 0; pixel < 9; ++pixel) for (unsigned c = 0; c < 4; ++c) check(blurred[pixel * 4 + c] == expected[pixel], "hand-computed center impulse");
    // Exercise accepted maximum extent without building a second giant oracle.
    const std::size_t n = std::size_t(2048) * 2048 * 4;
    Bytes large(n, 231), output(n, 0); const char* error = nullptr;
    check(liveshell_blur3::pass(large.data(), n, output.data(), n, 2048, 2048, Axis::Vertical, error), "max2048 square accepted");
    check(output == large, "maximum constant exact"); channels += n;
}
static void negatives() {
    constexpr std::size_t n = 24;
    Bytes input(80, 17), temp(80, 29), output(80, 41);
    const auto originalInput = input, originalTemp = temp, originalOutput = output;
    const char* error = nullptr;
    auto rejected = [&](bool status) {
        check(!status && error, "invalid input rejected with static reason");
        check(input == originalInput && temp == originalTemp && output == originalOutput, "invalid call preserves every buffer");
    };
    auto single = [&](const std::uint8_t* src, std::size_t sn, std::uint8_t* dst, std::size_t dn, int w, int h, Axis axis) {
        error = nullptr; rejected(liveshell_blur3::pass(src,sn,dst,dn,w,h,axis,error));
    };
    single(nullptr,n,output.data(),n,3,2,Axis::Horizontal); single(input.data(),n,nullptr,n,3,2,Axis::Horizontal);
    for (const auto extent : {std::pair<int,int>{0,2}, {-1,2}, {3,0}, {3,-1}, {2049,2}, {3,2049}, {INT_MAX,INT_MAX}})
        single(input.data(),n,output.data(),n,extent.first,extent.second,Axis::Horizontal);
    single(input.data(),n-1,output.data(),n,3,2,Axis::Horizontal); single(input.data(),n+1,output.data(),n,3,2,Axis::Horizontal);
    single(input.data(),n,output.data(),n-1,3,2,Axis::Horizontal); single(input.data(),n,output.data(),n+1,3,2,Axis::Horizontal);
    single(input.data(),n,output.data(),n,3,2,static_cast<Axis>(99));
    single(input.data(),n,input.data(),n,3,2,Axis::Horizontal);
    single(input.data(),n,input.data()+1,n,3,2,Axis::Horizontal); single(input.data()+1,n,input.data(),n,3,2,Axis::Vertical);
    const auto nearEnd = std::numeric_limits<std::uintptr_t>::max()-3;
    single(reinterpret_cast<const std::uint8_t*>(nearEnd),n,output.data(),n,3,2,Axis::Horizontal);
    single(input.data(),n,reinterpret_cast<std::uint8_t*>(nearEnd),n,3,2,Axis::Horizontal);
    auto chain = [&](const std::uint8_t* src, std::size_t sn, std::uint8_t* scratch, std::size_t tn, std::uint8_t* out, std::size_t on, int w=3, int h=2) {
        error = nullptr; rejected(liveshell_blur3::two_pass(src,sn,scratch,tn,out,on,w,h,error));
    };
    chain(nullptr,n,temp.data(),n,output.data(),n); chain(input.data(),n,nullptr,n,output.data(),n); chain(input.data(),n,temp.data(),n,nullptr,n);
    chain(input.data(),n-1,temp.data(),n,output.data(),n); chain(input.data(),n,temp.data(),n+1,output.data(),n); chain(input.data(),n,temp.data(),n,output.data(),n-1);
    chain(input.data(),n,temp.data(),n,output.data(),n,2049,2);
    chain(input.data(),n,input.data(),n,output.data(),n); chain(input.data(),n,input.data()+1,n,output.data(),n);
    chain(input.data(),n,temp.data(),n,temp.data(),n); chain(input.data(),n,temp.data(),n,temp.data()+1,n);
    chain(input.data(),n,temp.data(),n,input.data()+1,n); chain(input.data()+1,n,temp.data(),n,input.data(),n);
    chain(input.data(),n,reinterpret_cast<std::uint8_t*>(nearEnd),n,output.data(),n);
    chain(reinterpret_cast<const std::uint8_t*>(nearEnd),n,temp.data(),n,output.data(),n);
    chain(input.data(),n,temp.data(),n,reinterpret_cast<std::uint8_t*>(nearEnd),n);
}
int main() {
    static_assert(noexcept(liveshell_blur3::pass(nullptr,0,nullptr,0,0,0,Axis::Horizontal,*static_cast<const char**>(nullptr))));
    positives(); negatives();
    std::printf("precise_blur3 PASS cases=%u checks=%u exact_RGBA_channels=%llu mutant_classes=6 allocation_free_api=1\n", cases, checks, static_cast<unsigned long long>(channels));
}
