/*
 * liveshell_scene.hpp — LiveShell's portable procedural backgrounds. GPL-3.0.
 * Pixels are generated locally; the caller owns presentation and frame pacing.
 */
#pragma once
#include <cmath>
#include <cstdint>

namespace liveshell_scene {
constexpr int width = 320, height = 180;
enum Mode { Off = 0, Aurora = 1, Waves = 2, Starfield = 3 };

namespace detail {
inline uint8_t channel(float x) {
	return static_cast<uint8_t>(x < 0.0f ? 0.0f : x > 255.0f ? 255.0f : x);
}
inline uint32_t hash(uint32_t x) {
	x ^= x >> 16; x *= 0x7feb352du;
	x ^= x >> 15; x *= 0x846ca68bu;
	return x ^ (x >> 16);
}
inline float unit(uint32_t x) { return static_cast<float>(hash(x) & 65535u) / 65536.0f; }
inline void add(uint8_t* rgba, int x, int y, float r, float g, float b) {
	if (x < 0 || x >= width || y < 0 || y >= height) return;
	uint8_t* p = rgba + (y * width + x) * 4;
	p[0] = channel(p[0] + r); p[1] = channel(p[1] + g); p[2] = channel(p[2] + b);
}
} // namespace detail

// Exactly width * height opaque RGBA pixels; no persistent state or allocation.
inline void render(uint8_t* rgba, int mode, double seconds) {
	if (rgba == nullptr) return;
	// Bound all subsequent float arithmetic, including calls with DBL_MAX or NaN.
	const float t = std::isfinite(seconds) ? static_cast<float>(std::fmod(seconds, 4096.0)) : 0.0f;
	float curve[3][width] {}, shimmer[width] {};
	if (mode == Aurora || mode == Waves) {
		for (int x = 0; x < width; ++x) {
			const float u = static_cast<float>(x) / width;
			shimmer[x] = 0.78f + 0.22f * std::sin(u * 47.0f + t * 0.8f);
			for (int k = 0; k < 3; ++k) {
				curve[k][x] = mode == Aurora
				    ? 49.0f + k * 24.0f + 22.0f * std::sin(u * 5.0f + t * 0.18f + k * 1.6f)
				        + 11.0f * std::sin(u * 11.0f - t * 0.24f + k)
				    : 67.0f + k * 26.0f + 24.0f * std::sin(u * 5.8f + t * 0.35f + k * 1.4f)
				        + 9.0f * std::sin(u * 13.0f - t * 0.22f + k);
			}
		}
	}
	for (int y = 0; y < height; ++y) {
		const float v = static_cast<float>(y) / height;
		for (int x = 0; x < width; ++x) {
			float r = 3.0f, g = 5.0f, b = 12.0f;
			if (mode == Aurora) {
				r += 5.0f * v; g += 8.0f * (1.0f - v); b += 15.0f * (1.0f - v);
				for (int k = 0; k < 3; ++k) {
					const float d = (y - curve[k][x]) / (7.0f + k * 2.0f);
					const float glow = shimmer[x] / (1.0f + d * d);
					r += glow * (k == 2 ? 58.0f : 8.0f);
					g += glow * (k == 2 ? 28.0f : 100.0f);
					b += glow * (k == 0 ? 59.0f : 86.0f);
				}
			} else if (mode == Waves) {
				r += 13.0f * v; g += 7.0f * v; b += 24.0f * v;
				for (int k = 0; k < 3; ++k) {
					const float d = (y - curve[k][x]) / 15.0f;
					const float body = 1.0f / (1.0f + d * d);
					const float edge = body * body * body * shimmer[x];
					r += body * (k == 1 ? 43.0f : 12.0f) + edge * 12.0f;
					g += body * (k == 1 ? 15.0f : 40.0f) + edge * 18.0f;
					b += body * 58.0f + edge * 22.0f;
				}
			} else if (mode == Starfield) {
				const float dx = (x - 160.0f) / 200.0f, dy = (y - 95.0f) / 85.0f;
				const float cloud = 1.0f / (1.0f + dx * dx + dy * dy * 4.0f);
				r += cloud * 10.0f; g += cloud * 9.0f; b += cloud * 25.0f;
			}
			uint8_t* p = rgba + (y * width + x) * 4;
			p[0] = detail::channel(r); p[1] = detail::channel(g); p[2] = detail::channel(b); p[3] = 255;
		}
	}
	if (mode != Starfield && mode != Aurora) return;
	const int count = mode == Starfield ? 180 : 45;
	for (int i = 0; i < count; ++i) {
		const uint32_t seed = static_cast<uint32_t>(i) * 7u + 19u;
		const float depth = detail::unit(seed + 1u);
		const float speed = mode == Starfield ? 0.6f + depth * 4.0f : 0.1f;
		float sx = std::fmod(detail::unit(seed) * width + t * speed, static_cast<float>(width));
		if (sx < 0.0f) sx += width;
		const int x = static_cast<int>(sx), y = static_cast<int>(detail::unit(seed + 2u) * height);
		const float light = (45.0f + depth * 135.0f) * (0.72f + 0.28f * std::sin(t * (0.4f + depth) + i));
		detail::add(rgba, x, y, light * 0.8f, light * 0.9f, light);
		if (depth > 0.82f) {
			for (int d = -1; d <= 1; d += 2) {
				detail::add(rgba, x + d, y, light * 0.15f, light * 0.19f, light * 0.25f);
				detail::add(rgba, x, y + d, light * 0.15f, light * 0.19f, light * 0.25f);
			}
		}
	}
}
} // namespace liveshell_scene
