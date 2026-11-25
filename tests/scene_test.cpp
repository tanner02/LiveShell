/* Portable procedural background checks and optional PPM previews. GPL-3.0. */
#include "../src/liveshell_scene.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>

constexpr size_t bytes = liveshell_scene::width * liveshell_scene::height * 4;
using Frame = std::array<uint8_t, bytes>;
static void check(bool ok, const char* message) {
	if (!ok) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
static void guarded(int mode, double seconds) {
	std::array<uint8_t, bytes + 64> data;
	data.fill(0xa5);
	liveshell_scene::render(data.data() + 32, mode, seconds);
	check(std::all_of(data.begin(), data.begin() + 32, [](uint8_t v) { return v == 0xa5; }), "leading guard");
	check(std::all_of(data.end() - 32, data.end(), [](uint8_t v) { return v == 0xa5; }), "trailing guard");
	for (size_t i = 3; i < bytes; i += 4) check(data[32 + i] == 255, "opaque alpha");
}
int main(int argc, char** argv) {
	Frame a {}, b {}, previous {};
	const double times[] = {0.0, 2.5, -17.0, 1e100, -1e100,
	    std::numeric_limits<double>::max(), -std::numeric_limits<double>::max(),
	    std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(),
	    std::numeric_limits<double>::quiet_NaN()};
	for (int mode = -1; mode <= 4; ++mode) {
		for (double t : times) {
			guarded(mode, t);
			liveshell_scene::render(a.data(), mode, t);
			liveshell_scene::render(b.data(), mode, t);
			check(a == b, "deterministic frame");
		}
	}
	for (int mode = 1; mode <= 3; ++mode) {
		liveshell_scene::render(a.data(), mode, 2.5);
		liveshell_scene::render(b.data(), mode, 4.5);
		check(a != b, "animated frame");
		check(a != previous, "distinct modes");
		previous = a;
		if (argc > 1) {
			const std::string path = std::string(argv[1]) + "-" + std::to_string(mode) + ".ppm";
			FILE* f = std::fopen(path.c_str(), "wb");
			check(f != nullptr, "open preview");
			check(std::fprintf(f, "P6\n%d %d\n255\n", liveshell_scene::width, liveshell_scene::height) > 0, "preview header");
			for (size_t i = 0; i < bytes; i += 4) check(std::fwrite(a.data() + i, 1, 3, f) == 3, "preview pixels");
			check(std::fclose(f) == 0, "close preview");
		}
	}
	liveshell_scene::render(a.data(), 0, 0.0);
	for (int invalid : {-100, -1, 4, 100}) {
		liveshell_scene::render(b.data(), invalid, 14.0);
		check(a == b, "invalid modes use dark fallback");
	}
	for (int mode = 1; mode <= 3; ++mode) {
		const auto start = std::chrono::steady_clock::now();
		uint64_t checksum = 0;
		for (int frame = 0; frame < 120; ++frame) {
			liveshell_scene::render(a.data(), mode, frame / 30.0);
			for (size_t i = 0; i < bytes; i += 4) checksum += a[i];
		}
		const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		std::printf("mode %d: 120 frames, %.3f ms/frame (checksum %llu)\n", mode, ms / 120.0, static_cast<unsigned long long>(checksum));
	}
	liveshell_scene::render(nullptr, 1, 0.0);
	std::puts("All procedural scene checks passed.");
}
