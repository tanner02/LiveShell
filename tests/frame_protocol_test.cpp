#include "../src/liveshell_frame_protocol.hpp"
#include <array>
#include <cassert>
#include <cstdio>
#include <limits>
#include <vector>

using namespace liveshell_frame;
using Header = std::array<std::uint8_t, 32>;

// Independent wire vectors: sequence 0x12345678, 640x360, active_us 0x0102030405.
const Header request_wire = {
    0x4c,0x53,0x52,0x51, 1,0,32,0, 0x78,0x56,0x34,0x12, 0x80,2,0x68,1,
    5,4,3,2,1,0,0,0, 1,0,0,0, 0,0,0,0};
// 640 * 360 * 4 = 921600 = 0x000e1000.
const Header response_wire = {
    0x4c,0x53,0x52,0x50, 1,0,32,0, 0x78,0x56,0x34,0x12, 0x80,2,0x68,1,
    0,0x10,0x0e,0, 1,0,0,0, 0,0,0,0, 0,0,0,0};

bool same(const Request& a, const Request& b) {
    return a.sequence == b.sequence && a.width == b.width && a.height == b.height &&
           a.active_us == b.active_us && a.mode == b.mode;
}
bool same(const Response& a, const Response& b) {
    return a.sequence == b.sequence && a.width == b.width && a.height == b.height &&
           a.frame_bytes == b.frame_bytes && a.format == b.format && a.status == b.status;
}
void reject_request(const Header& wire) {
    Request out{99, 320, 180, 42, 1};
    const Request before = out;
    assert(!decode_request(wire.data(), wire.size(), out));
    assert(same(out, before));
}
void reject_response(const Header& wire) {
    Response out{99, 320, 180, 230400, 1, 0};
    const Response before = out;
    assert(!decode_response(wire.data(), wire.size(), out));
    assert(same(out, before));
}

int main() {
    static_assert(request_size == 32 && response_size == 32);
    static_assert(max_frame_bytes == 8294400);
    const Request request{0x12345678, 640, 360, UINT64_C(0x0102030405), 1};
    const Response response{0x12345678, 640, 360, 921600, 1, 0};
    Header encoded{};
    Request decoded{};
    Response reply{};
    assert(encode_request(request, encoded.data(), encoded.size()) && encoded == request_wire);
    assert(decode_request(request_wire.data(), request_wire.size(), decoded) && same(request, decoded));
    assert(encode_response(response, encoded.data(), encoded.size()) && encoded == response_wire);
    assert(decode_response(response_wire.data(), response_wire.size(), reply) && same(response, reply));
    assert(response_matches(reply, request));

    // Exact-size allocations ensure sanitizers detect speculative reads on fragments.
    for (std::size_t n = 0; n < 32; ++n) {
        const std::vector<std::uint8_t> rq(request_wire.begin(), request_wire.begin() + n);
        const std::vector<std::uint8_t> rp(response_wire.begin(), response_wire.begin() + n);
        decoded = request; reply = response;
        assert(!decode_request(rq.data(), n, decoded) && same(decoded, request));
        assert(!decode_response(rp.data(), n, reply) && same(reply, response));
        encoded.fill(0xa5); const Header before = encoded;
        assert(!encode_request(request, encoded.data(), n) && encoded == before);
        assert(!encode_response(response, encoded.data(), n) && encoded == before);
    }
    assert(!decode_request(nullptr, 32, decoded));
    assert(!decode_response(nullptr, 32, reply));
    assert(!encode_request(request, nullptr, 32));
    assert(!encode_response(response, nullptr, 32));
    assert(!decode_request(request_wire.data(), 33, decoded));
    assert(!decode_response(response_wire.data(), 33, reply));
    assert(!encode_request(request, encoded.data(), 33));
    assert(!encode_response(response, encoded.data(), 33));

    for (const unsigned offset : {0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 28u, 29u, 30u, 31u}) {
        auto rq = request_wire; auto rp = response_wire;
        rq[offset] ^= 0x80; rp[offset] ^= 0x80;
        reject_request(rq); reject_response(rp);
    }
    for (const unsigned offset : {8u, 9u, 10u, 11u}) {
        auto rq = request_wire; auto rp = response_wire;
        for (unsigned i = 8; i < 12; ++i) rq[i] = rp[i] = 0;
        reject_request(rq); reject_response(rp);
        rq[offset] = rp[offset] = 1;
        assert(decode_request(rq.data(), 32, decoded));
        assert(decode_response(rp.data(), 32, reply));
    }
    for (const unsigned offset : {12u, 13u, 14u, 15u}) {
        auto rq = request_wire; auto rp = response_wire;
        rq[offset] ^= 1; rp[offset] ^= 1;
        reject_request(rq); reject_response(rp);
    }
    for (const unsigned offset : {24u, 25u, 26u, 27u}) {
        auto rq = request_wire; rq[offset] ^= 2; reject_request(rq);
        auto rp = response_wire; rp[offset] = 3; reject_response(rp);
    }
    for (const unsigned offset : {16u, 17u, 18u, 19u, 20u, 21u, 22u, 23u}) {
        auto rp = response_wire; rp[offset] ^= 0x80; reject_response(rp);
    }

    const std::uint16_t widths[]{320, 640, 1280, 1920};
    const std::uint16_t heights[]{180, 360, 720, 1080};
    const std::uint32_t counts[]{230400, 921600, 3686400, 8294400};
    for (unsigned i = 0; i < 4; ++i) {
        Request rq{1, widths[i], heights[i], UINT64_C(604800000000), 1};
        Response rp{1, widths[i], heights[i], counts[i], 1, 0};
        assert(valid_request(rq) && valid_response(rp) && response_matches(rp, rq));
        assert(encode_request(rq, encoded.data(), 32) && decode_request(encoded.data(), 32, decoded));
        assert(same(rq, decoded));
        assert(encode_response(rp, encoded.data(), 32) && decode_response(encoded.data(), 32, reply));
        assert(same(rp, reply));
        rq.active_us = 0; assert(valid_request(rq));
        rq.active_us = UINT64_C(604800000001); assert(!valid_request(rq));
        assert(!encode_request(rq, encoded.data(), 32));
        rq.active_us = std::numeric_limits<std::uint64_t>::max(); assert(!valid_request(rq));
        rp.frame_bytes = std::numeric_limits<std::uint32_t>::max(); assert(!valid_response(rp));
        assert(!encode_response(rp, encoded.data(), 32));
    }
    auto huge_time = request_wire;
    for (unsigned i = 16; i < 24; ++i) huge_time[i] = 0xff;
    reject_request(huge_time);
    auto overflow = response_wire;
    for (unsigned i = 12; i < 20; ++i) overflow[i] = 0xff;
    reject_response(overflow);
    Request bad_request = request; bad_request.width = 65535; bad_request.height = 65535;
    assert(!valid_request(bad_request));
    Response bad_response = response; bad_response.width = 65535; bad_response.height = 65535;
    assert(!valid_response(bad_response));

    for (std::uint32_t status : {1u, 2u}) {
        Response error = response; error.status = status; error.frame_bytes = 0;
        auto wire = response_wire;
        wire[16] = wire[17] = wire[18] = wire[19] = 0; wire[24] = static_cast<std::uint8_t>(status);
        assert(valid_response(error) && response_matches(error, request));
        assert(encode_response(error, encoded.data(), 32) && encoded == wire);
        assert(decode_response(wire.data(), 32, reply) && same(error, reply));
        error.frame_bytes = 921600; assert(!valid_response(error));
        wire[16] = 1; reject_response(wire);
    }
    bad_response = response; bad_response.sequence++; assert(!response_matches(bad_response, request));
    bad_response = {request.sequence, 320, 180, 230400, 1, 0};
    assert(!response_matches(bad_response, request));
    bad_response = response; bad_response.height = 180; assert(!response_matches(bad_response, request));
    bad_response = response; bad_response.frame_bytes = 0; assert(!valid_response(bad_response));
    assert(!response_matches(bad_response, request));
    std::puts("frame_protocol_test: passed");
}
