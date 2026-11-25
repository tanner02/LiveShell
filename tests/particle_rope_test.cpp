#include "../src/liveshell_particle_rope.hpp"
#include <cassert>
#include <iostream>
#include <limits>

using namespace liveshell_particle_rope;

static void straightRibbon() {
    const std::array<double, 4> red{1, 0, 0, 0.25};
    const std::array<double, 4> blue{0, 0, 1, 0.75};
    const std::vector<Point> points{{1, 3, 2, red}, {5, 3, 2, blue}};
    liveshell_mesh2d::Mesh mesh;
    const char* error = "stale";
    assert(append(points, {}, mesh, error) && !error);
    assert(mesh.vertices.size() == 4);
    assert((mesh.indices == std::vector<std::uint32_t>{0, 2, 1, 1, 2, 3}));
    assert((mesh.colors == std::vector<std::array<double, 4>>{red, red, blue, blue}));
    assert(mesh.vertices[0].x == 1 && mesh.vertices[0].y == 2);
    assert(mesh.vertices[1].x == 1 && mesh.vertices[1].y == 4);
    assert(mesh.vertices[0].u == 0 && mesh.vertices[1].u == 1);
    assert(mesh.vertices[0].v == 1 && mesh.vertices[3].v == 0);

    std::string rasterError;
    unsigned covered = 0;
    assert(liveshell_mesh2d::rasterize(6, 6, mesh, [&](int x, int y, double u, double v) {
        ++covered;
        assert(u == (y + .5 - 2) / 2);
        assert(v == 1 - (x + .5 - 1) / 4);
    }, rasterError));
    assert(covered == 8);
    assert(append(points, {1, 2, 0.25, false}, mesh, error));
    assert(mesh.vertices[4].v == 2.25 && mesh.vertices[7].v == 0.25);
    assert(mesh.indices[6] == 4 && mesh.indices[11] == 7);
}

static void sampledRibbon() {
    const std::vector<Point> points{{0, 0, 2, {0, 0, 0, 0}}, {2, 0, 4}, {2, 6, 4}};
    liveshell_mesh2d::Mesh mesh;
    const char* error = nullptr;
    assert(append(points, {4, 1, 0, false}, mesh, error));
    assert(mesh.vertices.size() == 18 && mesh.indices.size() == 48);
    const double smooth = 0.15625;
    assert(mesh.colors[2][0] == smooth);
    assert(mesh.vertices[2].v == 1 - smooth / 2);
    // The middle control tangent is the chord from the first to third point.
    const double offsetX = -12 / std::hypot(2.0, 6.0);
    assert(std::abs(mesh.vertices[8].x - (2 - offsetX)) < 1e-12);
    // At the midpoint of the first span the second Bézier handle pulls down.
    assert(std::abs((mesh.vertices[4].y + mesh.vertices[5].y) / 2 + 0.3375) < 1e-12);

    liveshell_mesh2d::Mesh arc;
    assert(append(points, {1, 1, 0, true}, arc, error));
    assert(arc.vertices[0].v == 1 && arc.vertices[2].v == 0.75 && arc.vertices[4].v == 0);
}

static void degenerateAndRejectedRibbons() {
    liveshell_mesh2d::Mesh mesh;
    const char* error = nullptr;
    assert(append({{0, 0, 1}, {0, 0, 2}}, {}, mesh, error));
    assert(mesh.vertices.empty());
    assert(append({{0, 0, 1}, {0, 0, 2}, {2, 0, 2}, {0, 0, 2}}, {}, mesh, error));
    assert(mesh.vertices.size() == 6 && mesh.vertices[0].y == -1);
    assert(mesh.vertices[2].y == -1);
    const auto indices = mesh.indices;
    const auto colors = mesh.colors;
    const auto checkRejected = [&](const std::vector<Point>& points, const Options& options) {
        assert(!append(points, options, mesh, error));
        assert(error && mesh.vertices.size() == 6 && mesh.indices == indices && mesh.colors == colors);
    };
    checkRejected({{0, 0, 2}, {1, 0, 2}}, {0, 1, 0, false});
    checkRejected({{0, 0, 2}, {1, 0, std::numeric_limits<double>::quiet_NaN()}}, {});
    checkRejected({{1e9, 0, 2}, {1e9, 2, 2}}, {});
    std::vector<Point> longRibbon(maxPoints);
    for (std::size_t i = 0; i < longRibbon.size(); ++i) longRibbon[i] = {double(i), 0, 2};
    checkRejected(longRibbon, {});
    liveshell_mesh2d::Mesh limit;
    assert(append(longRibbon, {}, limit, error) && limit.vertices.size() == 2 * maxPoints);
}

int main() {
    straightRibbon();
    sampledRibbon();
    degenerateAndRejectedRibbons();
    std::cout << "particle rope geometry tests passed\n";
}
