// Bounded, reusable CPU XYUV stream for prepared GPU scenes. GPL-3.0.
#pragma once
#include "../../src/liveshell_layers.hpp"
#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <new>
#include <vector>

namespace liveshell_gpu_scene {
class VertexStream {
public:
    static constexpr std::size_t MaxLayers = liveshell_layers::maxPreparedLayers;
    static constexpr std::size_t MaxVertices = 131072 * 3 + MaxLayers * 6;
    static constexpr std::size_t MaxFloats = MaxVertices * 4;
    static constexpr std::size_t MaxBytes = MaxFloats * sizeof(float);

    // Validation allocates no stream storage and never changes the source.
    static bool validate(const liveshell_layers::PreparedScene& frame, std::string& error) {
        error.clear();
        if (!liveshell_layers::validPreparedLayerBudget(frame.layers) || frame.geometry.size() != frame.layers.size() ||
            frame.outputWidth < 1 || frame.outputWidth > 2048 ||
            frame.outputHeight < 1 || frame.outputHeight > 2048 ||
            !std::isfinite(frame.authoredWidth) || frame.authoredWidth < 1e-6 ||
            !std::isfinite(frame.authoredHeight) || frame.authoredHeight < 1e-6)
            return reject(error, "Invalid scene vertex stream dimensions or layers");
        std::size_t vertices = 0, triangles = 0, expanded = 0;
        for (std::size_t i = 0; i < frame.layers.size(); ++i) {
            const auto& layer = frame.layers[i];
            const auto& mesh = frame.geometry[i];
            if (layer.puppet < -1 || layer.puppet > 127) return reject(error, "Invalid scene puppet index");
            if (!liveshell_layers::validPlanarMesh(layer,mesh)) return reject(error, "Invalid scene planar mesh");
            if (layer.particleRibbonRepeat && !layer.particleRibbon)
                return reject(error, "Repeat sampling requires a particle ribbon");
            if (!usesMesh(layer)) {
                if (layer.rasterText) {
                    if (!liveshell_layers::validRasterText(layer, mesh))
                        return reject(error, "Invalid scene text raster geometry");
                    vertices += mesh.vertices.size();
                    triangles += mesh.indices.size() / 3;
                    if (vertices > 65536 || triangles > 131072)
                        return reject(error, "Scene mesh global geometry budget exceeded");
                } else if (!mesh.vertices.empty() || !mesh.indices.empty() || !mesh.colors.empty())
                    return reject(error, "Ordinary scene layer contains mesh geometry");
                float corners[16];
                if (!quadCorners(frame, layer, corners))
                    return reject(error, "Invalid scene quad coordinates");
                expanded += 6;
            } else {
                if (layer.rasterText) return reject(error, "Text raster requires quad composition");
                if (layer.particleRibbon ? mesh.colors.size() != mesh.vertices.size() : !mesh.colors.empty())
                    return reject(error, "Invalid scene mesh color stream");
                for (const auto& color : mesh.colors)
                    for (double component : color)
                        if (!std::isfinite(component) || component < 0 || component > 1)
                            return reject(error, "Invalid particle ribbon color");
                if (mesh.vertices.size() > 16384 || mesh.indices.size() % 3 != 0 ||
                    mesh.indices.size() / 3 > 32768)
                    return reject(error, "Scene mesh vertex or triangle budget exceeded");
                vertices += mesh.vertices.size();
                triangles += mesh.indices.size() / 3;
                if (vertices > 65536 || triangles > 131072)
                    return reject(error, "Scene mesh global geometry budget exceeded");
                for (const auto& v : mesh.vertices)
                    if (!liveshell_mesh2d::detail::valid(v.x) || !liveshell_mesh2d::detail::valid(v.y) ||
                        !liveshell_mesh2d::detail::valid(v.u) || !liveshell_mesh2d::detail::valid(v.v))
                        return reject(error, "Invalid scene mesh coordinates or UVs");
                for (const auto index : mesh.indices)
                    if (index >= mesh.vertices.size()) return reject(error, "Scene mesh index out of range");
                for (std::size_t at = 0; at < mesh.indices.size(); at += 3) {
                    const auto& a = mesh.vertices[mesh.indices[at]];
                    const auto& b = mesh.vertices[mesh.indices[at+1]];
                    const auto& c = mesh.vertices[mesh.indices[at+2]];
                    if (std::abs(triangle_area(a,b,c)) <= 1e-12L) continue;
                    const liveshell_mesh2d::Vertex fa{float(a.x),float(a.y)},
                        fb{float(b.x),float(b.y)}, fc{float(c.x),float(c.y)};
                    if (triangle_area(fa,fb,fc) == 0)
                        return reject(error, "Scene mesh triangle collapses at float precision");
                }
                expanded += drawable_vertex_count(mesh);
            }
        }
        return expanded <= MaxVertices || reject(error, "Scene vertex stream byte budget exceeded");
    }

    static bool usesMesh(const liveshell_layers::Layer& layer) {
        return layer.puppet >= 0 || layer.particleRibbon || layer.planarMesh;
    }

    // Precondition: mesh indices, source coordinates and geometry budgets have
    // passed validate(). Counts only triangles the CPU rasterizer can draw.
    static std::size_t drawable_vertex_count(const liveshell_mesh2d::Mesh& mesh) {
        std::size_t count = 0;
        for (std::size_t at = 0; at < mesh.indices.size(); at += 3)
            if (std::abs(triangle_area(mesh.vertices[mesh.indices[at]],
                mesh.vertices[mesh.indices[at+1]],mesh.vertices[mesh.indices[at+2]])) > 1e-12L) count += 3;
        return count;
    }

    bool prepare(const liveshell_layers::PreparedScene& frame, std::string& error,
                 const std::vector<std::array<int,2>>* assetExtents = nullptr) {
        used_ = colorUsed_ = layerCount_ = 0;
        if (!validate(frame, error)) return false;
        const auto layerCount = frame.layers.size();
        if (layerCount > layerCapacity_) {
            layers_.reset(); layerCapacity_ = 0;
            layers_.reset(new (std::nothrow) LayerSpan[layerCount]);
            if (!layers_) return reject(error, "Scene vertex span allocation failed");
            layerCapacity_ = layerCount;
        }
        std::size_t needed = 0;
        for (std::size_t i = 0; i < frame.layers.size(); ++i) {
            needed += usesMesh(frame.layers[i]) ? drawable_vertex_count(frame.geometry[i]) * 4 : 24;
            if (frame.layers[i].particleRibbon && !frame.geometry[i].colors.empty()) colorUsed_ = needed;
        }
        if (needed > capacity_) {
            // Release before exact growth, bounding transient memory too.
            storage_.reset(); capacity_ = 0;
            storage_.reset(new (std::nothrow) float[needed]);
            if (!storage_) return reject(error, "Scene vertex stream allocation failed");
            capacity_ = needed;
        }
        if (colorUsed_ > colorCapacity_) {
            colors_.reset(); colorCapacity_ = 0;
            colors_.reset(new (std::nothrow) float[colorUsed_]);
            if (!colors_) return reject(error, "Scene vertex color allocation failed");
            colorCapacity_ = colorUsed_;
        }
        if (colorUsed_) std::fill_n(colors_.get(), colorUsed_, 1.f);
        constexpr int indices[]{0, 1, 2, 0, 2, 3};
        for (std::size_t i = 0; i < frame.layers.size(); ++i) {
            auto& span = layers_[i];
            span.first = used_ / 4;
            if (!usesMesh(frame.layers[i])) {
                float corners[16];
                const auto& layer=frame.layers[i];
                quadCorners(frame, layer, corners); // Validated before allocation.
                if (layer.atlasBorder) {
                    if (!assetExtents || layer.asset < 0 || std::size_t(layer.asset) >= assetExtents->size())
                        return reject(error,"Missing padded sprite frame extent");
                    const auto& extent=(*assetExtents)[layer.asset];
                    if (extent[0]<3 || extent[1]<3) return reject(error,"Padded sprite frame is too small");
                    for (int vertex=0;vertex<4;++vertex) for (int axis=0;axis<2;++axis) {
                        float& coord=corners[vertex*4+2+axis];
                        coord=float(liveshell_layers::atlasCoordinate(coord,extent[axis]));
                    }
                }
                for (const auto index : indices) for (int component = 0; component < 4; ++component)
                    storage_[used_++] = corners[index * 4 + component];
            } else {
                // Posed vertices already use output pixels. Preserve indexed
                // triangle order, winding and UVs, excluding CPU-noop triangles.
                const auto& mesh = frame.geometry[i];
                for (std::size_t at = 0; at < mesh.indices.size(); at += 3) {
                    if (std::abs(triangle_area(mesh.vertices[mesh.indices[at]],
                        mesh.vertices[mesh.indices[at+1]],mesh.vertices[mesh.indices[at+2]])) <= 1e-12L) continue;
                    for (std::size_t corner = 0; corner < 3; ++corner) {
                    const auto index = mesh.indices[at+corner];
                    const auto& v = mesh.vertices[index];
                    if (!mesh.colors.empty())
                        for (std::size_t channel = 0; channel < 4; ++channel)
                            colors_[used_ + channel] = static_cast<float>(mesh.colors[index][channel]);
                    storage_[used_++] = static_cast<float>(v.x);
                    storage_[used_++] = static_cast<float>(v.y);
                    storage_[used_++] = static_cast<float>(v.u);
                    storage_[used_++] = static_cast<float>(v.v);
                    }
                }
            }
            span.count = used_ / 4 - span.first;
        }
        layerCount_ = layerCount;
        return true;
    }

    const float* data() const { return storage_.get(); }
    std::size_t float_count() const { return used_; }
    const float* color_data() const { return colors_.get(); }
    std::size_t color_float_count() const { return colorUsed_; }
    // Offsets and counts are vertices, suitable for glDrawArrays arguments.
    std::size_t first(std::size_t layer) const { return layer < layerCount_ ? layers_[layer].first : 0; }
    std::size_t count(std::size_t layer) const { return layer < layerCount_ ? layers_[layer].count : 0; }
    std::size_t storage_capacity_bytes() const { return capacity_ * sizeof(float); }
    void reset() {
        storage_.reset(); capacity_ = used_ = 0;
        colors_.reset(); colorCapacity_ = colorUsed_ = 0;
        layers_.reset(); layerCapacity_ = layerCount_ = 0;
    }

private:
    // Match liveshell_mesh2d::rasterize's original-double, long-double area.
    static long double triangle_area(const liveshell_mesh2d::Vertex& a,
                                    const liveshell_mesh2d::Vertex& b,
                                    const liveshell_mesh2d::Vertex& c) {
        return (static_cast<long double>(b.x)-a.x)*(static_cast<long double>(c.y)-a.y)
             - (static_cast<long double>(b.y)-a.y)*(static_cast<long double>(c.x)-a.x);
    }
    static bool reject(std::string& error, const char* message) { error = message; return false; }
    static bool quadCorners(const liveshell_layers::PreparedScene& frame,
                            const liveshell_layers::Layer& layer, float* corners) {
        using liveshell_layers::detail::finite;
        if (!finite(layer.x) || !finite(layer.y) || !finite(layer.width) || !finite(layer.height) ||
            !finite(layer.scaleX) || !finite(layer.scaleY) || !finite(layer.angle) ||
            layer.width < 1e-6 || layer.height < 1e-6 ||
            !finite(layer.width * layer.scaleX) || !finite(layer.height * layer.scaleY)) return false;
        const auto& basis = layer.particleQuadBasis;
        if (basis && (!layer.particleSprite || !basis->valid())) return false;
        constexpr double u[]{0, 1, 1, 0}, v[]{0, 0, 1, 1};
        const double angle = std::remainder(layer.angle, 360.0) * liveshell_layers::detail::pi / 180.0;
        const double c = std::cos(angle), s = std::sin(angle);
        for (int i = 0; i < 4; ++i) {
            const double x = (u[i] - .5) * layer.width * layer.scaleX;
            const double y = (.5 - v[i]) * layer.height * layer.scaleY;
            const double px = basis ?
                (layer.x + (u[i] - .5)*basis->right[0] + (.5 - v[i])*basis->up[0]) *
                    frame.outputWidth / frame.authoredWidth :
                (layer.x + x*c - y*s) * frame.outputWidth / frame.authoredWidth;
            const double py = basis ?
                (frame.authoredHeight - layer.y - (u[i] - .5)*basis->right[1] - (.5 - v[i])*basis->up[1]) *
                    frame.outputHeight / frame.authoredHeight :
                (frame.authoredHeight - layer.y - x*s - y*c) * frame.outputHeight / frame.authoredHeight;
            if (!std::isfinite(px) || !std::isfinite(py) ||
                std::abs(px) > std::numeric_limits<float>::max() ||
                std::abs(py) > std::numeric_limits<float>::max()) return false;
            corners[i*4] = static_cast<float>(px); corners[i*4+1] = static_cast<float>(py);
            corners[i*4+2] = static_cast<float>(u[i]); corners[i*4+3] = static_cast<float>(v[i]);
        }
        return true;
    }
    std::unique_ptr<float[]> storage_;
    std::unique_ptr<float[]> colors_;
    struct LayerSpan { std::size_t first, count; };
    std::unique_ptr<LayerSpan[]> layers_;
    std::size_t layerCapacity_ = 0, layerCount_ = 0;
    std::size_t capacity_ = 0, used_ = 0;
    std::size_t colorCapacity_ = 0, colorUsed_ = 0;
};
} // namespace liveshell_gpu_scene
