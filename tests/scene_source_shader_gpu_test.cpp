#include "../tools/gpu/scene_quad_renderer.hpp"
#include "../src/liveshell_prepared_scene.hpp"

#include <cassert>
#include <cstdio>

using liveshell_canvas::Canvas;
using liveshell_source_shader::Program;
using liveshell_source_shader::Type;

static void upload(GLuint texture, const Canvas& image) {
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width, image.height, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, image.pixels.data());
}

static void check_local_pixel_geometry() {
    using liveshell_gpu_scene::SourceShaderPass;
    constexpr int width = 7, height = 3;
    Program normalized;
    normalized.inverseMvp = true;
    normalized.uniforms = {{"uLocalScale", Type::Vec2, {1, 1}}, {"uOffset", Type::Vec2, {0, 0}}};
    normalized.vertex = R"GLSL(#version 330 core
in vec3 a_Position;
in vec2 a_TexCoord;
uniform vec2 uLocalScale;
uniform vec2 uOffset;
uniform mat4 g_ModelViewProjectionMatrix, g_ModelViewProjectionMatrixInverse;
out float validPosition;
void main() {
    vec4 position = vec4(a_Position, 1.);
    vec4 clip = g_ModelViewProjectionMatrix * position;
    vec4 expectedClip = vec4(a_TexCoord * 2. - 1., 0., 1.);
    vec4 restored = g_ModelViewProjectionMatrixInverse * expectedClip;
    vec4 expected = vec4(expectedClip.xy * uLocalScale, 0., 1.);
    validPosition = all(lessThan(abs(position - expected), vec4(.00001))) &&
                    all(lessThan(abs(restored - expected), vec4(.00001))) &&
                    all(lessThan(abs(clip - expectedClip), vec4(.00001))) ? 1. : 0.;
    gl_Position = g_ModelViewProjectionMatrix * (position + vec4(uOffset, 0., 0.));
}
)GLSL";
    normalized.fragment = R"GLSL(#version 330 core
in float validPosition;
out vec4 ls_FragColor;
void main() { ls_FragColor = vec4(1., validPosition, 0., 1.); }
)GLSL";
    Program local = normalized;
    local.localPixelGeometry = true;
    local.uniforms = {{"uLocalScale", Type::Vec2, {width / 2., -height / 2.}}, {"uOffset", Type::Vec2, {2, 1}}};
    SourceShaderPass pass;
    std::string error;
    assert(pass.initialize({normalized, local}, 0, error));

    GLuint target = 0, readFbo = 0;
    Canvas destination(width, height);
    glGenTextures(1, &target);
    upload(target, destination);
    glGenFramebuffers(1, &readFbo);
    const std::array<SourceShaderPass::TextureView, liveshell_source_shader::maxTextureSlot + 1> inputs{};
    const std::array<uint8_t, 4> clear{}, drawn{255, 255, 0, 255};
    for (int program : {0, 1, 0}) {
        assert(pass.render(inputs, target, width, height, program, {}, {}, 0, error));
        glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target, 0);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, destination.pixels.data());
        assert(glGetError() == GL_NO_ERROR);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                // Positive authored Y shifts toward the first texture row.
                const auto& expected = program == 1 && (x < 2 || y == height - 1) ? clear : drawn;
                assert(std::equal(expected.begin(), expected.end(), destination.pixels.begin() + 4 * (y * width + x)));
            }
        }
    }
    assert(pass.cleanup(error));
    glDeleteFramebuffers(1, &readFbo);
    glDeleteTextures(1, &target);
}

static void check_mixed_background_captures(liveshell_frame::GpuRenderer& context, const Program& base) {
    using liveshell_source_shader::Graph;
    using liveshell_source_shader::unbound;
    using namespace liveshell_layers;
    using Pixel = std::array<uint8_t, 4>;
    constexpr int width = 320, height = 180;
    const Pixel upper{20, 40, 60, 255}, lower{80, 100, 120, 255}, overlay{220, 30, 220, 128};
    Canvas plate(1, height), image(4, 4);
    for (int y = 0; y < height; ++y) {
        const auto& color = y < height / 2 ? upper : lower;
        std::copy(color.begin(), color.end(), plate.pixels.begin() + 4 * y);
    }
    for (int pixel = 0; pixel < image.width * image.height; ++pixel)
        std::copy(overlay.begin(), overlay.end(), image.pixels.begin() + 4 * pixel);
    const std::vector<const Canvas*> assets{&plate, &image};

    Program shader;
    shader.vertex = base.vertex;
    shader.fragment = R"GLSL(#version 330 core
in vec2 uv;
uniform sampler2D g_Texture0, g_Texture7;
out vec4 ls_FragColor;
void main() {
    if (textureSize(g_Texture0, 0) != ivec2(4, 4) ||
        textureSize(g_Texture7, 0) != ivec2(320, 180)) {
        ls_FragColor = vec4(1., 0., 1., 1.);
        return;
    }
    vec4 local = texture(g_Texture0, uv);
    vec4 earlier = texelFetch(g_Texture7, ivec2(10, 155), 0);
    ls_FragColor = vec4(local.r, earlier.g, local.b, local.a);
}
)GLSL";
    shader.inputs = std::vector<int>{0, 7};
    Graph graph;
    graph.passes = {{0, -1, {liveshell_source_shader::entry, unbound, unbound, unbound, unbound, unbound,
                            unbound, liveshell_source_shader::sceneInput}}};

    Layer backdrop;
    backdrop.asset = 0;
    backdrop.x = width / 2;
    backdrop.y = height / 2;
    backdrop.width = width;
    backdrop.height = height;
    Layer local;
    local.asset = 1;
    local.x = 80;
    local.y = 130;
    local.width = 64;
    local.height = 48;
    local.copyBackground = true;
    Effect effect;
    effect.type = "shadergraph";
    effect.shaderProgram = 0;
    local.effects.assign(liveshell_source_shader::maxLayerEffects, effect);
    Scene scene;
    scene.width = width;
    scene.height = height;
    scene.layers = {backdrop, local};

    std::string error;
    liveshell_gpu_scene::QuadRenderer renderer;
    PreparedScene frame;
    assert(renderer.initialize(assets, error, {shader}, {graph}));
    assert(prepare(frame, scene, assets, width, height, 0, error, PrepareTarget::Gpu));
    std::vector<uint8_t> packet;
    assert(liveshell_prepared::encode_scene(frame, assets.size(), packet, error));
    PreparedScene decoded;
    assert(liveshell_prepared::decode_scene(packet.data(), packet.size(), assets.size(), decoded, error));
    assert(decoded.layers[1].copyBackground &&
           decoded.layers[1].effects.size() == liveshell_source_shader::maxLayerEffects);
    assert(renderer.draw(decoded, context.framebuffer(), error));
    assert(context.read_frame());
    const auto expect = [&](int x, int y, const Pixel& color) {
        assert(std::equal(color.begin(), color.end(), context.pixels() + 4 * (y * width + x)));
    };
    // Copy Background merges the overlay with the top half's projected color.
    // The explicit sampler independently reads the bottom half in full-frame coordinates.
    expect(80, 50, {120, 100, 140, 255});
    expect(10, 24, upper);
    expect(10, 155, lower);
    assert(renderer.last_gpu_effect_passes() == liveshell_source_shader::maxLayerEffects &&
           renderer.last_cpu_effect_layers() == 0);
    scene.layers[1].effects.push_back(effect);
    assert(!prepare(frame, scene, assets, width, height, 0, error, PrepareTarget::Gpu));
    assert(renderer.cleanup());
}

static void check_puppet_local_effects(liveshell_frame::GpuRenderer& context, const Program& base) {
    using namespace liveshell_layers;
    constexpr int width = 320, height = 180;
    Canvas image(19, 13);
    const std::array<uint8_t, 4> source{64, 0, 40, 255};
    for (std::size_t at = 0; at < image.pixels.size(); at += 4)
        std::copy(source.begin(), source.end(), image.pixels.begin() + at);
    const std::vector<const Canvas*> assets{&image};

    Program increment;
    increment.vertex = base.vertex;
    increment.puppetLocal = true;
    increment.fragment = R"GLSL(#version 330 core
uniform sampler2D g_Texture0;
out vec4 ls_FragColor;
void main() {
    ls_FragColor = texelFetch(g_Texture0, ivec2(gl_FragCoord.xy), 0)
                   + vec4(32., 0., 0., 0.) / 255.;
}
)GLSL";
    Program ordinary = increment;
    ordinary.puppetLocal = false;
    Effect shader;
    shader.type = "sourceshader";
    shader.shaderProgram = 0;
    Effect spin;
    spin.type = "spin";
    spin.speed = 0;
    spin.center = {3, .5};
    spin.ratio = 5;
    Effect pulse;
    pulse.type = "pulse";
    // The large gain forces CPU sampling on this extent. Green is zero.
    pulse.tintlow = pulse.tinthigh = {.5, 1e8, 1};
    assert(!liveshell_gpu_scene::PulsePass::float_candidate(pulse, 0, image.width, image.height));

    Scene scene;
    scene.width = width;
    scene.height = height;
    auto& model = scene.puppets.emplace_back();
    model.vertices = {{-20, -20, 0, 0}, {20, -20, 1, 0}, {0, 20, .5, 1}};
    model.indices = {0, 1, 2};
    std::string error;
    assert(liveshell_puppet2d::prepare(model, error));
    auto& layer = scene.layers.emplace_back();
    layer.asset = 0;
    layer.puppet = 0;
    layer.x = width / 2;
    layer.y = height / 2;
    layer.width = layer.height = 40;
    layer.effects = {shader, spin, pulse, shader};

    liveshell_gpu_scene::QuadRenderer renderer;
    assert(renderer.initialize(assets, error, {increment, ordinary}));
    const auto roundtrip = [&] {
        PreparedScene frame, decoded;
        std::vector<uint8_t> packet;
        assert(prepare(frame, scene, assets, width, height, 0, error, PrepareTarget::Gpu));
        assert(liveshell_prepared::encode_scene(frame, assets.size(), packet, error));
        assert(liveshell_prepared::decode_scene(packet.data(), packet.size(), assets.size(), decoded, error));
        return decoded;
    };
    const auto expect = [&](uint8_t red) {
        const auto frame = roundtrip();
        assert(renderer.draw(frame, context.framebuffer(), error));
        assert(context.read_frame());
        const std::array<uint8_t, 4> expected{red, 0, 40, 255};
        assert(std::equal(expected.begin(), expected.end(),
                          context.pixels() + 4 * ((height / 2) * width + width / 2)));
        assert(renderer.last_gpu_effect_passes() == 2 && renderer.last_cpu_effect_layers() == 1);
    };
    // The color transforms run as ((64 + 32) / 2) + 32.
    expect(80);
    layer.effects.push_back(pulse);
    expect(40);

    layer.effects.front().shaderProgram = 1;
    assert(!renderer.draw(roundtrip(), context.framebuffer(), error));
    assert(renderer.cleanup());
}

static void check_animated_textures(liveshell_frame::GpuRenderer& context, const Program& base) {
    using namespace liveshell_layers;
    constexpr int width = 320, height = 180;
    const auto image = [](int w, int h, uint8_t red) {
        Canvas result(w, h);
        for (std::size_t i = 0; i < result.pixels.size(); i += 4) {
            result.pixels[i] = red;
            result.pixels[i + 3] = 255;
        }
        return result;
    };
    const Canvas first = image(2, 3, 20), second = image(5, 2, 90), third = image(3, 4, 180);
    const std::vector<const Canvas*> assets{&first, &second, &third};

    Program shader;
    shader.vertex = base.vertex;
    shader.fragment = R"GLSL(#version 330 core
uniform sampler2D g_Texture1;
uniform vec4 g_Texture1Resolution;
out vec4 ls_FragColor;
void main() {
    vec2 size = vec2(textureSize(g_Texture1, 0));
    ls_FragColor = g_Texture1Resolution == vec4(size, size)
        ? vec4(texelFetch(g_Texture1, ivec2(0), 0).r, size / 255., 1.)
        : vec4(1., 0., 1., 1.);
}
)GLSL";
    shader.textures = {{1, 0, false}};
    shader.textures.front().frames = {{0, .25}, {1, .5}, {2, .125}};
    liveshell_source_shader::Graph graph;
    auto& pass = graph.passes.emplace_back();
    pass.program = 0;
    pass.inputs[0] = liveshell_source_shader::entry;

    Scene scene;
    scene.width = width;
    scene.height = height;
    auto& layer = scene.layers.emplace_back();
    layer.asset = 0;
    layer.x = width / 2;
    layer.y = height / 2;
    layer.width = width;
    layer.height = height;
    auto& effect = layer.effects.emplace_back();
    effect.shaderProgram = 0;

    PreparedScene frame;
    std::string error;
    liveshell_gpu_scene::QuadRenderer renderer;
    assert(renderer.initialize(assets, error, {shader}, {graph}));
    const auto expect = [&](double time, const Canvas& selected) {
        assert(prepare(frame, scene, assets, width, height, time, error, PrepareTarget::Gpu));
        assert(renderer.draw(frame, context.framebuffer(), error));
        assert(context.read_frame());
        const std::array<uint8_t, 4> rgba{selected.pixels[0], uint8_t(selected.width), uint8_t(selected.height), 255};
        assert(std::equal(rgba.begin(), rgba.end(), context.pixels() + 4 * ((height / 2) * width + width / 2)));
        assert(renderer.last_gpu_effect_passes() == 1 && renderer.last_cpu_effect_layers() == 0);
    };
    for (const char* type : {"sourceshader", "shadergraph"}) {
        effect.type = type;
        expect(-.0625, third);
        expect(0, first);
        expect(.125, first);
        expect(.25, second);
        expect(.625, second);
        expect(.75, third);
        expect(.8125, third);
        expect(.875, first);
        expect(1.125, second);
        expect(.8125, third);
        expect(0, first);
    }
    assert(renderer.cleanup());

    Canvas stripe(2, 1);
    stripe.pixels = {255, 0, 0, 255, 0, 0, 255, 255};
    const std::vector<const Canvas*> stripeAssets{&stripe};
    Program entryShader;
    entryShader.vertex = base.vertex;
    entryShader.fragment = R"GLSL(#version 330 core
uniform sampler2D g_Texture0;
out vec4 ls_FragColor;
void main() { ls_FragColor = texture(g_Texture0, vec2(1.25, .5)); }
)GLSL";
    entryShader.inputs = std::vector<int>{0};
    auto repeated = graph;
    repeated.passes[0].inputs[0] = liveshell_source_shader::repeatingEntry;
    liveshell_gpu_scene::QuadRenderer entryRenderer;
    if (!entryRenderer.initialize(stripeAssets, error, {entryShader}, {graph, repeated})) {
        std::fprintf(stderr, "Entry sampler setup: %s\n", error.c_str());
        std::abort();
    }
    for (int index : {0, 1}) {
        effect.shaderProgram = index;
        assert(prepare(frame, scene, stripeAssets, width, height, 0, error, PrepareTarget::Gpu));
        assert(entryRenderer.draw(frame, context.framebuffer(), error));
        assert(context.read_frame());
        const std::array<uint8_t,4> expected=index==0?std::array<uint8_t,4>{0,0,255,255}:
                                                     std::array<uint8_t,4>{255,0,0,255};
        assert(std::equal(expected.begin(), expected.end(), context.pixels() + 4 * ((height / 2) * width + width / 2)));
    }
    assert(entryRenderer.cleanup());
}

static void check_artwork(liveshell_frame::GpuRenderer& context, const Program& base) {
    using namespace liveshell_layers;
    using liveshell_scene_artwork::Image;
    using liveshell_scene_artwork::Provider;
    Canvas fallback(2, 2);
    for (std::size_t i = 0; i < fallback.pixels.size(); i += 4) {
        fallback.pixels[i] = 20;
        fallback.pixels[i + 3] = 255;
    }
    const std::vector<const Canvas*> assets{&fallback};
    Program shader;
    shader.vertex = base.vertex;
    shader.fragment = R"GLSL(#version 330 core
uniform sampler2D g_Texture1, g_Texture2;
uniform vec4 g_Texture1Resolution, g_Texture2Resolution;
out vec4 ls_FragColor;
void main() {
    ls_FragColor = vec4(texture(g_Texture1, vec2(.5)).r,
                        texture(g_Texture2, vec2(.5)).r,
                        (g_Texture1Resolution.z * 16. + g_Texture2Resolution.w) / 255., 1.);
}
)GLSL";
    shader.textures = {{1, 0, false, {.5, .5}}, {2, 0, true, {.5, .5}}};
    shader.textures[0].mediaArtwork = Provider::Current;
    shader.textures[1].mediaArtwork = Provider::Previous;
    Effect effect;
    effect.type = "sourceshader";
    effect.shaderProgram = 0;
    Layer layer;
    layer.asset = 0;
    layer.x = 160;
    layer.y = 90;
    layer.width = 320;
    layer.height = 180;
    layer.effects = {effect};
    Scene scene;
    scene.width = 320;
    scene.height = 180;
    scene.layers = {layer};
    PreparedScene frame;
    std::string error;
    assert(prepare(frame, scene, assets, 320, 180, 0, error, PrepareTarget::Gpu));
    liveshell_gpu_scene::QuadRenderer renderer;
    assert(renderer.initialize(assets, error, {shader}));
    const auto expect = [&](const std::array<uint8_t, 4>& rgba) {
        assert(renderer.draw(frame, context.framebuffer(), error));
        assert(context.read_frame());
        assert(std::equal(rgba.begin(), rgba.end(), context.pixels() + 4 * (90 * 320 + 160)));
    };
    const auto image = [](int width, int height, uint8_t red) {
        Image result{width, height, std::vector<uint8_t>(std::size_t(width) * height * 4)};
        for (std::size_t i = 0; i < result.pixels.size(); i += 4) {
            result.pixels[i] = red;
            result.pixels[i + 3] = 255;
        }
        return result;
    };
    expect({20, 20, 17, 255});
    frame.artwork[0] = image(3, 1, 90);
    expect({90, 20, 49, 255});
    frame.artwork[1] = image(1, 4, 180);
    expect({90, 180, 52, 255});
    frame.artwork[0].reset();
    expect({20, 180, 20, 255});
    frame.artwork = {};
    expect({20, 20, 17, 255});

    scene.layers[0].effects.clear();
    assert(prepare(frame, scene, assets, 320, 180, 0, error, PrepareTarget::Gpu));
    frame.artwork[1] = image(2, 3, 120);
    frame.layers[0].asset = 1;
    expect({120, 0, 0, 255});
    frame.artwork[1] = image(1, 2, 210);
    expect({210, 0, 0, 255});
    assert(renderer.cleanup());
}

int main() {
    using liveshell_gpu_scene::SourceShaderPass;
    liveshell_frame::GpuRenderer context;
    assert(context.begin_frame({1, 320, 180, 0}));
    const Program main{
        R"GLSL(#version 330 core
in vec3 a_Position;
in vec2 a_TexCoord;
uniform mat4 g_ModelViewProjectionMatrix;
out vec2 uv;
void main() {
    gl_Position = g_ModelViewProjectionMatrix * vec4(a_Position, 1);
    uv = a_TexCoord;
}
)GLSL",
        R"GLSL(#version 330 core
in vec2 uv;
uniform sampler2D g_Texture0, g_Texture2, g_Texture4;
uniform vec4 g_Texture0Resolution, g_Texture2Resolution, g_Texture3Resolution, g_Texture4Resolution;
uniform float g_Time, uFloat;
uniform int uInt;
uniform bool uBool;
uniform vec2 uVec2;
uniform vec3 uVec3;
uniform vec4 uVec4;
out vec4 ls_FragColor;
void main() {
    vec4 source = texture(g_Texture0, uv);
    float repeated = texture(g_Texture4, vec2(1.25, .5)).r;
    float clamped = texture(g_Texture2, vec2(1.25, .5)).r;
    bool dimensions = g_Texture0Resolution == vec4(3, 2, 3, 2) &&
        g_Texture2Resolution == vec4(2, 1, 2, 1) &&
        g_Texture3Resolution == vec4(2, 1, 1, 1) &&
        g_Texture4Resolution == vec4(2, 1, 2, 1);
    bool values = uFloat == .25 && uInt == -3 && uBool && uVec2 == vec2(.5, 1) &&
        uVec3 == vec3(.25, .5, 1) && uVec4 == vec4(1, .5, .25, .125);
    if (g_Time == 1.0 && uv.x > .5) discard;
    ls_FragColor = dimensions && values ? vec4(source.r, repeated, clamped, source.a) : vec4(1);
}
)GLSL",
        {{"uFloat", Type::Float, {.25}}, {"uInt", Type::Int, {-3}}, {"uBool", Type::Bool, {1}},
         {"uVec2", Type::Vec2, {.5, 1}}, {"uVec3", Type::Vec3, {.25, .5, 1}},
         {"uVec4", Type::Vec4, {1, .5, .25, .125}}, {"uInactive", Type::Float, {1}}},
        {{2, 0, false}, {3, 0, false, {.5, 1}}, {4, 0, true}}
    };
    Program graph;
    graph.vertex = main.vertex;
    graph.fragment = R"GLSL(#version 330 core
in vec2 uv;
uniform sampler2D g_Texture0, g_Texture3;
uniform vec4 g_Texture0Resolution, g_Texture1Resolution, g_Texture3Resolution;
out vec4 ls_FragColor;
void main() {
    vec4 source = texture(g_Texture3, uv + vec2(2., .25));
    bool dimensions = g_Texture0Resolution == vec4(2, 1, 1, 1) &&
        g_Texture1Resolution == vec4(2, 1, 2, 1) &&
        g_Texture3Resolution == vec4(3, 2, 3, 2);
    ls_FragColor = dimensions ?
        vec4(source.r, texture(g_Texture0, vec2(1.25, .5)).r, source.a, 1.) : vec4(0.);
}
)GLSL";
    graph.textures = {{0, 0, true, {.5, 1}}};
    graph.inputs = std::vector<int>{1, 3};
    Program procedural;
    procedural.vertex = main.vertex;
    procedural.fragment = R"GLSL(#version 330 core
out vec4 ls_FragColor;
void main() { ls_FragColor = vec4(0., 1., 0., 1.); }
)GLSL";
    procedural.inputs = std::vector<int>{};
    Program target = procedural;
    target.fragment = R"GLSL(#version 330 core
out vec4 ls_FragColor;
void main() {
    float red = gl_FragCoord.x < 1. && gl_FragCoord.y < 1. ? 64. : 191.;
    ls_FragColor = vec4(red, 128., 255., 128.) / 255.;
}
)GLSL";
    Program sample;
    sample.vertex = main.vertex;
    sample.fragment = R"GLSL(#version 330 core
uniform sampler2D g_Texture0;
uniform vec4 g_Texture0Resolution;
out vec4 ls_FragColor;
void main() {
    ls_FragColor = g_Texture0Resolution == vec4(2, 2, 2, 2)
        ? texture(g_Texture0, vec2(1.25, -0.75)) : vec4(0.);
}
)GLSL";

    Program malformed = main;
    malformed.uniforms.pop_back();
    malformed.uniforms.pop_back();
    SourceShaderPass pass;
    std::string error;
    assert(!pass.initialize({main, malformed}, 1, error));
    assert(error.find("uVec4") != std::string::npos);
    malformed = main;
    malformed.textures.pop_back();
    assert(!pass.initialize({malformed}, 1, error));
    assert(error.find("g_Texture4") != std::string::npos);
    malformed = main;
    malformed.vertex.replace(malformed.vertex.find("a_Position"), 10, "a_UnknownX");
    malformed.vertex.replace(malformed.vertex.find("a_Position"), 10, "a_UnknownX");
    assert(!pass.initialize({malformed}, 1, error));
    assert(error.find("a_UnknownX") != std::string::npos);
    malformed = graph;
    malformed.inputs->pop_back();
    assert(!pass.initialize({malformed}, 1, error));
    assert(error.find("g_Texture3") != std::string::npos);
    Program inverseMvp = procedural;
    inverseMvp.inverseMvp = true;
    inverseMvp.effectProjection = true;
    inverseMvp.sceneInputs = true;
    inverseMvp.fragment = R"GLSL(#version 330 core
uniform mat4 g_ModelViewProjectionMatrix, g_ModelViewProjectionMatrixInverse;
uniform mat4 g_EffectModelViewProjectionMatrix, g_EffectTextureProjectionMatrixInverse;
out vec4 ls_FragColor;
void main() {
    vec4 point = vec4(.25, -.5, .75, 1.);
    vec4 local = g_ModelViewProjectionMatrixInverse * g_ModelViewProjectionMatrix * point;
    vec4 effect = g_EffectModelViewProjectionMatrix * point;
    vec4 effectInverse = g_EffectTextureProjectionMatrixInverse * point;
    ls_FragColor = vec4(local == point && g_ModelViewProjectionMatrixInverse * point == point ? 1. : 0.,
                       effect == vec4(0., -.1875, .75, 1.) ? 1. : 0.,
                       all(lessThan(abs(effectInverse - vec4(0., -1., .75, 1.)), vec4(.00001))) ? 1. : 0.,
                       1.);
}
)GLSL";
    malformed = inverseMvp;
    malformed.inverseMvp = false;
    assert(!pass.initialize({malformed}, 0, error));
    assert(error.find("g_ModelViewProjectionMatrixInverse") != std::string::npos);
    Program inactiveInverseMvp = procedural;
    inactiveInverseMvp.inverseMvp = true;
    inactiveInverseMvp.sceneInputs = true;
    inactiveInverseMvp.fragment.insert(inactiveInverseMvp.fragment.find("out vec4"),
                                      "uniform mat4 g_ModelViewProjectionMatrixInverse;\n"
                                      "uniform vec2 g_PointerPosition;\n");
    assert(pass.initialize({inactiveInverseMvp}, 0, error));
    assert(pass.cleanup(error));
    Program accumulate = sample;
    accumulate.inputs = std::vector<int>{0};
    accumulate.fragment = R"GLSL(#version 330 core
uniform sampler2D g_Texture0;
out vec4 ls_FragColor;
void main() {
    ls_FragColor = texture(g_Texture0, vec2(.5)) + vec4(16., 32., 48., 16.) / 255.;
}
)GLSL";
    Program fitProbe = accumulate;
    fitProbe.fragment = R"GLSL(#version 330 core
uniform vec4 g_Texture0Resolution;
out vec4 ls_FragColor;
void main() { ls_FragColor = vec4(g_Texture0Resolution.xy, 0., 255.) / 255.; }
)GLSL";
    Program discard = procedural;
    discard.fragment = R"GLSL(#version 330 core
out vec4 ls_FragColor;
void main() {
    if (gl_FragCoord.x > 0.) discard;
    ls_FragColor = vec4(1.);
}
)GLSL";
    Program inspectFloat = accumulate;
    inspectFloat.fragment = R"GLSL(#version 330 core
uniform sampler2D g_Texture0;
out vec4 ls_FragColor;
void main() {
    vec4 stored = texture(g_Texture0, vec2(.5));
    ls_FragColor = vec4(stored.x == -.5 ? 255. : 0.,
                       stored.y == 0. ? 16. : stored.y == 1.5 ? 240. : 0.,
                       stored.z == 0. ? 16. : stored.z == -.25 ? 240. : 0.,
                       stored.w == 1. ? 16. : stored.w == 2. ? 240. : 0.) / 255.;
}
)GLSL";
    Program swapInspect = accumulate;
    swapInspect.inputs = std::vector<int>{0, 1, 2};
    swapInspect.fragment = R"GLSL(#version 330 core
uniform sampler2D g_Texture0, g_Texture1, g_Texture2;
out vec4 ls_FragColor;
void main() {
    ls_FragColor = vec4(texture(g_Texture0, vec2(.5)).r, texture(g_Texture1, vec2(.5)).r,
                        texture(g_Texture2, vec2(.5)).r, 1.);
}
)GLSL";
    std::vector<Program> programs{main, graph, procedural, target, sample, accumulate, fitProbe, discard, inspectFloat,
                                  swapInspect};
    const int inverseMvpIndex = int(programs.size());
    programs.push_back(inverseMvp);
    programs.resize(liveshell_source_shader::maxPrograms, procedural);
    programs.back() = main;
    if (!pass.initialize(programs, 1, error)) {
        std::fprintf(stderr, "Source shader test setup: %s\n", error.c_str());
        return 1;
    }

    Canvas source(3, 2), map(2, 1), destination(3, 2), reduced(1, 1);
    source.pixels = {31, 12, 0, 23,  65, 12, 0, 0,  80, 12, 0, 54,
                     112, 12, 0, 103,  140, 12, 0, 128,  189, 12, 0, 255};
    map.pixels = {50, 0, 0, 255, 200, 0, 0, 255};
    std::array<GLuint, 5> ids{};
    glGenTextures(GLsizei(ids.size()), ids.data());
    upload(ids[0], source);
    upload(ids[1], map);
    upload(ids[2], destination);
    upload(ids[3], reduced);
    upload(ids[4], reduced);

    const std::vector<GLuint> textures{ids[1]};
    const std::vector<const Canvas*> assets{&map};
    assert(!pass.render(ids[0], ids[0], 3, 2, 0, textures, assets, 0, error));
    assert(!pass.render(ids[0], ids[2], 3, 2, 0, {ids[2]}, assets, 0, error));
    assert(!pass.render(ids[0], ids[2], 2, 2, 0, textures, assets, 0, error));
    assert(!pass.render(ids[0], ids[2], 3, 2, int(programs.size()), textures, assets, 0, error));

    // State left by earlier draws must not affect the source shader.
    for (GLenum state : {GL_SCISSOR_TEST, GL_CULL_FACE, GL_BLEND, GL_RASTERIZER_DISCARD,
             GL_CLIP_DISTANCE0, GL_COLOR_LOGIC_OP, GL_FRAMEBUFFER_SRGB})
        glEnable(state);
    glScissor(0, 0, 1, 1);
    glCullFace(GL_FRONT_AND_BACK);
    glBlendFunc(GL_ZERO, GL_ZERO);
    glLogicOp(GL_CLEAR);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);

    GLuint readFbo = 0;
    glGenFramebuffers(1, &readFbo);
    for (int time : {0, 1}) {
        const int program = time ? liveshell_source_shader::maxPrograms - 1 : 0;
        assert(pass.render(ids[0], ids[2], 3, 2, program, textures, assets, time, error));
        glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ids[2], 0);
        assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
        glReadPixels(0, 0, 3, 2, GL_RGBA, GL_UNSIGNED_BYTE, destination.pixels.data());
        assert(glGetError() == GL_NO_ERROR);
        for (std::size_t i = 0; i < destination.pixels.size(); i += 4) {
            if (time && i / 4 % 3 == 2) {
                for (std::size_t channel = 0; channel < 4; ++channel)
                    assert(destination.pixels[i + channel] == 0);
            } else {
                assert(destination.pixels[i] == source.pixels[i]);
                assert(destination.pixels[i + 1] == 50);
                assert(destination.pixels[i + 2] == 200);
                assert(destination.pixels[i + 3] == source.pixels[i + 3]);
            }
        }
    }
    std::array<SourceShaderPass::TextureView, liveshell_source_shader::maxTextureSlot + 1> graphInputs{};
    graphInputs[1] = {ids[1], 2, 1};
    assert(!pass.render(graphInputs, ids[3], 1, 1, 1, textures, assets, 0, error));
    graphInputs[3] = {ids[3], 1, 1};
    assert(!pass.render(graphInputs, ids[3], 1, 1, 1, textures, assets, 0, error));
    graphInputs[3] = {ids[0], 3, 2};
    assert(pass.render(graphInputs, ids[3], 1, 1, 1, textures, assets, 0, error));
    glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ids[3], 0);
    assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, reduced.pixels.data());
    assert(glGetError() == GL_NO_ERROR);
    assert((reduced.pixels == std::vector<uint8_t>{189, 50, 255, 255}));
    assert(pass.render(decltype(graphInputs){},
                       ids[3], 1, 1, 2, {}, {}, 0, error));
    glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, reduced.pixels.data());
    assert(glGetError() == GL_NO_ERROR);
    assert((reduced.pixels == std::vector<uint8_t>{0, 255, 0, 255}));

    const liveshell_shine::BackdropTransform projection{{.5, .25, .125}, {.25, .5, .125}};
    assert(pass.render(decltype(graphInputs){}, ids[3], 1, 1, inverseMvpIndex,
                       {}, {}, 0, error, {}, 0, &projection));
    glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, reduced.pixels.data());
    assert(glGetError() == GL_NO_ERROR);
    assert((reduced.pixels == std::vector<uint8_t>{255, 255, 255, 255}));

    using namespace liveshell_source_shader;
    liveshell_gpu_scene::SourceShaderGraph fixed;
    Graph fixedGraph;
    auto& fixedTarget = fixedGraph.targets.emplace_back();
    fixedTarget.scale = 0;
    fixedTarget.width = fixedTarget.height = 2;
    fixedTarget.format = TargetFormat::R8;
    fixedTarget.repeat = true;
    fixedGraph.passes = {{3, 0}, {4, -1, {0, unbound, unbound, unbound, unbound, unbound, unbound, unbound}}};
    const auto checkFixedTarget = [&](const std::vector<uint8_t>& expected) {
        assert(fixed.render(fixedGraph, pass, ids[4], ids[3], 1, 1, {}, {}, 0, {}, error, {}));
        glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
        glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, reduced.pixels.data());
        assert(glGetError() == GL_NO_ERROR);
        if (reduced.pixels != expected)
            std::fprintf(stderr, "fixed target RGBA %d %d %d %d, expected %d %d %d %d\n",
                reduced.pixels[0], reduced.pixels[1], reduced.pixels[2], reduced.pixels[3],
                expected[0], expected[1], expected[2], expected[3]);
        assert(reduced.pixels == expected);
    };
    checkFixedTarget({64, 0, 0, 255});
    fixedTarget.repeat = false;
    checkFixedTarget({191, 0, 0, 255});
    fixedTarget.format = TargetFormat::Rgba8;
    checkFixedTarget({191, 128, 255, 128});
    assert(fixed.cleanup(error));

    Graph fitted;
    auto& fitTarget = fitted.targets.emplace_back();
    fitTarget.scale = 0;
    fitTarget.fit = 2;
    fitted.passes = {{2, 0}, {6, -1, {0, unbound, unbound, unbound, unbound, unbound, unbound, unbound}}};
    assert(valid(fitted, programs));
    const auto checkFit = [&](GLuint source, GLuint destination, int width, int height,
                              const std::vector<uint8_t>& expected) {
        assert(fixed.render(fitted, pass, source, destination, width, height, {}, {}, 0, {}, error, {}));
        glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destination, 0);
        glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, reduced.pixels.data());
        assert(glGetError() == GL_NO_ERROR);
        assert(reduced.pixels == expected);
    };
    checkFit(ids[0], ids[2], 3, 2, {2, 1, 0, 255});
    checkFit(ids[4], ids[3], 1, 1, {1, 1, 0, 255});
    assert(fixed.cleanup(error));

    Graph floating;
    auto& floatTarget = floating.targets.emplace_back();
    floatTarget.clear = std::array<double, 4>{-.5, 1.5, -.25, 2};
    floating.passes = {{7, 0}, {8, -1, {0, unbound, unbound, unbound, unbound, unbound, unbound, unbound}}};
    const auto checkFloat = [&](TargetFormat format, const std::vector<uint8_t>& expected) {
        floatTarget.format = format;
        assert(valid(floating, programs));
        assert(fixed.render(floating, pass, ids[4], ids[3], 1, 1, {}, {}, 0, {}, error, {}));
        glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ids[3], 0);
        glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, reduced.pixels.data());
        assert(glGetError() == GL_NO_ERROR);
        if (reduced.pixels != expected)
            std::fprintf(stderr, "Unexpected float target %d readback: %u %u %u %u\n", int(format),
                unsigned(reduced.pixels[0]), unsigned(reduced.pixels[1]),
                unsigned(reduced.pixels[2]), unsigned(reduced.pixels[3]));
        assert(reduced.pixels == expected);
    };
    checkFloat(TargetFormat::R16f, {255, 16, 16, 16});
    checkFloat(TargetFormat::Rg16f, {255, 240, 16, 16});
    checkFloat(TargetFormat::Rgba16f, {255, 240, 240, 240});
    floatTarget.scale = 0;
    floatTarget.width = floatTarget.height = maxGraphTargetExtent;
    floatTarget.history = true;
    assert(valid(floating, programs));
    assert(!fixed.render(floating, pass, ids[4], ids[3], 1, 1, {}, {}, 0, {}, error, {}, 1, 0));
    assert(error.find("budget") != std::string::npos);
    assert(fixed.cleanup(error));

    Graph feedback = fixedGraph;
    feedback.targets[0].history = true;
    feedback.passes.front() = {5, 0, {0, unbound, unbound, unbound, unbound, unbound, unbound, unbound}};
    assert(valid(feedback, programs));
    liveshell_gpu_scene::SourceShaderGraph history;
    const auto checkHistory = [&](double time, std::uint16_t key, uint8_t count, bool largerSource = false) {
        const GLuint sourceTexture = largerSource ? ids[0] : ids[4];
        const GLuint destinationTexture = largerSource ? ids[2] : ids[3];
        assert(history.render(feedback, pass, sourceTexture, destinationTexture,
                              largerSource ? 3 : 1, largerSource ? 2 : 1, {}, {}, time, {}, error, {}, key, 0));
        glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destinationTexture, 0);
        glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, reduced.pixels.data());
        assert(glGetError() == GL_NO_ERROR);
        assert((reduced.pixels == std::vector<uint8_t>{uint8_t(16 * count), uint8_t(32 * count),
                                                    uint8_t(48 * count), uint8_t(16 * count)}));
    };
    history.begin_frame(10, 320, 180);
    checkHistory(10, 1, 1);
    history.begin_frame(11, 320, 180);
    checkHistory(11, 1, 2);
    checkHistory(11, 1, 2);
    checkHistory(11, 2, 1);
    history.begin_frame(5, 320, 180);  // The effect is hidden on this frame.
    history.begin_frame(12, 320, 180);
    checkHistory(12, 1, 1);
    checkHistory(12, 2, 1);
    history.begin_frame(13, 640, 360);
    checkHistory(13, 1, 1);
    checkHistory(14, 1, 2);
    checkHistory(15, 1, 1, true);
    checkHistory(16, 1, 2, true);
    assert(!history.render(feedback, pass, ids[0], ids[2], 3, 2, {}, {}, 17, {}, error, {}));
    checkHistory(17, 1, 1, true);
    checkHistory(18, 1, 2, true);
    Graph oversized = feedback;
    oversized.targets[0].width = oversized.targets[0].height = maxGraphTargetExtent;
    oversized.targets.emplace_back();
    oversized.passes.insert(oversized.passes.begin(), {2, 1});
    assert(valid(oversized, programs));
    assert(!history.render(oversized, pass, ids[4], ids[3], 1, 1, {}, {}, 19, {}, error, {}, 2, 1));
    assert(error.find("budget") != std::string::npos);
    checkHistory(19, 1, 1, true);
    assert(history.cleanup(error));

    // Later writes overwrite only the current frame. Swaps run in authored order
    // when the result becomes the next frame's input.
    Graph swapped;
    for (double red : {16., 32., 48.}) {
        auto& target = swapped.targets.emplace_back();
        target.history = true;
        target.clear = std::array<double, 4>{red / 255., 0., 0., 0.};
    }
    swapped.passes = {{5, 0, {1, unbound, unbound, unbound, unbound, unbound, unbound, unbound}},
                      {5, 1, {0, unbound, unbound, unbound, unbound, unbound, unbound, unbound}},
                      {5, 2, {2, unbound, unbound, unbound, unbound, unbound, unbound, unbound}},
                      {5, 0, {2, unbound, unbound, unbound, unbound, unbound, unbound, unbound}},
                      {9, -1, {0, 1, 2, unbound, unbound, unbound, unbound, unbound}}};
    Pass swap;
    swap.swapSource = 0;
    swap.target = 1;
    swapped.passes.push_back(swap);
    swap.swapSource = 1;
    swap.target = 2;
    swapped.passes.push_back(swap);
    assert(valid(swapped, programs));
    const auto checkSwap = [&](double time, const std::vector<uint8_t>& expected) {
        assert(history.render(swapped, pass, ids[4], ids[3], 1, 1, {}, {}, time, {}, error, {}, 1, 0));
        glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ids[3], 0);
        glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, reduced.pixels.data());
        assert(glGetError() == GL_NO_ERROR);
        assert(reduced.pixels == expected);
    };
    checkSwap(0, {80, 64, 64, 255});
    checkSwap(1, {112, 96, 96, 255});
    checkSwap(1, {112, 96, 96, 255});
    checkSwap(2, {144, 128, 128, 255});
    checkSwap(.5, {80, 64, 64, 255});
    assert(history.cleanup(error));

    // The read-only slot acquires its next value through the trailing swaps.
    swapped.passes.erase(swapped.passes.begin() + 2);
    assert(valid(swapped, programs));
    checkSwap(0, {64, 64, 48, 255});
    checkSwap(1, {80, 80, 64, 255});
    checkSwap(1, {80, 80, 64, 255});
    checkSwap(2, {96, 96, 80, 255});
    checkSwap(.5, {64, 64, 48, 255});
    assert(history.cleanup(error));

    // Copy commits the accumulated texture to history in the normal effect chain.
    Graph copyFeedback = feedback;
    copyFeedback.targets.push_back(fixedGraph.targets[0]);
    copyFeedback.passes.front().target = 1;
    Pass copy;
    copy.target = 0;
    copy.copySource = 1;
    copyFeedback.passes.insert(copyFeedback.passes.begin() + 1, copy);
    liveshell_gpu_scene::EffectChain chain;
    assert(chain.initialize_shaders(programs, {copyFeedback}, assets.size(), error));
    liveshell_layers::Layer layer;
    layer.asset = 0;
    auto& effect = layer.effects.emplace_back();
    effect.type = "shadergraph";
    effect.shaderProgram = 0;
    effect.historyKey = 1;
    for (int time : {1, 2}) {
        chain.begin_frame(time, 320, 180);
        GLuint result = 0;
        assert(chain.render(layer, time, textures, assets, result, error));
        assert(chain.gpu_passes() == 3 && chain.cpu_layers() == 0);
        glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, result, 0);
        glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, reduced.pixels.data());
        assert(glGetError() == GL_NO_ERROR);
        assert((reduced.pixels == std::vector<uint8_t>{uint8_t(16 * time), uint8_t(32 * time),
                                                    uint8_t(48 * time), uint8_t(16 * time)}));
    }
    assert(chain.cleanup(error));

    // Read back both pointer samples and frame-state uniforms as exact RGBA8 bytes.
    Program sceneInputs = procedural;
    sceneInputs.sceneInputs = true;
    sceneInputs.fragment = R"GLSL(#version 330 core
uniform vec2 g_PointerPosition, g_PointerPositionLast;
uniform vec4 g_PointerState;
uniform float g_Frametime;
out vec4 ls_FragColor;
void main() {
    ls_FragColor = gl_FragCoord.x < 1.
        ? vec4(g_PointerPosition, g_PointerPositionLast) * (128. / 255.)
        : vec4(g_Frametime * (128. / 255.), g_PointerState.z, g_PointerState.x + g_PointerState.y, g_PointerState.w);
}
)GLSL";
    Graph sceneInputGraph;
    sceneInputGraph.passes = {{0, -1}};
    assert(chain.initialize_shaders({sceneInputs}, {sceneInputGraph}, assets.size(), error));
    effect.historyKey = 0;
    using liveshell_layers::ShaderPointer;
    const auto checkSceneInputs = [&](double time, int width, int height, const std::optional<ShaderPointer>& pointer,
                                      const std::array<uint8_t, 8>& expected) {
        chain.begin_frame(time, width, height, pointer);
        GLuint result = 0;
        assert(chain.render(layer, time, textures, assets, result, error));
        assert(chain.gpu_passes() == 1 && chain.cpu_layers() == 0);
        glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, result, 0);
        std::array<uint8_t, 8> pixels{};
        glReadPixels(0, 0, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        assert(glGetError() == GL_NO_ERROR);
        assert(pixels == expected);
    };
    const ShaderPointer first{{.125, .375}, false}, next{{.25, .75}, true}, changed{{.875, .5}, false};
    checkSceneInputs(1, 320, 180, first, {16, 48, 16, 48, 0, 0, 0, 0});
    checkSceneInputs(1.25, 320, 180, next, {32, 96, 16, 48, 32, 255, 0, 0});
    checkSceneInputs(1.25, 320, 180, changed, {32, 96, 16, 48, 32, 255, 0, 0});
    checkSceneInputs(1.5, 320, 180, changed, {112, 64, 32, 96, 32, 0, 0, 0});
    checkSceneInputs(.75, 320, 180, first, {16, 48, 16, 48, 0, 0, 0, 0});
    checkSceneInputs(1, 640, 360, next, {32, 96, 32, 96, 0, 255, 0, 0});
    checkSceneInputs(1.125, 640, 360, std::nullopt, {64, 64, 32, 96, 16, 0, 0, 0});
    assert(chain.cleanup(error));

    // Constant indices exercise GL reflection of shortened active arrays.
    Program audioInputs = procedural;
    audioInputs.audioSpectrum = true;
    audioInputs.fragment = R"GLSL(#version 330 core
uniform float g_AudioSpectrum16Left[16], g_AudioSpectrum16Right[16];
uniform float g_AudioSpectrum32Left[32], g_AudioSpectrum32Right[32];
uniform float g_AudioSpectrum64Left[64], g_AudioSpectrum64Right[64];
out vec4 ls_FragColor;
void main() {
    vec3 bands = gl_FragCoord.x < 1.
        ? vec3(g_AudioSpectrum16Left[2], g_AudioSpectrum32Left[1], g_AudioSpectrum64Left[59])
        : vec3(g_AudioSpectrum16Right[2], g_AudioSpectrum32Right[1], g_AudioSpectrum64Right[59]);
    ls_FragColor = vec4(bands * (128. / 255.), 1.);
}
)GLSL";
    Program unflaggedAudio = audioInputs;
    unflaggedAudio.audioSpectrum = false;
    SourceShaderPass audioReflection;
    assert(!audioReflection.initialize({unflaggedAudio}, assets.size(), error));
    assert(error.find("g_AudioSpectrum") != std::string::npos);
    assert(chain.initialize_shaders({audioInputs}, {sceneInputGraph}, assets.size(), error));
    using liveshell_web_audio::Spectrum;
    Spectrum spectrum{};
    spectrum[2] = .25f;
    spectrum[3] = .5f;
    spectrum[8] = .125f;
    spectrum[9] = .375f;
    spectrum[10] = .625f;
    spectrum[11] = .875f;
    spectrum[59] = .75f;
    spectrum[64 + 2] = .5f;
    spectrum[64 + 3] = .75f;
    spectrum[64 + 9] = .125f;
    spectrum[64 + 10] = .25f;
    spectrum[64 + 11] = .375f;
    spectrum[64 + 59] = .25f;
    const auto checkAudioInputs = [&](const std::optional<Spectrum>& samples, const std::array<uint8_t, 8>& expected) {
        chain.begin_frame(1, 320, 180, {}, samples);
        GLuint result = 0;
        assert(chain.render(layer, 1, textures, assets, result, error));
        assert(chain.gpu_passes() == 1 && chain.cpu_layers() == 0);
        glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, result, 0);
        std::array<uint8_t, 8> pixels{};
        glReadPixels(0, 0, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        assert(glGetError() == GL_NO_ERROR);
        assert(pixels == expected);
    };
    checkAudioInputs(spectrum, {64, 48, 96, 255, 24, 80, 32, 255});
    checkAudioInputs(std::nullopt, {0, 0, 0, 255, 0, 0, 0, 255});
    spectrum.back() = 1.25f;
    chain.begin_frame(1, 320, 180, {}, spectrum);
    GLuint invalidAudioResult = 0;
    assert(!chain.render(layer, 1, textures, assets, invalidAudioResult, error));
    assert(error.find("Invalid source shader audio spectrum") != std::string::npos);
    assert(chain.cleanup(error));

    // Shake computes its pulse in the vertex shader before the fragment samples the image.
    Program audioPulse = procedural;
    audioPulse.audioSpectrum = true;
    audioPulse.uniforms = {
        {"g_AudioFrequencyMin", Type::Float, {14}}, {"g_AudioFrequencyMax", Type::Float, {15}},
        {"g_AudioBounds", Type::Vec2, {0, 1}}, {"g_AudioPower", Type::Float, {2}},
        {"g_AudioMultiply", Type::Float, {1.25}}
    };
    audioPulse.vertex = R"GLSL(#version 330 core
in vec3 a_Position;
uniform mat4 g_ModelViewProjectionMatrix;
uniform float g_AudioSpectrum16Left[16], g_AudioSpectrum16Right[16];
uniform float g_AudioFrequencyMin, g_AudioFrequencyMax, g_AudioPower, g_AudioMultiply;
uniform vec2 g_AudioBounds;
out vec3 audioResponse;
float pulse(float amplitude) {
    float response = smoothstep(g_AudioBounds.x, g_AudioBounds.y, amplitude);
    return clamp(pow(response, g_AudioPower), 0., 1.) * g_AudioMultiply;
}
void main() {
    gl_Position = g_ModelViewProjectionMatrix * vec4(a_Position, 1.);
    vec2 sum = vec2(0.);
    for (int band = int(g_AudioFrequencyMin); band <= int(g_AudioFrequencyMax); ++band) {
        sum += vec2(g_AudioSpectrum16Left[band], g_AudioSpectrum16Right[band]);
    }
    vec2 average = sum / (g_AudioFrequencyMax - g_AudioFrequencyMin + 1.);
    audioResponse = vec3(pulse(average.x), pulse(average.y), pulse((average.x + average.y) * .5));
}
)GLSL";
    audioPulse.fragment = R"GLSL(#version 330 core
in vec3 audioResponse;
out vec4 ls_FragColor;
void main() { ls_FragColor = vec4(audioResponse, 1.); }
)GLSL";
    assert(chain.initialize_shaders({audioPulse}, {sceneInputGraph}, assets.size(), error));
    Spectrum pulseSpectrum{};
    for (int bin = 0; bin < 4; ++bin) {
        pulseSpectrum[52 + bin] = 1.f;
        pulseSpectrum[56 + bin] = .625f;
        pulseSpectrum[60 + bin] = .875f;
        pulseSpectrum[64 + 60 + bin] = .5f;
    }
    // The inclusive range averages to .75 left, .25 right, and .5 stereo before shaping.
    checkAudioInputs(pulseSpectrum, {227, 8, 80, 255, 227, 8, 80, 255});
    checkAudioInputs(std::nullopt, {0, 0, 0, 255, 0, 0, 0, 255});
    assert(chain.cleanup(error));

    // A copy can also read a history target before its writer, including R8.
    Graph copyPrevious = copyFeedback;
    for (auto& target : copyPrevious.targets) target.format = TargetFormat::R8;
    copyPrevious.passes = {copy, {5, 0, {1, unbound, unbound, unbound, unbound, unbound, unbound, unbound}},
                           {4, -1, {1, unbound, unbound, unbound, unbound, unbound, unbound, unbound}}};
    copyPrevious.passes[0].target = 1;
    copyPrevious.passes[0].copySource = 0;
    assert(valid(copyPrevious, programs));
    for (int time : {1, 2, 3}) {
        assert(history.render(copyPrevious, pass, ids[4], ids[3], 1, 1, {}, {}, time, {}, error, {}, 1, 0));
        glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ids[3], 0);
        glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, reduced.pixels.data());
        assert(glGetError() == GL_NO_ERROR);
        assert((reduced.pixels == std::vector<uint8_t>{uint8_t(16 * (time - 1)), 0, 0, 255}));
    }
    assert(history.cleanup(error));

    assert(pass.cleanup(error));
    assert(pass.initialize({main}, 1, error));
    assert(pass.cleanup(error));
    glDeleteFramebuffers(1, &readFbo);
    glDeleteTextures(GLsizei(ids.size()), ids.data());
    check_local_pixel_geometry();
    check_mixed_background_captures(context, main);
    check_puppet_local_effects(context, main);
    check_animated_textures(context, main);
    check_artwork(context, main);
    assert(context.cleanup());
    std::fprintf(stderr, "source shader GPU test passed\n");
}
