// Bounded on-console transport/pixel oracle; no desktop rendering dependency.
#include "../../src/liveshell_frame_protocol.hpp"
#include "../../src/liveshell_frame_io.hpp"
#include <cstdio>
#include <cstdlib>

#ifndef LS_FRAME_CLIENT_WIDTH
#define LS_FRAME_CLIENT_WIDTH 1920
#endif
#ifndef LS_FRAME_CLIENT_HEIGHT
#define LS_FRAME_CLIENT_HEIGHT 1080
#endif
#ifndef LS_FRAME_CLIENT_COUNT
#define LS_FRAME_CLIENT_COUNT 4
#endif

int main() {
    using namespace liveshell_frame;
    Request request{1, LS_FRAME_CLIENT_WIDTH, LS_FRAME_CLIENT_HEIGHT, 0, 1};
    if (!valid_request(request) || LS_FRAME_CLIENT_COUNT < 1 || LS_FRAME_CLIENT_COUNT > 120) return 2;
    const auto start = monotonic_us();
    if (!start) return 2;
    const int fd = connect_loopback(9052, start + 3000000);
    if (fd < 0) { std::printf("frame_client result=FAIL stage=connect errno=%d\n", errno); return 2; }
    const auto capacity = uint32_t(request.width) * uint32_t(request.height) * 4;
    auto* pixels = static_cast<uint8_t*>(std::malloc(capacity));
    if (!pixels) { close(fd); return 2; }
    bool okay = true;
    uint64_t checked = 0, completed = 0;
    for (unsigned frame = 0; frame < LS_FRAME_CLIENT_COUNT && okay; ++frame) {
        request.sequence = frame + 1;
        request.active_us = uint64_t(frame) * 500000;
        uint8_t header[request_size]{};
        const auto deadline = monotonic_us() + 15000000;
        if (!encode_request(request, header, sizeof(header)) ||
            !transfer(fd, header, sizeof(header), true, deadline) ||
            !transfer(fd, header, response_size, false, deadline)) {
            std::printf("frame_client failure=transfer seq=%u errno=%d\n", request.sequence, errno);
            okay = false; break;
        }
        Response response{};
        if (!decode_response(header, sizeof(header), response) || !response_matches(response, request) ||
            response.status != 0 || response.frame_bytes != capacity ||
            !transfer(fd, pixels, response.frame_bytes, false, deadline)) {
            std::printf("frame_client failure=response seq=%u\n", request.sequence);
            okay = false; break;
        }
        // Independent integer oracle in consumer top-left coordinates.
        for (unsigned y = 0; y < request.height && okay; ++y) {
            for (unsigned x = 0; x < request.width; ++x) {
                const auto* pixel = pixels + (size_t(y) * request.width + x) * 4;
                ++checked;
                if (pixel[0] != (x >= request.width / 2 ? 255 : 0) ||
                    pixel[1] != (y < request.height / 2 ? 255 : 0) ||
                    pixel[2] != (frame % 2 ? 255 : 0) || pixel[3] != 255) {
                    std::printf("frame_client failure=pixel seq=%u x=%u y=%u rgba=%u,%u,%u,%u\n",
                        request.sequence, x, y, pixel[0], pixel[1], pixel[2], pixel[3]);
                    okay = false; break;
                }
            }
        }
        if (okay) ++completed;
    }
    std::free(pixels); close(fd);
    std::printf("frame_client result=%s dimensions=%ux%u frames=%llu pixel_checks=%llu elapsed_ms=%llu\n",
        okay ? "PASS" : "FAIL", request.width, request.height,
        static_cast<unsigned long long>(completed), static_cast<unsigned long long>(checked),
        static_cast<unsigned long long>((monotonic_us() - start) / 1000));
    std::fflush(stdout);
    return okay ? 0 : 1;
}
