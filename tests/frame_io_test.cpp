// POSIX host transport checks; all sockets remain local. GPL-3.0.
#include "../src/liveshell_frame_io.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

static void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "frame_io_test: %s\n", message);
        std::exit(1);
    }
}

struct SocketPair {
    int fd[2]{};
    SocketPair() {
        check(socketpair(AF_UNIX, SOCK_STREAM, 0, fd) == 0, "socketpair");
        for (int socket : fd) check(liveshell_frame::nonblocking(socket), "nonblocking pair");
    }
    ~SocketPair() { for (int socket : fd) close(socket); }
};

static uint64_t deadline(uint64_t duration = 2000000) {
    const auto now = liveshell_frame::monotonic_us();
    check(now != 0, "monotonic clock");
    return now + duration;
}

static void fragmented_read() {
    SocketPair pair;
    std::array<uint8_t, 257> source{}, received{};
    for (size_t i = 0; i < source.size(); ++i) source[i] = uint8_t(i * 37);
    std::thread writer([&] {
        for (size_t offset = 0; offset < source.size();) {
            const size_t count = std::min(size_t(7), source.size() - offset);
            check(liveshell_frame::transfer(pair.fd[1], source.data() + offset,
                  count, true, deadline()), "fragment write");
            offset += count;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    });
    const bool complete = liveshell_frame::transfer(pair.fd[0], received.data(),
                                                   received.size(), false, deadline());
    writer.join();
    check(complete && received == source, "fragmented read preserves bytes");
}

static void fragmented_write() {
    SocketPair pair;
    const int small_buffer = 4096;
    check(setsockopt(pair.fd[0], SOL_SOCKET, SO_SNDBUF, &small_buffer,
                     sizeof(small_buffer)) == 0, "small send buffer");
    std::vector<uint8_t> source(256 * 1024), received(source.size());
    for (size_t i = 0; i < source.size(); ++i) source[i] = uint8_t(i * 13 + 5);
    std::thread reader([&] {
        for (size_t offset = 0; offset < received.size();) {
            const size_t count = std::min(size_t(997), received.size() - offset);
            check(liveshell_frame::transfer(pair.fd[1], received.data() + offset,
                  count, false, deadline()), "fragment read");
            offset += count;
        }
    });
    const bool complete = liveshell_frame::transfer(pair.fd[0], source.data(),
                                                   source.size(), true, deadline());
    reader.join();
    check(complete && received == source, "partial writes preserve bytes");
}

static void buffered_eof() {
    SocketPair pair;
    std::array<uint8_t, 5> source{{1, 3, 5, 7, 9}}, received{};
    check(liveshell_frame::transfer(pair.fd[1], source.data(), source.size(),
                                   true, deadline()), "buffer before shutdown");
    check(shutdown(pair.fd[1], SHUT_WR) == 0, "shutdown write side");
    check(liveshell_frame::transfer(pair.fd[0], received.data(), received.size(),
                                   false, deadline()), "drain buffered bytes after SHUT_WR");
    check(received == source, "buffered EOF contents");
    uint8_t byte = 0;
    check(!liveshell_frame::transfer(pair.fd[0], &byte, 1, false, deadline()), "EOF fails");
}

static void partial_eof() {
    SocketPair pair;
    std::array<uint8_t, 3> source{{42, 43, 44}};
    std::array<uint8_t, 5> received{};
    check(liveshell_frame::transfer(pair.fd[1], source.data(), source.size(),
                                   true, deadline()), "partial EOF setup");
    check(shutdown(pair.fd[1], SHUT_WR) == 0, "partial EOF shutdown");
    check(!liveshell_frame::transfer(pair.fd[0], received.data(), received.size(),
                                    false, deadline()), "partial EOF rejects incomplete message");
    check(std::equal(source.begin(), source.end(), received.begin()), "partial EOF prefix");
}

static void deadlines() {
    SocketPair pair;
    uint8_t byte = 0;
    auto start = liveshell_frame::monotonic_us();
    check(!liveshell_frame::transfer(pair.fd[0], &byte, 1, false, start + 150000),
          "idle read deadline");
    auto elapsed = liveshell_frame::monotonic_us() - start;
    check(elapsed >= 100000 && elapsed < 3000000, "idle read bounded wait");

    const int small_buffer = 4096;
    check(setsockopt(pair.fd[0], SOL_SOCKET, SO_SNDBUF, &small_buffer,
                     sizeof(small_buffer)) == 0, "backpressure buffer");
    std::vector<uint8_t> bytes(8 * 1024 * 1024, 0xa5);
    start = liveshell_frame::monotonic_us();
    check(!liveshell_frame::transfer(pair.fd[0], bytes.data(), bytes.size(),
                                    true, start + 150000), "backpressure write deadline");
    elapsed = liveshell_frame::monotonic_us() - start;
    check(elapsed >= 100000 && elapsed < 3000000, "write has finite absolute deadline");
    check(recv(pair.fd[1], &byte, 1, 0) == 1 && byte == 0xa5,
          "write made partial progress before deadline");
    check(!liveshell_frame::transfer(pair.fd[0], &byte, 1, false,
                                    liveshell_frame::monotonic_us()), "expired deadline");
}

static void loopback_connect() {
    const int listener = socket(AF_INET, SOCK_STREAM, 0);
    check(listener >= 0, "loopback socket");
    auto address = liveshell_frame::loopback_address(0);
    check(bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0,
          "bind ephemeral loopback port");
    socklen_t length = sizeof(address);
    check(getsockname(listener, reinterpret_cast<sockaddr*>(&address), &length) == 0,
          "discover ephemeral port");
    check(address.sin_addr.s_addr == htonl(INADDR_LOOPBACK) && address.sin_port != 0,
          "loopback address and assigned port");
    // A bound, non-listening socket reserves the port without a listener race.
    check(liveshell_frame::connect_loopback(ntohs(address.sin_port), deadline()) == -1,
          "refused connect");
    check(listen(listener, 1) == 0, "listen");
    check(liveshell_frame::nonblocking(listener), "nonblocking listener");
    const int client = liveshell_frame::connect_loopback(ntohs(address.sin_port), deadline());
    check(client >= 0, "connect loopback success");
    check((fcntl(client, F_GETFL, 0) & O_NONBLOCK) != 0, "connected fd nonblocking");
    check(liveshell_frame::wait_fd(listener, POLLIN, deadline()), "connection queued");
    const int peer = accept(listener, nullptr, nullptr);
    check(peer >= 0, "accept local connection");
    check(liveshell_frame::nonblocking(peer), "nonblocking accepted fd");
    uint8_t sent = 91, received = 0;
    check(liveshell_frame::transfer(client, &sent, 1, true, deadline()), "TCP write");
    check(liveshell_frame::transfer(peer, &received, 1, false, deadline()) && received == sent,
          "TCP read");
    close(peer);
    close(client);
    close(listener);
}

int main() {
    // A regression that accidentally blocks a syscall must fail the test process.
    alarm(20);
    check(!liveshell_frame::nonblocking(-1), "invalid fd rejected");
    {
        SocketPair pair;
        const int before = fcntl(pair.fd[0], F_GETFL, 0);
        check((before & O_NONBLOCK) != 0, "nonblocking flag installed");
        check(liveshell_frame::nonblocking(pair.fd[0]) &&
              fcntl(pair.fd[0], F_GETFL, 0) == before, "nonblocking is idempotent");
    }
    fragmented_read();
    fragmented_write();
    buffered_eof();
    partial_eof();
    deadlines();
    loopback_connect();
    alarm(0);
    std::puts("frame_io_test: all checks passed");
}
