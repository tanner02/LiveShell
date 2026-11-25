#pragma once
// Ordinary loopback TCP transport. No network operations run on the UI thread.
#include <cerrno>
#include <cstddef>
#include <cstdint>
#if defined(LIVESHELL_PS5_OFFSCREEN_PROBE) || defined(LIVESHELL_PS5_FRAME_IO)
#include <cstdio>
#endif
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

namespace liveshell_frame {
inline uint64_t monotonic_us() {
    timespec ts{};
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return uint64_t(ts.tv_sec) * 1000000 + uint64_t(ts.tv_nsec) / 1000;
}
inline bool wait_fd(int fd, short events, uint64_t deadline) {
    for (;;) {
        const auto now = monotonic_us();
        if (!now || now >= deadline) return false;
        pollfd item{fd, events, 0};
        const auto remaining = (deadline - now + 999) / 1000;
        const int result = poll(&item, 1, int(remaining > 1000 ? 1000 : remaining));
        if (result < 0 && errno == EINTR) continue;
        if (result < 0 || (item.revents & (POLLERR | POLLNVAL))) return false;
        // A peer can close its write side after sending the final buffered bytes.
        if (result > 0 && (item.revents & events)) return true;
        if (item.revents & POLLHUP) return false;
    }
}
inline bool transfer(int fd, void* buffer, size_t size, bool writing, uint64_t deadline) {
    auto* bytes = static_cast<uint8_t*>(buffer);
    size_t offset = 0;
    while (offset < size) {
        if (!wait_fd(fd, writing ? POLLOUT : POLLIN, deadline)) return false;
#ifdef MSG_NOSIGNAL
        constexpr int flags = MSG_NOSIGNAL;
#else
        constexpr int flags = 0;
#endif
        const auto count = writing ? send(fd, bytes + offset, size - offset, flags) :
                                     recv(fd, bytes + offset, size - offset, 0);
        if (count < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
        if (count <= 0) return false;
        offset += size_t(count);
    }
    return true;
}
inline bool nonblocking(int fd) {
#if defined(LIVESHELL_PS5_OFFSCREEN_PROBE) || defined(LIVESHELL_PS5_FRAME_IO)
    // Sony's upstream WebKit PlayStation port uses this socket option instead
    // of fcntl. Our native title returned EACCES for F_SETFL and FIONBIO.
    // WebKit/WTF/playstation/UniStdExtrasPlayStation.cpp, fa48a642a510403b15396bea6a91eeef5099c54d.
    // PS5 constant: darkxex/ProsperoStore src/net/curl_request.cpp, 077bba2074ba1c4fe14c614c287a71f76e40a03b.
    constexpr int native_so_nbio = 0x1200;
    int enabled = 0, actual = -1;
    socklen_t size = sizeof(actual);
    int set = setsockopt(fd, SOL_SOCKET, native_so_nbio, &enabled, sizeof(enabled));
    int get = set == 0 ? getsockopt(fd, SOL_SOCKET, native_so_nbio, &actual, &size) : -1;
    if (set != 0 || get != 0 || size != sizeof(actual) || actual != 0) {
        std::printf("frame_io blocking check set=%d get=%d value=%d size=%u errno=%d\n",
                    set, get, actual, unsigned(size), errno);
        return false;
    }
    enabled = 1; actual = 0; size = sizeof(actual);
    set = setsockopt(fd, SOL_SOCKET, native_so_nbio, &enabled, sizeof(enabled));
    get = set == 0 ? getsockopt(fd, SOL_SOCKET, native_so_nbio, &actual, &size) : -1;
    // Native getsockopt returns the enabled state bit (observed 256), not 1.
    if (set != 0 || get != 0 || size != sizeof(actual) || actual == 0) {
        std::printf("frame_io nonblocking set=%d get=%d value=%d size=%u errno=%d\n",
                    set, get, actual, unsigned(size), errno);
        return false;
    }
    std::printf("frame_io nonblocking verified=1 enabled_value=%d\n", actual);
#else
    const int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) return false;
#endif
#if defined(SO_NOSIGPIPE) && !defined(MSG_NOSIGNAL)
    const int one = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one)) != 0) return false;
#endif
    return true;
}
inline sockaddr_in loopback_address(uint16_t port) {
    sockaddr_in address{};
#if defined(__FreeBSD__)
    address.sin_len = sizeof(address);
#endif
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return address;
}
inline int connect_loopback(uint16_t port, uint64_t deadline) {
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    if (!nonblocking(fd)) { close(fd); return -1; }
    const auto address = loopback_address(port);
    if (connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        if (errno != EINPROGRESS || !wait_fd(fd, POLLOUT, deadline)) { close(fd); return -1; }
        int error = 0;
        socklen_t size = sizeof(error);
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size) != 0 || error != 0) { close(fd); return -1; }
    }
    return fd;
}
} // namespace liveshell_frame
