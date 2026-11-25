// Normalize standalone WebGL shader sources for desktop OpenGL. GPL-3.0.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace liveshell_web {
inline constexpr std::size_t max_webgl1_shader_bytes = 1024 * 1024;
inline constexpr std::size_t max_webgl2_shader_bytes = 1024 * 1024;

namespace web_gl_shader_source_detail {
constexpr std::string_view line_breaks = "\r\n";
constexpr std::string_view horizontal_space = " \t\v\f";
constexpr std::string_view whitespace = " \t\v\f\r\n";

inline std::size_t continuation_length(std::string_view source, std::size_t offset) {
    if (source[offset] != '\\' || offset + 1 == source.size()) return 0;
    if (source[offset + 1] == '\n') return 2;
    if (source[offset + 1] != '\r') return 0;
    return offset + 2 < source.size() && source[offset + 2] == '\n' ? 3 : 2;
}

inline void blank(std::string& source, std::size_t begin, std::size_t end) {
    for (; begin < end; ++begin)
        if (source[begin] != '\r' && source[begin] != '\n') source[begin] = ' ';
}

inline bool blank_comments(std::string& source) {
    for (std::size_t at = 0; (at = source.find('/', at)) != std::string::npos;) {
        const auto start = at++;
        if (at == source.size()) break;
        if (source[at] == '/') {
            at = source.find_first_of(line_breaks, at + 1);
            if (at == std::string::npos) at = source.size();
        } else if (source[at] == '*') {
            at = source.find("*/", at + 1);
            if (at == std::string::npos) return false;
            at += 2;
        } else {
            continue;
        }
        blank(source, start, at);
    }
    return true;
}

inline std::string_view directive_name(std::string_view& line) {
    const auto hash = line.find_first_not_of(horizontal_space);
    if (hash == std::string_view::npos || line[hash] != '#') return {};
    const auto start = line.find_first_not_of(horizontal_space, hash + 1);
    if (start == std::string_view::npos) return {};
    const auto end = line.find_first_not_of(
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_", start);
    const auto name = line.substr(start, end - start);
    line.remove_prefix(end == std::string_view::npos ? line.size() : end);
    return name;
}

inline std::string_view word(std::string_view& line) {
    const auto start = line.find_first_not_of(horizontal_space);
    if (start == std::string_view::npos) return {};
    const auto end = line.find_first_of(horizontal_space, start);
    const auto token = line.substr(start, end - start);
    line.remove_prefix(end == std::string_view::npos ? line.size() : end);
    return token;
}

inline bool identifier_char(char value) {
    return (value>='a'&&value<='z')||(value>='A'&&value<='Z')||
        (value>='0'&&value<='9')||value=='_';
}

inline bool has_identifier(std::string_view source,std::string_view identifier) {
    for(std::size_t at=0;(at=source.find(identifier,at))!=std::string_view::npos;at+=identifier.size()){
        const auto after=at+identifier.size();
        if((at==0||!identifier_char(source[at-1]))&&
            (after==source.size()||!identifier_char(source[after])))return true;
    }
    return false;
}

inline bool declared_compatibility_function(std::string_view source,std::string_view name) {
    for (std::size_t at = 0; (at = source.find(name, at)) != std::string_view::npos; at += name.size()) {
        if (at == 0 || identifier_char(source[at-1])) continue;
        const auto after = source.find_first_not_of(whitespace, at+name.size());
        if (after == std::string_view::npos || source[after] != '(') continue;
        const auto last = source.find_last_not_of(whitespace, at-1);
        if (last == std::string_view::npos) continue;
        auto first = last;
        while (first && identifier_char(source[first-1])) --first;
        const auto type = source.substr(first, last-first+1);
        if (type == "void" || type == "int" || type == "uint" ||
            type == "ivec2" || type == "ivec3" || type == "ivec4" ||
            type == "uvec2" || type == "uvec3" || type == "uvec4" ||
            type == "float" || type == "vec2" || type == "vec3" || type == "vec4") return true;
    }
    return false;
}

inline bool es300_only(std::string_view condition) {
    std::string compact;
    for (char value : condition)
        if (horizontal_space.find(value) == std::string_view::npos && value != '(' && value != ')') compact += value;
    return compact == "__VERSION__==300" || compact == "300==__VERSION__" || compact == "0";
}

// Desktop will skip the explicit ES-only helper guards used by authored
// shaders. Look past them when checking for collisions, without touching the
// shader body or evaluating the author's general preprocessor conditions.
inline std::string desktop_declarations(std::string_view source) {
    std::string result(source);
    std::vector<bool> excluded;
    unsigned excluded_depth = 0;
    for (auto at = source.find_first_not_of(line_breaks); at != std::string_view::npos;) {
        const auto next = source.find_first_of(line_breaks,at);
        auto line = source.substr(at,next-at);
        const auto directive = directive_name(line);
        if (directive == "if" || directive == "ifdef" || directive == "ifndef") {
            const bool skip = directive == "if" && es300_only(line);
            excluded.push_back(skip);
            excluded_depth += skip;
        } else if (!excluded.empty() && (directive == "elif" || directive == "else" || directive == "endif")) {
            excluded_depth -= excluded.back();
            excluded.pop_back();
            if (directive != "endif") {
                const bool skip = directive == "elif" && es300_only(line);
                excluded.push_back(skip);
                excluded_depth += skip;
            }
        } else if (excluded_depth) {
            blank(result,at,next == std::string_view::npos ? source.size() : next);
        }
        at = source.find_first_not_of(line_breaks,next);
    }
    return result;
}

// GLSL ES 3.00 has half packing built-ins that need a desktop extension in
// GLSL 3.30. Use core integer and bit-cast operations on both driver paths.
inline constexpr std::string_view half_packing=R"GLSL(
uint ls_webgl_to_half(float x) {
    uint full = floatBitsToUint(x);
    uint sign = (full >> 16u) & 0x8000u;
    uint magnitude = full & 0x7fffffffu;
    if (magnitude > 0x7f800000u) return sign | 0x7e00u | ((magnitude >> 13u) & 0x01ffu);
    if (magnitude >= 0x477ff000u) return sign | 0x7c00u;
    if (magnitude >= 0x38800000u) {
        uint rounded = magnitude + 0x0fffu + ((magnitude >> 13u) & 1u);
        return sign | ((rounded - 0x38000000u) >> 13u);
    }
    if (magnitude <= 0x33000000u) return sign;
    uint significand = (magnitude & 0x007fffffu) | 0x00800000u;
    uint shift = 126u - (magnitude >> 23u);
    uint rounded = significand + (1u << (shift - 1u)) - 1u + ((significand >> shift) & 1u);
    return sign | (rounded >> shift);
}
float ls_webgl_from_half(uint halfBits) {
    uint sign = (halfBits & 0x8000u) << 16u;
    uint exponent = (halfBits >> 10u) & 31u;
    uint fraction = halfBits & 0x03ffu;
    if (exponent == 0u) {
        if (fraction == 0u) return uintBitsToFloat(sign);
        float x = float(fraction) * (1.0 / 16777216.0);
        return sign == 0u ? x : -x;
    }
    uint fullExponent = exponent == 31u ? 255u : exponent + 112u;
    return uintBitsToFloat(sign | (fullExponent << 23u) | (fraction << 13u));
}
uint ls_webgl_pack_half_2x16(vec2 v) {
    return ls_webgl_to_half(v.x) | (ls_webgl_to_half(v.y) << 16u);
}
vec2 ls_webgl_unpack_half_2x16(uint v) {
    return vec2(ls_webgl_from_half(v), ls_webgl_from_half(v >> 16u));
}
#define packHalf2x16 ls_webgl_pack_half_2x16
#define unpackHalf2x16 ls_webgl_unpack_half_2x16
)GLSL";

// These GLSL 4.x integer operations are also used in hand-authored ES 3.00
// compatibility code. Work in unsigned bits and never shift by a full word.
inline constexpr std::string_view bitfield_extract=R"GLSL(
uint ls_webgl_field_mask(int offset, int bits) {
    if (offset < 0 || offset >= 32 || bits <= 0 || bits > 32 - offset) return 0u;
    return 0xffffffffu >> uint(32 - bits);
}
uint ls_webgl_bitfield_extract(uint value, int offset, int bits) {
    uint mask = ls_webgl_field_mask(offset, bits);
    if (mask == 0u) return 0u;
    return (value >> uint(offset)) & mask;
}
int ls_webgl_bitfield_extract(int value, int offset, int bits) {
    uint mask = ls_webgl_field_mask(offset, bits);
    if (mask == 0u) return 0;
    uint field = (uint(value) >> uint(offset)) & mask;
    if ((field & (1u << uint(bits - 1))) != 0u) field |= ~mask;
    return int(field);
}
)GLSL";

inline constexpr std::string_view multiply_bits=R"GLSL(
void ls_webgl_mul_bits(uint x, uint y, out uint high, out uint low) {
    uint x0 = x & 0xffffu, x1 = x >> 16u;
    uint y0 = y & 0xffffu, y1 = y >> 16u;
    // Carry the lower 16-bit limbs into each cross product. Each cross
    // product plus its carry fits in a uint before the next split.
    uint bottom = x0 * y0;
    uint left = x1 * y0 + (bottom >> 16u);
    uint right = x0 * y1 + (left & 0xffffu);
    high = x1 * y1 + (left >> 16u) + (right >> 16u);
    low = (right << 16u) | (bottom & 0xffffu);
}
)GLSL";

inline constexpr std::string_view signed_multiply=R"GLSL(
void ls_webgl_signed_mul_bits(int x, int y, out int high, out int low) {
    uint highBits, lowBits;
    uint ux = uint(x), uy = uint(y);
    ls_webgl_mul_bits(ux, uy, highBits, lowBits);
    // Sign-extending either operand adds a correction in the upper word.
    highBits -= ((ux >> 31u) * uy + (uy >> 31u) * ux);
    high = int(highBits);
    low = int(lowBits);
}
)GLSL";

// Scale binary32 without intermediate overflow or underflow. The result is
// rounded once to nearest-even, including at the normal/subnormal boundary.
inline constexpr std::string_view scale_binary32=R"GLSL(
float ls_webgl_ldexp(float value, int scale) {
    uint raw = floatBitsToUint(value);
    uint sign = raw & 0x80000000u;
    uint magnitude = raw & 0x7fffffffu;
    if (magnitude == 0u || magnitude >= 0x7f800000u) return value;
    int exponent = int(magnitude >> 23u);
    uint significand = magnitude & 0x007fffffu;
    if (exponent == 0) {
        // Converting a 23-bit integer to float is exact. Its resulting
        // exponent gives the left shift to normalize the subnormal input.
        int shift = 150 - int(floatBitsToUint(float(significand)) >> 23u);
        significand <<= uint(shift);
        exponent = 1 - shift;
    } else {
        significand |= 0x00800000u;
    }
    exponent += clamp(scale, -512, 512);
    if (exponent >= 255) return uintBitsToFloat(sign | 0x7f800000u);
    if (exponent > 0)
        return uintBitsToFloat(sign | (uint(exponent) << 23u) | (significand & 0x007fffffu));
    if (exponent < -23) return uintBitsToFloat(sign);
    uint shift = uint(1 - exponent);
    uint rounded = significand >> shift;
    uint bias = (1u << (shift - 1u)) - 1u + (rounded & 1u);
    return uintBitsToFloat(sign | ((significand + bias) >> shift));
}
)GLSL";

inline void append_ldexp_vectors(std::string& library) {
    for (char size = '2'; size <= '4'; ++size) {
        const auto type = std::string("vec") + size;
        library += type + " ls_webgl_ldexp(" + type + " value, i" + type + " scale) {\n"
            "    " + type + " result;\n"
            "    for (int i = 0; i < " + size + "; ++i) result[i] = ls_webgl_ldexp(value[i], scale[i]);\n"
            "    return result;\n"
            "}\n";
    }
}

inline void append_extract_vectors(std::string& library) {
    for (const auto prefix : {"ivec", "uvec"}) {
        for (char size = '2'; size <= '4'; ++size) {
            const auto type = std::string(prefix) + size;
            library += type + " ls_webgl_bitfield_extract(" + type + " value, int offset, int bits) {\n"
                "    " + type + " result;\n"
                "    for (int i = 0; i < " + size + "; ++i)\n"
                "        result[i] = ls_webgl_bitfield_extract(value[i], offset, bits);\n"
                "    return result;\n"
                "}\n";
        }
    }
}

inline void append_multiply_vectors(std::string& library, const std::string& function, const char* prefix) {
    for (char size = '2'; size <= '4'; ++size) {
        const auto type = std::string(prefix) + size;
        library += "void " + function + "(" + type + " x, " + type + " y, out " + type + " high, out " + type + " low) {\n"
            "    for (int i = 0; i < " + size + "; ++i)\n"
            "        " + function + "(x[i], y[i], high[i], low[i]);\n"
            "}\n";
    }
}
} // namespace web_gl_shader_source_detail

inline bool normalize_webgl1_shader(std::string_view input, std::string& output, std::string& error,
                                   bool fragment, bool standardDerivatives = false,
                                   bool shaderTextureLod = false, int maxDrawBuffers = 1,
                                   bool fragmentDepth = false) {
    using namespace web_gl_shader_source_detail;
    constexpr std::string_view derivativesExtension = "GL_OES_standard_derivatives";
    constexpr std::string_view textureLodExtension = "GL_EXT_shader_texture_lod";
    constexpr std::string_view drawBuffersExtension = "GL_EXT_draw_buffers";
    constexpr std::string_view fragmentDepthExtension = "GL_EXT_frag_depth";
    const bool drawBuffers = maxDrawBuffers >= 4;
    const auto fail = [&](const char* reason) { error = reason; return false; };
    if (input.size() > max_webgl1_shader_bytes) return fail("WebGL1 shader source exceeds 1 MiB");
    if (input.find('\0') != std::string_view::npos) return fail("WebGL1 shader source contains NUL");

    std::string lexical;
    lexical.reserve(input.size());
    std::size_t splicedLines = 0;
    for (std::size_t at = 0; at < input.size();) {
        const auto splice = continuation_length(input, at);
        if (splice) {
            at += splice;
            ++splicedLines;
            continue;
        }
        const char value = input[at++];
        lexical += value;
        if (!splicedLines || line_breaks.find(value) == std::string_view::npos) continue;
        if (value == '\r') {
            // Keep CRLF together, including when the padding follows a lone CR.
            if (at < input.size() && input[at] == '\n') ++at;
            lexical += '\n';
        }
        lexical.append(splicedLines, '\n');
        splicedLines = 0;
    }
    if (splicedLines) lexical.append(splicedLines, '\n');
    if (!blank_comments(lexical)) return fail("Unterminated WebGL1 shader comment");
    const std::string_view scanned(lexical);
    const auto first = scanned.find_first_not_of(whitespace);
    if (first == std::string_view::npos) return fail("WebGL1 shader source is empty");
    struct ExtensionDirective {
        std::size_t begin, end;
        bool enabled;
    };
    std::vector<ExtensionDirective> lodDirectives, drawBufferDirectives, fragmentDepthDirectives;
    for (auto at = first; at != std::string_view::npos;) {
        const auto next = scanned.find_first_of(line_breaks, at);
        auto line = scanned.substr(at, next - at);
        const auto name = directive_name(line);
        if (name == "version") {
            if (at != first || word(line) != "100" || !word(line).empty())
                return fail("WebGL1 shader version must be #version 100 at the start of the source");
            blank(lexical, at, next == std::string_view::npos ? scanned.size() : next);
        }
        if (name == "extension") {
            const auto colon = line.find(':');
            auto extension = line.substr(0, colon);
            const auto extensionName = word(extension);
            const bool lod = extensionName == textureLodExtension;
            const bool draw = extensionName == drawBuffersExtension;
            const bool depth = extensionName == fragmentDepthExtension;
            if (!lod && !draw && !depth && extensionName != derivativesExtension)
                return fail("WebGL1 shader extensions are unsupported");
            if (colon == std::string_view::npos || !word(extension).empty())
                return fail(lod ? "Invalid GL_EXT_shader_texture_lod directive" :
                            draw ? "Invalid GL_EXT_draw_buffers directive" :
                            depth ? "Invalid GL_EXT_frag_depth directive" :
                                  "Invalid GL_OES_standard_derivatives directive");
            line.remove_prefix(colon + 1);
            const auto behavior = word(line);
            if ((behavior != "enable" && behavior != "require" && behavior != "warn" &&
                 behavior != "disable") || !word(line).empty())
                return fail(lod ? "Invalid GL_EXT_shader_texture_lod behavior" :
                            draw ? "Invalid GL_EXT_draw_buffers behavior" :
                            depth ? "Invalid GL_EXT_frag_depth behavior" :
                                  "Invalid GL_OES_standard_derivatives behavior");
            const auto end = next == std::string_view::npos ? scanned.size() : next;
            const bool unavailableRequirement =
                !(lod ? shaderTextureLod : draw ? drawBuffers : depth ? fragmentDepth :
                                                                       standardDerivatives) &&
                behavior == "require";
            if (lod && shaderTextureLod) lodDirectives.push_back({at, end, behavior != "disable"});
            if (draw && drawBuffers) drawBufferDirectives.push_back({at, end, behavior != "disable"});
            if (depth && ((fragmentDepth && fragment) || unavailableRequirement))
                fragmentDepthDirectives.push_back({at, end, behavior != "disable"});
            blank(lexical, at, end);
            if (!depth && unavailableRequirement) {
                // Let the driver evaluate any enclosing preprocessor conditions.
                constexpr std::string_view unavailable = "#error required extension unavailable";
                constexpr auto directiveOverhead = std::string_view("#extension :require").size();
                static_assert(unavailable.size() <= directiveOverhead + textureLodExtension.size() &&
                              unavailable.size() <= directiveOverhead + derivativesExtension.size() &&
                              unavailable.size() <= directiveOverhead + drawBuffersExtension.size());
                auto offset = at;
                for (char character : unavailable) lexical[offset++] = character;
            }
        }
        if (name == "include") return fail("WebGL1 shaders must be standalone");
        at = scanned.find_first_not_of(line_breaks, next);
    }

    std::string body;
    body.reserve(scanned.size());
    const bool usesColor = fragment && has_identifier(scanned, "gl_FragColor");
    const bool usesData = fragment && has_identifier(scanned, "gl_FragData");
    const bool usesDrawBufferLimit = has_identifier(scanned, "gl_MaxDrawBuffers");
    bool wrapOutputs = false;
    if (usesColor || usesData) {
        for (const auto& directive : drawBufferDirectives) wrapOutputs |= directive.enabled;
    }
    struct TextureFunction {
        std::string_view sourceName, helperName, desktopName, sampler, coordinates;
        bool explicitLod;
        bool used = false;
    };
    TextureFunction textureFunctions[] = {
        {"texture2D", "ls_webgl_texture2D", "texture", "sampler2D", "vec2", false},
        {"textureCube", "ls_webgl_textureCube", "texture", "samplerCube", "vec3", false},
        {"texture2DProj", "ls_webgl_texture2DProj", "textureProj", "sampler2D", "vec3", false},
        {"texture2DLod", "ls_webgl_texture2DLod", "textureLod", "sampler2D", "vec2", true},
        {"textureCubeLod", "ls_webgl_textureCubeLod", "textureLod", "samplerCube", "vec3", true},
        {"texture2DProjLod", "ls_webgl_texture2DProjLod", "textureProjLod", "sampler2D", "vec3", true},
    };
    struct LodFunction {
        std::string_view sourceName, helperName, desktopName, sampler, coordinates;
        std::string_view gradient;
        bool projected;
        bool used = false;
    };
    LodFunction lodFunctions[] = {
        {"texture2DLodEXT", "ls_webgl_texture2DLodEXT", "textureLod", "sampler2D", "vec2", {}, false},
        {"textureCubeLodEXT", "ls_webgl_textureCubeLodEXT", "textureLod", "samplerCube", "vec3", {}, false},
        {"texture2DProjLodEXT", "ls_webgl_texture2DProjLodEXT", "textureProjLod", "sampler2D", "vec3", {}, true},
        {"texture2DGradEXT", "ls_webgl_texture2DGradEXT", "textureGrad", "sampler2D", "vec2", "vec2", false},
        {"textureCubeGradEXT", "ls_webgl_textureCubeGradEXT", "textureGrad", "samplerCube", "vec3", "vec3", false},
        {"texture2DProjGradEXT", "ls_webgl_texture2DProjGradEXT", "textureProjGrad", "sampler2D", "vec3", "vec2", true},
    };
    bool usesLodFunctions = false;
    if (!lodDirectives.empty()) {
        for (auto& function : lodFunctions) {
            function.used = (fragment || !function.gradient.empty()) && has_identifier(scanned, function.sourceName);
            usesLodFunctions |= function.used;
        }
    }
    std::size_t lineNumber = 1;
    auto nextLodDirective = lodDirectives.begin();
    auto nextDrawBufferDirective = drawBufferDirectives.begin();
    auto nextFragmentDepthDirective = fragmentDepthDirectives.begin();
    for (std::size_t at = 0; at < scanned.size();) {
        if (nextFragmentDepthDirective != fragmentDepthDirectives.end() &&
            at == nextFragmentDepthDirective->begin) {
            // Emit changes inside the source's preprocessor conditions.
            if (!fragmentDepth) body += "#error required extension unavailable\n";
            else if (nextFragmentDepthDirective->enabled)
                body += "#define ls_webgl_frag_depth_value gl_FragDepth\n";
            else body += "#undef ls_webgl_frag_depth_value\n";
            body += "#line " + std::to_string(lineNumber + 1);
            at = nextFragmentDepthDirective->end;
            ++nextFragmentDepthDirective;
            continue;
        }
        if (wrapOutputs && nextDrawBufferDirective != drawBufferDirectives.end() &&
            at == nextDrawBufferDirective->begin) {
            // Keep the extension state under the shader's own preprocessor conditions.
            body += "#undef ls_webgl_frag_data\n";
            if (nextDrawBufferDirective->enabled) {
                body += "#define ls_webgl_frag_data ls_webgl_mrt_values\n";
                body += "#define ls_webgl_draw_buffers_active 1\n";
            } else {
                body += "#define ls_webgl_frag_data ls_webgl_legacy_values\n";
                body += "#undef ls_webgl_draw_buffers_active\n";
            }
            body += "#line " + std::to_string(lineNumber + 1);
            at = nextDrawBufferDirective->end;
            ++nextDrawBufferDirective;
            continue;
        }
        if (usesLodFunctions && nextLodDirective != lodDirectives.end() && at == nextLodDirective->begin) {
            // Put the alias changes inside any authored preprocessor conditions.
            for (const auto& function : lodFunctions) {
                if (!function.used) continue;
                body += nextLodDirective->enabled ? "#define " : "#undef ";
                body += function.sourceName;
                if (nextLodDirective->enabled) {
                    body += ' ';
                    body += function.helperName;
                }
                body += '\n';
            }
            body += "#line " + std::to_string(lineNumber + 1);
            at = nextLodDirective->end;
            ++nextLodDirective;
            continue;
        }
        if (!identifier_char(scanned[at])) {
            if (scanned[at] == '\n' || (scanned[at] == '\r' &&
                (at + 1 == scanned.size() || scanned[at + 1] != '\n'))) ++lineNumber;
            body += scanned[at++];
            continue;
        }
        const auto begin = at++;
        while (at < scanned.size() && identifier_char(scanned[at])) ++at;
        auto token = scanned.substr(begin, at - begin);
        constexpr std::string_view reservedPrefix = "ls_webgl_";
        if (token.substr(0, reservedPrefix.size()) == reservedPrefix)
            return fail("WebGL1 shader uses a reserved compatibility identifier");
        if (token == "attribute" && !fragment) token = "in";
        else if (token == "varying") token = fragment ? "in" : "out";
        else if (token == "gl_FragColor" && fragment) {
            token = wrapOutputs ? "ls_webgl_frag_color_value" :
                usesData ? "ls_webgl_frag_outputs[0]" : "ls_webgl_frag_color";
        } else if (token == "gl_FragData" && fragment) {
            token = wrapOutputs ? "ls_webgl_frag_data" : "ls_webgl_frag_outputs";
        } else if (token == "gl_MaxDrawBuffers") {
            token = "ls_webgl_max_draw_buffers";
        } else if (token == "main" && wrapOutputs) {
            token = "ls_webgl_main";
        } else if (token == "GL_ES" || token == "GL_FRAGMENT_PRECISION_HIGH") token = "ls_webgl_es";
        else if (token == "__VERSION__") token = "ls_webgl_version";
        else if (token == derivativesExtension) token = "ls_webgl_standard_derivatives";
        else if (token == textureLodExtension) token = "ls_webgl_shader_texture_lod";
        else if (token == drawBuffersExtension) token = "ls_webgl_draw_buffers";
        else if (token == fragmentDepthExtension) token = "ls_webgl_frag_depth";
        else if (token == "gl_FragDepthEXT") token = "ls_webgl_frag_depth_value";
        else if (token.substr(0, 7) == "texture") {
            for (auto& function : textureFunctions) {
                if (token != function.sourceName || (fragment && function.explicitLod)) continue;
                token = function.helperName;
                function.used = true;
                break;
            }
        }
        body.append(token);
    }

    std::string normalized = "#version 330 core\n#define ls_webgl_es 1\n#define ls_webgl_version 100\n";
    if (standardDerivatives) normalized += "#define ls_webgl_standard_derivatives 1\n";
    if (shaderTextureLod) normalized += "#define ls_webgl_shader_texture_lod 1\n";
    if (drawBuffers) normalized += "#define ls_webgl_draw_buffers 1\n";
    if (fragmentDepth) normalized += "#define ls_webgl_frag_depth 1\n";
    const auto drawBufferLimit = std::to_string(drawBuffers ? maxDrawBuffers : 1);
    if (usesDrawBufferLimit)
        normalized += "const int ls_webgl_max_draw_buffers = " + drawBufferLimit + ";\n";
    if (wrapOutputs) {
        normalized += "vec4 ls_webgl_mrt_values[" + drawBufferLimit + "];\n";
        normalized += "vec4 ls_webgl_legacy_values[1];\n";
        normalized += "#define ls_webgl_frag_data ls_webgl_legacy_values\n";
        if (usesColor && usesData) {
            normalized += "bool ls_webgl_uses_frag_color = false;\n";
            normalized += "int ls_webgl_color_index() { ls_webgl_uses_frag_color = true; return 0; }\n";
        }
        const std::string_view colorIndex = usesData ? "ls_webgl_color_index()" : "0";
        if (usesColor) {
            normalized += "#define ls_webgl_frag_color_value ls_webgl_frag_data[";
            normalized += colorIndex;
            normalized += "]\n";
        }
    } else if (usesData) {
        normalized += "layout(location = 0) out vec4 ls_webgl_frag_outputs[1];\n";
    } else if (usesColor) {
        normalized += "layout(location = 0) out vec4 ls_webgl_frag_color;\n";
    }
    // Resolve desktop built-ins before authored globals can shadow them.
    for (const auto& function : textureFunctions) {
        if (!function.used) continue;
        const auto appendOverload = [&](std::string_view coordinates, bool extra) {
            normalized += "vec4 ";
            normalized += function.helperName;
            normalized += '(';
            normalized += function.sampler;
            normalized += " s, ";
            normalized += coordinates;
            normalized += extra ? " p, float extra) { return " : " p) { return ";
            normalized += function.desktopName;
            normalized += extra ? "(s, p, extra); }\n" : "(s, p); }\n";
        };
        appendOverload(function.coordinates, function.explicitLod);
        if (fragment) appendOverload(function.coordinates, true);
        if (function.sourceName == "texture2DProj" || function.sourceName == "texture2DProjLod") {
            appendOverload("vec4", function.explicitLod);
            if (fragment) appendOverload("vec4", true);
        }
    }
    for (const auto& function : lodFunctions) {
        if (!function.used) continue;
        const auto appendOverload = [&](std::string_view coordinates) {
            normalized += "vec4 ";
            normalized += function.helperName;
            normalized += '(';
            normalized += function.sampler;
            normalized += " s, ";
            normalized += coordinates;
            normalized += " p, ";
            if (function.gradient.empty()) {
                normalized += "float lod) { return ";
                normalized += function.desktopName;
                normalized += "(s, p, lod); }\n";
            } else {
                normalized += function.gradient;
                normalized += " dx, ";
                normalized += function.gradient;
                normalized += " dy) { return ";
                normalized += function.desktopName;
                normalized += "(s, p, dx, dy); }\n";
            }
        };
        appendOverload(function.coordinates);
        if (function.projected) appendOverload("vec4");
    }
    normalized += "#line 1\n";
    normalized += body;
    if (wrapOutputs) {
        normalized += "\n#ifdef ls_webgl_draw_buffers_active\n"
            "layout(location = 0) out vec4 ls_webgl_frag_outputs[" + drawBufferLimit + "];\n"
            "void main() {\n"
            "    for (int i = 0; i < " + drawBufferLimit + "; ++i) ls_webgl_mrt_values[i] = vec4(0.0);\n"
            "    ls_webgl_main();\n"
            "    for (int i = 0; i < " + drawBufferLimit + "; ++i)\n";
        const char* element = !usesColor ? "i" : usesData ? "ls_webgl_uses_frag_color ? 0 : i" : "0";
        normalized += std::string("        ls_webgl_frag_outputs[i] = ls_webgl_mrt_values[") + element + "];\n";
        normalized += "}\n#else\n"
            "layout(location = 0) out vec4 ls_webgl_frag_color;\n"
            "void main() {\n"
            "    ls_webgl_main();\n"
            "    ls_webgl_frag_color = ls_webgl_legacy_values[0];\n"
            "}\n#endif\n";
    }
    output = std::move(normalized);
    error.clear();
    return true;
}

inline bool normalize_webgl2_shader(std::string_view input, std::string& output, std::string& error,
                                   bool nativeHalfPacking=false) {
    using namespace web_gl_shader_source_detail;
    const auto fail = [&](const char* reason) { error = reason; return false; };
    if (input.size() > max_webgl2_shader_bytes) return fail("WebGL2 shader source exceeds 1 MiB");
    if (input.find('\0') != std::string_view::npos) return fail("WebGL2 shader source contains NUL");

    // Line splicing precedes comment removal. Keep physical offsets for the
    // version line, and pass the original shader body to the driver.
    std::string lexical;
    std::vector<std::uint32_t> offsets;
    lexical.reserve(input.size());
    offsets.reserve(input.size());
    for (std::size_t at = 0; at < input.size();) {
        const auto splice = continuation_length(input, at);
        if (splice) { at += splice; continue; }
        offsets.push_back(static_cast<std::uint32_t>(at));
        lexical.push_back(input[at++]);
    }
    if (!blank_comments(lexical)) return fail("Unterminated WebGL2 shader comment");
    const auto first = lexical.find_first_not_of(whitespace);
    if (first == std::string::npos) return fail("WebGL2 shader must start with #version 300 es");
    const std::string_view scanned(lexical);
    const auto end = scanned.find_first_of(line_breaks, first);
    auto version = scanned.substr(first, end - first);
    if (directive_name(version) != "version" || word(version) != "300" || word(version) != "es" ||
        version.find_first_not_of(horizontal_space) != std::string_view::npos)
        return fail("WebGL2 shader must start with #version 300 es");

    const auto physical_start = offsets[first];
    const auto physical_end = input.find_first_of(line_breaks, physical_start);
    const auto last = scanned.find_last_not_of(horizontal_space, end == std::string_view::npos ? end : end - 1);
    if (offsets[last] >= physical_end) return fail("WebGL2 shader version must be on one line");

    for (auto at = end; at != std::string_view::npos;) {
        at = scanned.find_first_not_of(line_breaks, at);
        if (at == std::string_view::npos) break;
        const auto next = scanned.find_first_of(line_breaks, at);
        auto line = scanned.substr(at, next - at);
        const auto name = directive_name(line);
        if (name == "version") return fail("Duplicate WebGL2 shader version directive");
        if (name == "extension") return fail("WebGL2 shader extensions are unsupported");
        if (name == "include") return fail("WebGL2 shaders must be standalone");
        at = next;
    }

    const auto body = scanned.find_first_not_of(whitespace, end);
    std::string normalized(input);
    blank(normalized, 0, body == std::string_view::npos ? input.size() : offsets[body]);
    normalized.replace(physical_start, physical_end - physical_start, "#version 330 core");
    const bool half = has_identifier(lexical,"packHalf2x16") || has_identifier(lexical,"unpackHalf2x16");
    bool extract = has_identifier(lexical,"bitfieldExtract");
    bool umul = has_identifier(lexical,"umulExtended");
    bool imul = has_identifier(lexical,"imulExtended");
    bool ldexp = has_identifier(lexical,"ldexp");
    if(extract || umul || imul || ldexp){
        const auto declarations=desktop_declarations(scanned);
        extract=extract&&!declared_compatibility_function(declarations,"bitfieldExtract");
        umul=umul&&!declared_compatibility_function(declarations,"umulExtended");
        imul=imul&&!declared_compatibility_function(declarations,"imulExtended");
        ldexp=ldexp&&!declared_compatibility_function(declarations,"ldexp");
    }
    if(half || extract || umul || imul || ldexp) {
        if(lexical.find("ls_webgl_")!=std::string::npos)return fail("WebGL2 shader uses a reserved compatibility identifier");
        const auto newline=normalized.find_first_of(line_breaks,physical_start);
        if(newline==std::string::npos)return fail("WebGL2 compatibility functions require a shader body");
        auto insertion=newline+1;
        if(normalized[newline]=='\r'&&insertion<normalized.size()&&normalized[insertion]=='\n')++insertion;
        unsigned nextLine=2;
        for(std::size_t i=0;i<physical_start;++i)
            if(normalized[i]=='\n'||(normalized[i]=='\r'&&normalized[i+1]!='\n'))++nextLine;
        std::string library;
        if(half)library+=nativeHalfPacking?"#extension GL_ARB_shading_language_packing : require\n":half_packing;
        if(extract){
            library+=bitfield_extract;
            append_extract_vectors(library);
            library+="#define bitfieldExtract ls_webgl_bitfield_extract\n";
        }
        if(umul || imul){
            library+=multiply_bits;
            if(umul){
                append_multiply_vectors(library,"ls_webgl_mul_bits","uvec");
                library+="#define umulExtended ls_webgl_mul_bits\n";
            }
            if(imul){
                library+=signed_multiply;
                append_multiply_vectors(library,"ls_webgl_signed_mul_bits","ivec");
                library+="#define imulExtended ls_webgl_signed_mul_bits\n";
            }
        }
        if(ldexp){
            library+=scale_binary32;
            append_ldexp_vectors(library);
            library+="#define ldexp ls_webgl_ldexp\n";
        }
        library+="#line "+std::to_string(nextLine)+"\n";
        normalized.insert(insertion,library);
    }
    output = std::move(normalized);
    error.clear();
    return true;
}
} // namespace liveshell_web
