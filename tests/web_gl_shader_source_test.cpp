#include "../tools/gpu/web_gl_shader_source.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

#ifdef LIVESHELL_TEST_WEBGL_MESA
#include "../tools/gpu/frame_renderer.hpp"
#endif

using liveshell_web::normalize_webgl2_shader;
using liveshell_web::normalize_webgl1_shader;

static void verify_legacy_normalization() {
    std::string translated,error;
    assert(normalize_webgl1_shader("attribute vec2 p; varying vec2 uv;",translated,error,false));
    assert(translated.find("in vec2 p; out vec2 uv;")!=std::string::npos);
    assert(normalize_webgl1_shader(R"GLSL(
/* Leading comments are legal. */
#version 100
#ifdef GL_ES
precision mediump float;
#endif
varying vec2 uv;
uniform sampler2D texture;
void main(){gl_FragColor=texture2D(texture,uv);}
)GLSL",translated,error,true));
    assert(translated.find("#ifdef ls_webgl_es")!=std::string::npos);
    assert(translated.find("layout(location = 0) out vec4 ls_webgl_frag_color;")!=std::string::npos);
    assert(translated.find("ls_webgl_texture2D(texture,uv)")!=std::string::npos);
    const auto previous=translated;
    for(const auto invalid:{"#version 300 es\nvoid main(){}","#version 100\n#version 100",
                            "#inc\\\nlude \"local.glsl\"","#extension GL_EXT_shadow_samplers : enable",
                            "float ls_webgl_frag_color;"}){
        assert(!normalize_webgl1_shader(invalid,translated,error,true));
        assert(translated==previous&&!error.empty());
    }
}

static constexpr std::string_view legacy_derivatives_fragment =
    "#version 100\r\n"
    "#exten\\\r\n"
    "sion GL_OES_standard_derivatives:require /* derivatives */\r\n"
    "#ifdef GL_OES_standard_derivatives\r\n"
    "void main(){vec2 p=gl_FragCoord.xy;gl_FragColor=vec4(dFdx(p.x),dFdy(p.y),fwidth(p.x),1.0);}\r\n"
    "#else\r\n"
    "#error expected derivative support\r\n"
    "#endif\r\n";

static void verify_legacy_derivatives() {
    std::string translated, error;
    assert(normalize_webgl1_shader(legacy_derivatives_fragment, translated, error, true, true));
    assert(translated.find("#define ls_webgl_standard_derivatives 1\n") != std::string::npos);
    assert(translated.find("#ifdef ls_webgl_standard_derivatives") != std::string::npos);
    assert(translated.find("#extension") == std::string::npos);
    const auto body = translated.find("#line 1\n") + std::string_view("#line 1\n").size();
    const auto main = translated.find("void main", body);
    assert(std::count(translated.begin() + body, translated.begin() + main, '\n') == 4);
    assert(normalize_webgl1_shader(legacy_derivatives_fragment, translated, error, true));
    assert(translated.find("#error required extension unavailable") != std::string::npos);

    for (const auto behavior : {"enable", "warn", "disable"}) {
        const auto source = std::string("#extension GL_OES_standard_derivatives : ") + behavior +
            "\n#ifdef GL_OES_standard_derivatives\n#endif\nvoid main(){}\n";
        assert(normalize_webgl1_shader(source, translated, error, true, true));
        assert(translated.find("#define ls_webgl_standard_derivatives 1\n") != std::string::npos);
        assert(normalize_webgl1_shader(source, translated, error, true));
        assert(translated.find("#define ls_webgl_standard_derivatives") == std::string::npos);
        assert(translated.find("#ifdef ls_webgl_standard_derivatives") != std::string::npos);
    }
    for (const auto invalid : {"#extension GL_OES_standard_derivatives require",
                                "#extension GL_OES_standard_derivatives : banana",
                                "#extension GL_OES_standard_derivatives : enable require",
                                "#extension GL_EXT_shadow_samplers : enable",
                                "#include \"local.glsl\""}) {
        assert(!normalize_webgl1_shader(invalid, translated, error, true, true));
        assert(!error.empty());
    }
}

static void verify_legacy_texture_lod() {
    const std::string_view source = R"GLSL(#version 100
#ifdef GL_EXT_shader_texture_lod
#extension GL_EXT_shader_texture_lod : require
#endif
uniform sampler2D image;
uniform samplerCube cubeImage;
void main() {
    vec2 p = vec2(0.5);
    vec3 q = vec3(p, 1.0);
    vec4 r = vec4(q, 1.0);
    gl_FragColor = texture2DLodEXT(image, p, 1.0) + textureCubeLodEXT(cubeImage, q, 1.0)
        + texture2DProjLodEXT(image, q, 1.0) + texture2DProjLodEXT(image, r, 1.0)
        + texture2DGradEXT(image, p, p, p) + textureCubeGradEXT(cubeImage, q, q, q)
        + texture2DProjGradEXT(image, q, p, p) + texture2DProjGradEXT(image, r, p, p);
}
)GLSL";
    std::string translated, error;
    assert(normalize_webgl1_shader(source, translated, error, true, false, true) && error.empty());
    assert(translated.find("#define ls_webgl_shader_texture_lod 1\n") != std::string::npos);
    assert(translated.find("#ifdef ls_webgl_shader_texture_lod\n#define texture2DLodEXT") != std::string::npos);
    assert(translated.find("#line 4\n#endif") != std::string::npos);
    for (const auto signature : {
             "texture2DLodEXT(sampler2D s, vec2 p, float lod) { return textureLod(s, p, lod); }",
             "textureCubeLodEXT(samplerCube s, vec3 p, float lod) { return textureLod(s, p, lod); }",
             "texture2DProjLodEXT(sampler2D s, vec3 p, float lod) { return textureProjLod(s, p, lod); }",
             "texture2DProjLodEXT(sampler2D s, vec4 p, float lod) { return textureProjLod(s, p, lod); }",
             "texture2DGradEXT(sampler2D s, vec2 p, vec2 dx, vec2 dy) { return textureGrad(s, p, dx, dy); }",
             "textureCubeGradEXT(samplerCube s, vec3 p, vec3 dx, vec3 dy) { return textureGrad(s, p, dx, dy); }",
             "texture2DProjGradEXT(sampler2D s, vec3 p, vec2 dx, vec2 dy) { return textureProjGrad(s, p, dx, dy); }",
             "texture2DProjGradEXT(sampler2D s, vec4 p, vec2 dx, vec2 dy) { return textureProjGrad(s, p, dx, dy); }"}) {
        assert(translated.find(std::string("ls_webgl_") + signature) != std::string::npos);
    }
    assert(translated.find("#extension") == std::string::npos);

    assert(normalize_webgl1_shader(source, translated, error, true, true));
    assert(translated.find("#ifdef ls_webgl_shader_texture_lod\n#error required extension unavailable")
           != std::string::npos);
    assert(!normalize_webgl1_shader("#extension GL_EXT_shader_texture_lod : unknown",
                                    translated, error, true, false, true));
    assert(error == "Invalid GL_EXT_shader_texture_lod behavior");

    for (const auto behavior : {"enable", "warn"}) {
        const auto vertex = std::string("#extension GL_EXT_shader_texture_lod : ") + behavior +
            "\n#define OPTIONAL_LOD texture2DLodEXT\n#define OPTIONAL_GRAD texture2DGradEXT\n"
            "#extension GL_EXT_shader_texture_lod : disable\n";
        assert(normalize_webgl1_shader(vertex, translated, error, false, false, true));
        assert(translated.find("#define texture2DLodEXT") == std::string::npos);
        assert(translated.find("#define texture2DGradEXT ls_webgl_texture2DGradEXT\n#line 2\n") != std::string::npos);
        assert(translated.find("#undef texture2DGradEXT\n#line 5") != std::string::npos);
        assert(normalize_webgl1_shader(vertex, translated, error, false));
        assert(translated.find("ls_webgl_shader_texture_lod") == std::string::npos);
        assert(translated.find("#define texture2DGradEXT") == std::string::npos);
    }
    assert(normalize_webgl1_shader("#ifdef GL_EXT_shader_texture_lod\n"
                                   "#define OPTIONAL_LOD texture2DLodEXT\n#endif", translated, error, true, false, true));
    assert(translated.find("#ifdef ls_webgl_shader_texture_lod") != std::string::npos);
    assert(translated.find("#define texture2DLodEXT") == std::string::npos);
}

static constexpr std::string_view vertex = R"GLSL(
/* Authored shaders can have a comment before the version. */
#version 300 es
precision highp float;
out mediump vec2 uv;
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
    uv = p;
}
)GLSL";

static constexpr std::string_view fragment = R"GLSL(#version 300 es
precision mediump float;
precision highp usampler2D;
uniform highp usampler2D image;
in mediump vec2 uv;
layout(location = 0) out lowp vec4 color;
void main() { color = vec4(texture(image, uv)) / 255.0; }
)GLSL";

static void reject(std::string_view input, std::string_view why) {
    std::string output = "previous translation", error;
    assert(!normalize_webgl2_shader(input, output, error));
    assert(output == "previous translation");
    assert(error.find(why) != std::string::npos);
}

#ifdef LIVESHELL_TEST_WEBGL_MESA
static GLuint compile(GLenum type, const std::string& source) {
    const auto shader = glCreateShader(type);
    const char* code = source.c_str();
    glShaderSource(shader, 1, &code, nullptr);
    glCompileShader(shader);
    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (!compiled) {
        char log[2048]{};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        std::fprintf(stderr, "%s\n", log);
    }
    assert(compiled == GL_TRUE);
    return shader;
}

static void verify_mesa(const std::string& vertex_source, const std::string& fragment_source) {
    liveshell_frame::GpuRenderer context;
    assert(context.begin_frame({1, 320, 180, 0}));
    const auto vert = compile(GL_VERTEX_SHADER, vertex_source);
    const auto frag = compile(GL_FRAGMENT_SHADER, fragment_source);
    const auto program = glCreateProgram();
    glAttachShader(program, vert);
    glAttachShader(program, frag);
    glLinkProgram(program);
    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    assert(linked == GL_TRUE);
    glDeleteProgram(program);
    glDeleteShader(frag);
    glDeleteShader(vert);
    std::puts("OpenGL compiled and linked the normalized shaders");
}

static constexpr std::string_view integer_fragment = R"GLSL(#version 300 es
precision highp int;
precision highp usampler2D;
uniform usampler2D samples;
layout(location = 0) out uvec4 pixel;
void main() {
    int row = int(gl_FragCoord.y);
    int lanes = row / 6 + 1;
    uvec4 sampleBits = texelFetch(samples, ivec2(int(gl_FragCoord.x), 0), 0);
    uvec4 x = uvec4(sampleBits.x, sampleBits.y, ~sampleBits.x, ~sampleBits.y);
    uvec4 y = uvec4(sampleBits.y, sampleBits.x, ~sampleBits.y, sampleBits.x ^ sampleBits.y);
    ivec4 sx = ivec4(x), sy = ivec4(y);
    int offset = int(sampleBits.z), bits = int(sampleBits.w);
    uvec4 extracted = uvec4(0u), high = uvec4(0u), low = uvec4(0u);
    ivec4 signedExtracted = ivec4(0), signedHigh = ivec4(0), signedLow = ivec4(0);
    if (lanes == 1) {
        extracted.x = bitfieldExtract(x.x, offset, bits);
        signedExtracted.x = bitfieldExtract(sx.x, offset, bits);
        umulExtended(x.x, y.x, high.x, low.x);
        imulExtended(sx.x, sy.x, signedHigh.x, signedLow.x);
    } else if (lanes == 2) {
        extracted.xy = bitfieldExtract(x.xy, offset, bits);
        signedExtracted.xy = bitfieldExtract(sx.xy, offset, bits);
        umulExtended(x.xy, y.xy, high.xy, low.xy);
        imulExtended(sx.xy, sy.xy, signedHigh.xy, signedLow.xy);
    } else if (lanes == 3) {
        extracted.xyz = bitfieldExtract(x.xyz, offset, bits);
        signedExtracted.xyz = bitfieldExtract(sx.xyz, offset, bits);
        umulExtended(x.xyz, y.xyz, high.xyz, low.xyz);
        imulExtended(sx.xyz, sy.xyz, signedHigh.xyz, signedLow.xyz);
    } else {
        extracted = bitfieldExtract(x, offset, bits);
        signedExtracted = bitfieldExtract(sx, offset, bits);
        umulExtended(x, y, high, low);
        imulExtended(sx, sy, signedHigh, signedLow);
    }
    switch (row % 6) {
        case 0: pixel = extracted; break;
        case 1: pixel = uvec4(signedExtracted); break;
        case 2: pixel = high; break;
        case 3: pixel = low; break;
        case 4: pixel = uvec4(signedHigh); break;
        default: pixel = uvec4(signedLow); break;
    }
}
)GLSL";

using Words = std::array<std::uint32_t,4>;

static std::int64_t signed_word(std::uint32_t word) {
    return word < 0x80000000u ? std::int64_t(word) : std::int64_t(word) - (std::int64_t(1)<<32);
}

static std::array<Words,6> integer_reference(const Words& sample) {
    const Words x{sample[0],sample[1],~sample[0],~sample[1]};
    const Words y{sample[1],sample[0],~sample[1],sample[0]^sample[1]};
    const auto offset=signed_word(sample[2]), bits=signed_word(sample[3]);
    std::array<Words,6> result{};
    for (std::size_t lane=0;lane<x.size();++lane) {
        if (offset>=0 && offset<32 && bits>0 && bits<=32-offset) {
            const auto magnitude=std::uint64_t(1)<<bits;
            const auto field=(std::uint64_t(x[lane])>>offset)&(magnitude-1);
            result[0][lane]=std::uint32_t(field);
            result[1][lane]=std::uint32_t(field < magnitude/2 ? field : field-magnitude);
        }
        const std::uint64_t product=std::uint64_t(x[lane])*y[lane];
        const std::uint64_t signedProduct=std::uint64_t(signed_word(x[lane])*signed_word(y[lane]));
        result[2][lane]=std::uint32_t(product>>32);
        result[3][lane]=std::uint32_t(product);
        result[4][lane]=std::uint32_t(signedProduct>>32);
        result[5][lane]=std::uint32_t(signedProduct);
    }
    return result;
}

static std::vector<Words> draw_words(const std::string& vertex_source, std::string_view fragment_source,
                                     const std::vector<Words>& inputs, GLsizei height) {
    std::string compiled_fragment,error;
    assert(normalize_webgl2_shader(fragment_source,compiled_fragment,error));
    liveshell_frame::GpuRenderer context;
    assert(context.begin_frame({1,320,180,0}));
    const auto vert=compile(GL_VERTEX_SHADER,vertex_source);
    const auto frag=compile(GL_FRAGMENT_SHADER,compiled_fragment);
    const auto program=glCreateProgram();
    glAttachShader(program,vert);
    glAttachShader(program,frag);
    glLinkProgram(program);
    GLint linked=GL_FALSE;
    glGetProgramiv(program,GL_LINK_STATUS,&linked);
    assert(linked==GL_TRUE);

    const GLsizei width=GLsizei(inputs.size());
    GLuint vao=0,framebuffer=0,textures[2]{};
    glGenVertexArrays(1,&vao);
    glBindVertexArray(vao);
    glGenTextures(2,textures);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D,textures[1]);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA32UI,width,height,0,GL_RGBA_INTEGER,GL_UNSIGNED_INT,nullptr);
    glGenFramebuffers(1,&framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER,framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,textures[1],0);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    assert(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);

    glBindTexture(GL_TEXTURE_2D,textures[0]);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA32UI,width,1,0,GL_RGBA_INTEGER,GL_UNSIGNED_INT,inputs.data());
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program,"samples"),0);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glViewport(0,0,width,height);
    glDrawArrays(GL_TRIANGLES,0,3);
    std::vector<Words> pixels(inputs.size()*height);
    glReadPixels(0,0,width,height,GL_RGBA_INTEGER,GL_UNSIGNED_INT,pixels.data());
    assert(glGetError()==GL_NO_ERROR);
    glDeleteFramebuffers(1,&framebuffer);
    glDeleteTextures(2,textures);
    glDeleteVertexArrays(1,&vao);
    glDeleteProgram(program);
    glDeleteShader(frag);
    glDeleteShader(vert);
    return pixels;
}

static void verify_integer_mesa(const std::string& vertex_source) {
    std::vector<Words> inputs={
        {0xffffffffu,0xffffffffu,0,32},
        {0x80000000u,0x80000000u,31,1},
        {0x80000000u,0xffffffffu,30,2},
        {0xffffu,0x10001u,0,17},
        {0x80000000u,1,0,32},
        {0x7fffffffu,0x7fffffffu,0,31},
        {0x98abcdefu,0x76543210u,0xffffffffu,10},
        {0x98abcdefu,0x76543210u,31,2},
        {0x98abcdefu,0x76543210u,0,0xffffffffu},
        {0x98abcdefu,0x76543210u,0,0x7fffffffu}
    };
    std::uint32_t random=0x137396bdu;
    const auto next=[&]{random=random*1664525u+1013904223u;return random;};
    for (std::uint32_t offset=0;offset<=32;++offset)
        for (std::uint32_t bits=0;bits<=32-offset;++bits)
            inputs.push_back({next(),next(),offset,bits});
    constexpr GLsizei height=24;
    const auto pixels=draw_words(vertex_source,integer_fragment,inputs,height);
    for (std::size_t column=0;column<inputs.size();++column) {
        const auto reference=integer_reference(inputs[column]);
        for (std::size_t row=0;row<std::size_t(height);++row) {
            Words expected=reference[row%reference.size()];
            std::fill(expected.begin()+row/reference.size()+1,expected.end(),0u);
            const auto& actual=pixels[row*inputs.size()+column];
            if (actual!=expected) {
                std::fprintf(stderr,"Integer shader mismatch at input %zu, row %zu\n",column,row);
                assert(actual==expected);
            }
        }
    }
    std::printf("Exact integer shader readback matched %zu cases in 24 scalar/vector result rows\n",inputs.size());
}

static void verify_ldexp_mesa(const std::string& vertex_source) {
    constexpr std::string_view shader=R"GLSL(#version 300 es
precision highp float;
precision highp int;
precision highp usampler2D;
uniform usampler2D samples;
layout(location = 0) out uvec4 pixel;
void main() {
    uvec4 sampleBits = texelFetch(samples, ivec2(int(gl_FragCoord.x), 0), 0);
    vec4 value = uintBitsToFloat(sampleBits.xzxz ^ uvec4(0u,0u,0x80000000u,0x80000000u));
    ivec4 scale = ivec4(sampleBits.ywyw);
    int row = int(gl_FragCoord.y);
    vec4 result = vec4(0.0);
    if (row == 0) result.x = ldexp(value.x, scale.x);
    if (row == 1) result.xy = ldexp(value.xy, scale.xy);
    if (row == 2) result.xyz = ldexp(value.xyz, scale.xyz);
    if (row == 3) result = ldexp(value, scale);
    pixel = floatBitsToUint(result);
}
)GLSL";
    constexpr std::uint32_t values[]{
        0u,1u,2u,3u,0x00400000u,0x007fffffu,0x00800000u,0x00800001u,
        0x3f800000u,0x3fc00000u,0x7f7fffffu,0x7f800000u
    };
    constexpr int scales[]{
        std::numeric_limits<int>::min(),-512,-280,-277,-151,-150,-149,-148,
        -127,-126,-25,-24,-23,-1,0,1,23,24,126,127,128,277,512,std::numeric_limits<int>::max()
    };
    std::vector<Words> inputs;
    for (auto bits:values)
        for (int scale:scales)
            inputs.push_back({bits,std::uint32_t(scale),bits,-std::uint32_t(scale)});
    std::uint32_t random=0xe76c0be9u;
    const auto next=[&]{random=random*1664525u+1013904223u;return random;};
    const auto finite=[&]{
        const auto bits=next();
        return (bits&0x7f800000u)==0x7f800000u ? bits^0x00800000u : bits;
    };
    for (int i=0;i<512;++i)
        inputs.push_back({finite(),std::uint32_t(int(next()%601)-300),
                          finite(),std::uint32_t(int(next()%601)-300)});
    const auto pixels=draw_words(vertex_source,shader,inputs,4);
    for (std::size_t column=0;column<inputs.size();++column) {
        Words expected{};
        for (unsigned lane=0;lane<4;++lane) {
            const unsigned pair=(lane%2)*2;
            const auto bits=inputs[column][pair]^(lane>=2 ? 0x80000000u : 0u);
            float value;
            static_assert(sizeof(value)==sizeof(bits));
            std::memcpy(&value,&bits,sizeof(value));
            const float result=std::scalbn(value,int(signed_word(inputs[column][pair+1])));
            std::memcpy(&expected[lane],&result,sizeof(result));
            const auto& actual=pixels[lane*inputs.size()+column];
            if (actual!=expected) {
                std::fprintf(stderr,"ldexp shader mismatch at input %zu, row %u\n",column,lane);
                assert(actual==expected);
            }
        }
    }
    std::printf("Exact ldexp readback matched %zu cases across scalar/vector result rows\n",inputs.size());
}
#endif

static void verify_legacy_draw_buffers() {
    constexpr std::string_view source = R"GLSL(
#ifdef GL_EXT_draw_buffers
#extension GL_EXT_draw_buffers : require
void main() { gl_FragData[gl_MaxDrawBuffers - 1] = vec4(1.0); }
#else
void main() { gl_FragColor = vec4(0.5); }
#endif
)GLSL";
    std::string translated, error;
    assert(normalize_webgl1_shader(source, translated, error, true, false, false, 4));
    assert(translated.find("#define ls_webgl_draw_buffers 1\n") != std::string::npos);
    assert(translated.find("const int ls_webgl_max_draw_buffers = 4;\n") != std::string::npos);
    assert(translated.find("#ifdef ls_webgl_draw_buffers\n#undef ls_webgl_frag_data\n") !=
           std::string::npos);
    assert(translated.find("layout(location = 0) out vec4 ls_webgl_frag_outputs[4];") !=
           std::string::npos);
    assert(translated.find("ls_webgl_mrt_values[i] = vec4(0.0);") <
           translated.find("    ls_webgl_main();"));
    assert(translated.find("ls_webgl_frag_data[ls_webgl_max_draw_buffers - 1]") != std::string::npos);
    assert(normalize_webgl1_shader(source, translated, error, true));
    assert(translated.find("#define ls_webgl_draw_buffers 1\n") == std::string::npos);
    assert(translated.find("#ifdef ls_webgl_draw_buffers\n#error required extension unavailable") !=
           std::string::npos);
    assert(translated.find("const int ls_webgl_max_draw_buffers = 1;\n") != std::string::npos);
    assert(translated.find("ls_webgl_frag_outputs[1]") != std::string::npos);

    for (const auto* behavior : {"enable", "warn", "disable"}) {
        const std::string colorSource = std::string("#extension GL_EXT_draw_buffers : ") + behavior +
            "\nvoid main(){gl_FragColor = vec4(1.0);}";
        assert(normalize_webgl1_shader(colorSource, translated, error, true, false, false, 8));
        if (std::string_view(behavior) == "disable") {
            assert(translated.find("ls_webgl_frag_outputs") == std::string::npos);
        } else {
            assert(translated.find("ls_webgl_frag_outputs[8]") != std::string::npos);
            assert(translated.find("ls_webgl_frag_outputs[i] = ls_webgl_mrt_values[0];") !=
                   std::string::npos);
        }
    }
    assert(normalize_webgl1_shader("#extension GL_EXT_draw_buffers:enable\n"
        "#extension GL_EXT_draw_buffers:disable\nvoid main(){gl_FragColor=vec4(1);}",
        translated, error, true, false, false, 4));
    assert(translated.find("#undef ls_webgl_draw_buffers_active\n") != std::string::npos);
    assert(!normalize_webgl1_shader("#extension GL_EXT_draw_buffers:unknown",
        translated, error, true, false, false, 4));
    assert(error == "Invalid GL_EXT_draw_buffers behavior");
}

static constexpr std::string_view legacy_fragment_depth = R"GLSL(
#ifdef GL_EXT_frag_depth
#extension GL_EXT_frag_depth : require
#define WRITE_DEPTH gl_FragDepthEXT = 0.25
#else
#define WRITE_DEPTH
#endif
void main() { WRITE_DEPTH; gl_FragColor = vec4(1.0); }
)GLSL";

static void verify_legacy_fragment_depth() {
    constexpr std::string_view alias = "#define ls_webgl_frag_depth_value gl_FragDepth\n";
    std::string translated, error;
    assert(normalize_webgl1_shader(legacy_fragment_depth, translated, error, true, false, false, 1, true));
    assert(translated.find("#define ls_webgl_frag_depth 1\n") != std::string::npos);
    assert(translated.find("#ifdef ls_webgl_frag_depth\n") < translated.find(alias));
    assert(translated.find("#define WRITE_DEPTH ls_webgl_frag_depth_value = 0.25") != std::string::npos);
    assert(normalize_webgl1_shader(legacy_fragment_depth, translated, error, true));
    assert(translated.find("#define ls_webgl_frag_depth 1\n") == std::string::npos);
    assert(translated.find("#ifdef ls_webgl_frag_depth\n#error required extension unavailable\n") !=
           std::string::npos);
    assert(translated.find(alias) == std::string::npos);

    for (const auto* behavior : {"enable", "warn"}) {
        const std::string source = std::string("#extension GL_EXT_frag_depth:") + behavior +
            "\nvoid main() { gl_FragDepthEXT = 0.25; }";
        assert(normalize_webgl1_shader(source, translated, error, true, false, false, 1, true));
        assert(translated.find(alias) != std::string::npos);
        assert(normalize_webgl1_shader(source, translated, error, false, false, false, 1, true));
        assert(translated.find("#define ls_webgl_frag_depth 1\n") != std::string::npos);
        assert(translated.find(alias) == std::string::npos);
        assert(normalize_webgl1_shader(source, translated, error, true));
        assert(translated.find(alias) == std::string::npos);
    }
    assert(normalize_webgl1_shader("#extension GL_EXT_frag_depth:enable\n"
        "#extension GL_EXT_frag_depth:disable\nvoid main(){gl_FragDepthEXT=0.25;}",
        translated, error, true, false, false, 1, true));
    const auto disable = translated.find("#undef ls_webgl_frag_depth_value\n");
    assert(translated.find(alias) < disable && disable != std::string::npos);
    assert(disable < translated.find("void main(){ls_webgl_frag_depth_value=0.25;}"));
    assert(normalize_webgl1_shader("void main(){gl_FragDepthEXT=0.25;}",
        translated, error, true, false, false, 1, true));
    assert(translated.find(alias) == std::string::npos);
    assert(!normalize_webgl1_shader("#extension GL_EXT_frag_depth:unknown",
        translated, error, true, false, false, 1, true));
    assert(error == "Invalid GL_EXT_frag_depth behavior");
}

int main() {
    verify_legacy_normalization();
    verify_legacy_derivatives();
    verify_legacy_texture_lod();
    verify_legacy_draw_buffers();
    verify_legacy_fragment_depth();
    std::string error = "previous error", translated_vertex, translated_fragment;
    assert(normalize_webgl2_shader(vertex, translated_vertex, error) && error.empty());
    assert(normalize_webgl2_shader(fragment, translated_fragment, error) && error.empty());
    assert(translated_fragment == "#version 330 core" + std::string(fragment.substr(fragment.find('\n'))));
    assert(translated_vertex.find("precision highp float;") != std::string::npos);
    const std::string_view mixed = "\r\n/* first\r\nlast */\t # version /* numbers */ 300 es /* trailing\r\n"
        "comment */\r\n#define FACTOR (\\\r\n 1.0)\r\n/* #extension ignored : require */\r\n";
    std::string translated;
    assert(normalize_webgl2_shader(mixed, translated, error));
    assert(std::count(mixed.begin(), mixed.end(), '\n') == std::count(translated.begin(), translated.end(), '\n'));
    assert(translated.find("#version 330 core\r\n") != std::string::npos);
    assert(translated.substr(translated.find("#define")) == mixed.substr(mixed.find("#define")));
    assert(normalize_webgl2_shader("#version 300 es", translated, error));
    assert(translated == "#version 330 core");
    translated = "#version 300 es\nvoid main(){}";
    assert(normalize_webgl2_shader(translated, translated, error));
    assert(translated == "#version 330 core\nvoid main(){}");

    const std::string_view guarded = "\r\n/* first */\r\n#version 300 es\r\n"
        "#if (__VERSION__ == 300)\r\n"
        "uint bitfieldExtract(uint x, int o, int n) { return x; }\r\n"
        "#endif\r\n"
        "void main(){ uint x=bitfieldExtract(7u,1,2); }\r\n";
    assert(normalize_webgl2_shader(guarded,translated,error));
    assert(translated.find("#define bitfieldExtract ls_webgl_bitfield_extract\n#line 4\n")!=std::string::npos);
    assert(translated.substr(translated.find("#if (__VERSION__ == 300)"))==
        guarded.substr(guarded.find("#if (__VERSION__ == 300)")));
    assert(normalize_webgl2_shader("#version 300 es\n"
        "uint bitfieldExtract(uint x, int o, int n) { return x + 3u; }\n"
        "void main(){ uint x=bitfieldExtract(7u,1,2); }\n",translated,error));
    assert(translated.find("ls_webgl_bitfield_extract")==std::string::npos);
    const std::string_view scaleGuarded = "#version 300 es\n"
        "#if __VERSION__ == 300\nfloat ldexp(float x, int n) { return x; }\n#endif\n"
        "float fma(float a, float b, float c) { return a * b + c; }\n"
        "void main(){ float x = ldexp(fma(1.0, 2.0, 3.0), 5); }\n";
    assert(normalize_webgl2_shader(scaleGuarded,translated,error));
    assert(translated.find("#define ldexp ls_webgl_ldexp\n#line 2\n")!=std::string::npos);
    assert(translated.substr(translated.find("#if __VERSION__"))==scaleGuarded.substr(scaleGuarded.find("#if __VERSION__")));
    assert(normalize_webgl2_shader("#version 300 es\n"
        "float ldexp(float x, int n) { return x; }\n"
        "void main(){ float x=ldexp(1.0, 2); }\n",translated,error));
    assert(translated.find("ls_webgl_ldexp")==std::string::npos);
    assert(normalize_webgl2_shader("#version 300 es\n"
        "// bitfieldExtract imulExtended\nvoid main(){ uint my_umulExtended=0u; }\n",translated,error));
    assert(translated.find("ls_webgl_")==std::string::npos);
    assert(normalize_webgl2_shader("#version 300 es\n"
        "void main(){ int a,b; imulExtended(1,2,a,b); vec2 x=unpackHalf2x16(0u); }\n",translated,error,true));
    assert(translated.find("#extension GL_ARB_shading_language_packing : require\n") <
        translated.find("void ls_webgl_mul_bits("));
    assert(translated.find("#define umulExtended")==std::string::npos);

    reject("", "#version 300 es");
    reject("//version\n/* nothing */", "#version 300 es");
    reject("#version 320 es", "#version 300 es");
    reject("#version 300 core", "#version 300 es");
    reject("#version 300 es extra", "#version 300 es");
    reject("precision highp float;\n#version 300 es", "#version 300 es");
    reject("#version 300 e\\\ns", "one line");
    reject("#version 300 es\n # /* comment */ version 300 es", "Duplicate");
    reject("#version 300 es\n#extension GL_EXT_shader_texture_lod : require", "extensions");
    reject("#version 300 es\r\n/*before*/ #exte\\\r\nnsion GL_EXT_shadow_samplers : enable", "extensions");
    reject("#version 300 es\n#include \"common.glsl\"", "standalone");
    reject("#version 300 es\nvoid main(){ uint a=bitfieldExtract(ls_webgl_field_mask(0,32),0,32); }",
        "reserved compatibility identifier");
    reject("#version 300 es\n/* unterminated", "Unterminated");
    reject(std::string_view("#version 300 es\0rest", 20), "NUL");
    std::string at_limit = "#version 300 es\n";
    at_limit.resize(liveshell_web::max_webgl2_shader_bytes, ' ');
    assert(normalize_webgl2_shader(at_limit, translated, error));
    at_limit.push_back(' ');
    reject(at_limit, "1 MiB");
#ifdef LIVESHELL_TEST_WEBGL_MESA
    verify_mesa(translated_vertex, translated_fragment);
    std::string derivatives;
    assert(normalize_webgl1_shader(legacy_derivatives_fragment, derivatives, error, true, true));
    verify_mesa(translated_vertex, derivatives);
    for (const bool fragmentDepth : {false, true}) {
        std::string depth;
        assert(normalize_webgl1_shader(legacy_fragment_depth, depth, error, true, false, false, 1, fragmentDepth));
        verify_mesa(translated_vertex, depth);
    }
    verify_integer_mesa(translated_vertex);
    verify_ldexp_mesa(translated_vertex);
#endif
    std::puts("WebGL shader source normalization tests passed");
}
