/* Portable planar particle ribbon geometry. GPL-3.0. */
#pragma once

#include "liveshell_mesh2d.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace liveshell_particle_rope {

struct Point {
    double x = 0, y = 0, width = 0;
    std::array<double, 4> color{1, 1, 1, 1};
};

inline constexpr unsigned max_subdivision = 8;
inline constexpr std::size_t maxPoints = 4096;

struct Options {
    unsigned subdivision = 1;
    double uvScale = 1, uvOffset = 0;
    bool arcLength = false;
};

namespace detail {

inline double spline(double previous, double start, double end, double next, double t) {
    const double control1 = start + 0.15 * (end - previous);
    const double control2 = end + 0.15 * (start - next);
    const double s = 1 - t;
    return s * s * (s * start + 3 * t * control1) +
           t * t * (t * end + 3 * s * control2);
}

} // namespace detail

// Coordinates are local authored XY and width is the full ribbon width.
// Points run oldest to newest. U spans the width and V decreases along the ribbon.
inline bool append(const std::vector<Point>& points, const Options& options,
                   liveshell_mesh2d::Mesh& mesh, const char*& error) {
    constexpr std::size_t maxVertices = 2 * maxPoints;
    constexpr std::size_t maxIndices = 32768 * 3;
    constexpr double minSeparation = 1e-9;
    const auto valid = liveshell_mesh2d::detail::valid;
    const auto fail = [&](const char* reason) {
        error = reason;
        return false;
    };
    error = nullptr;
    if (!options.subdivision || options.subdivision > max_subdivision ||
        !valid(options.uvOffset) || !valid(options.uvScale + options.uvOffset))
        return fail("invalid particle rope subdivision or UV transform");
    if (mesh.vertices.size() > maxVertices || mesh.indices.size() > maxIndices ||
        mesh.indices.size() % 3 || (!mesh.colors.empty() && mesh.colors.size() != mesh.vertices.size()))
        return fail("invalid existing particle rope mesh");
    if (points.size() > maxPoints)
        return fail("particle rope point budget exceeded");

    const auto distance = [](const Point& a, const Point& b) {
        return std::hypot(b.x - a.x, b.y - a.y);
    };
    std::vector<Point> controls;
    controls.reserve(points.size());
    for (const auto& point : points) {
        if (!valid(point.x) || !valid(point.y) || !valid(point.width) || point.width < 0 ||
            !std::all_of(point.color.begin(), point.color.end(), valid))
            return fail("invalid particle rope point");
        // Keep an identical center's newest attributes without perturbing the centerline.
        if (!controls.empty() && distance(controls.back(), point) <= minSeparation) {
            controls.back().width = point.width;
            controls.back().color = point.color;
        } else {
            controls.push_back(point);
        }
    }
    if (controls.size() < 2) return true;
    const std::size_t intervals = (controls.size() - 1) * options.subdivision;
    if (intervals + 1 > maxPoints || intervals + 1 > (maxVertices - mesh.vertices.size()) / 2 ||
        intervals > (maxIndices - mesh.indices.size()) / 6)
        return fail("particle rope mesh budget exceeded");

    std::vector<std::array<double, 2>> offsets;
    offsets.reserve(controls.size());
    for (std::size_t i = 0; i < controls.size(); ++i) {
        const auto& center = controls[i];
        const auto& previous = controls[i ? i - 1 : i];
        const auto& next = controls[std::min(i + 1, controls.size() - 1)];
        double dx = next.x - previous.x;
        double dy = next.y - previous.y;
        double length = std::hypot(dx, dy);
        if (length <= minSeparation) {
            // A reversing centerline has no chord at its turn. Use the incoming edge.
            dx = center.x - previous.x;
            dy = center.y - previous.y;
            length = std::hypot(dx, dy);
        }
        const double halfWidth = center.width * 0.5;
        offsets.push_back({(-dy / length) * halfWidth, (dx / length) * halfWidth});
    }

    struct Sample {
        Point point;
        std::array<double, 2> offset;
        double parameter, length;
    };
    std::vector<Sample> samples;
    samples.reserve(intervals + 1);
    samples.push_back({controls.front(), offsets.front(), 0, 0});
    for (std::size_t segment = 0; segment + 1 < controls.size(); ++segment) {
        const auto& a = controls[segment ? segment - 1 : segment];
        const auto& b = controls[segment];
        const auto& c = controls[segment + 1];
        const auto& d = controls[std::min(segment + 2, controls.size() - 1)];
        for (unsigned step = 1; step <= options.subdivision; ++step) {
            const double fraction = double(step) / options.subdivision;
            const double t = fraction * fraction * (3 - 2 * fraction);
            Point point = c;
            auto offset = offsets[segment + 1];
            if (step < options.subdivision) {
                point.x = detail::spline(a.x, b.x, c.x, d.x, t);
                point.y = detail::spline(a.y, b.y, c.y, d.y, t);
                for (std::size_t channel = 0; channel < point.color.size(); ++channel)
                    point.color[channel] = b.color[channel] + (c.color[channel] - b.color[channel]) * t;
                for (std::size_t axis = 0; axis < offset.size(); ++axis)
                    offset[axis] = offsets[segment][axis] + (offset[axis] - offsets[segment][axis]) * t;
            }
            const double length = distance(samples.back().point, point);
            if (length > minSeparation)
                samples.push_back({point, offset, segment + t, samples.back().length + length});
            else if (segment + 2 == controls.size() && step == options.subdivision) {
                samples.back().point.color = point.color;
                samples.back().offset = offset;
                samples.back().parameter = segment + t;
            }
        }
    }
    if (samples.size() < 2) return true;

    std::vector<liveshell_mesh2d::Vertex> vertices;
    vertices.reserve(samples.size() * 2);
    for (const auto& sample : samples) {
        const auto& point = sample.point;
        const auto [dx, dy] = sample.offset;
        const double t = options.arcLength ? sample.length / samples.back().length
                                           : sample.parameter / (controls.size() - 1);
        const double v = (1 - t) * options.uvScale + options.uvOffset;
        if (!valid(point.x - dx) || !valid(point.x + dx) ||
            !valid(point.y - dy) || !valid(point.y + dy) || !valid(v))
            return fail("particle rope vertex out of range");
        vertices.push_back({point.x - dx, point.y - dy, 0, v});
        vertices.push_back({point.x + dx, point.y + dy, 1, v});
    }

    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.reserve(base + vertices.size());
    mesh.colors.reserve(base + vertices.size());
    mesh.indices.reserve(mesh.indices.size() + (samples.size() - 1) * 6);
    if (mesh.colors.empty()) mesh.colors.resize(base, {1, 1, 1, 1});
    mesh.vertices.insert(mesh.vertices.end(), vertices.begin(), vertices.end());
    for (std::size_t i = 0; i < samples.size(); ++i) {
        mesh.colors.push_back(samples[i].point.color);
        mesh.colors.push_back(samples[i].point.color);
    }
    for (std::uint32_t i = base; i + 2 < mesh.vertices.size(); i += 2)
        mesh.indices.insert(mesh.indices.end(), {i, i + 2, i + 1, i + 1, i + 2, i + 3});
    return true;
}

} // namespace liveshell_particle_rope
