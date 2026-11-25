// Linked fragment output classes for WebGL draw validation. GPL-3.0.
#pragma once

#include "frame_renderer.hpp"
#include "web_gl_shader_source.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <optional>
#include <set>

namespace liveshell_web {

enum class WebGLFragmentOutput { missing, floating, signedInteger, unsignedInteger, unknown };
using WebGLFragmentOutputs = std::array<WebGLFragmentOutput,16>;

namespace web_gl_fragment_output_detail {
using Output = WebGLFragmentOutput;
using namespace web_gl_shader_source_detail;

inline WebGLFragmentOutputs unknown_outputs() {
    WebGLFragmentOutputs outputs;
    outputs.fill(Output::unknown);
    return outputs;
}

inline Output output_class(GLenum type) {
    switch (type) {
    case GL_FLOAT: case GL_FLOAT_VEC2: case GL_FLOAT_VEC3: case GL_FLOAT_VEC4:
        return Output::floating;
    case GL_INT: case GL_INT_VEC2: case GL_INT_VEC3: case GL_INT_VEC4:
        return Output::signedInteger;
    case GL_UNSIGNED_INT: case GL_UNSIGNED_INT_VEC2: case GL_UNSIGNED_INT_VEC3: case GL_UNSIGNED_INT_VEC4:
        return Output::unsignedInteger;
    default:
        return Output::unknown;
    }
}

inline bool query_available() {
    GLint major=0, minor=0, extensions=0;
    glGetIntegerv(GL_MAJOR_VERSION,&major);
    glGetIntegerv(GL_MINOR_VERSION,&minor);
    if (major>4 || (major==4 && minor>=3)) return true;
    const auto getString=reinterpret_cast<PFNGLGETSTRINGIPROC>(eglGetProcAddress("glGetStringi"));
    if (!getString) return false;
    glGetIntegerv(GL_NUM_EXTENSIONS,&extensions);
    for (GLint index=0; index<extensions; ++index) {
        const auto* extension=getString(GL_EXTENSIONS,GLuint(index));
        if (extension && std::string_view(reinterpret_cast<const char*>(extension))==
            "GL_ARB_program_interface_query") return true;
    }
    return false;
}

inline std::optional<WebGLFragmentOutputs> queried_outputs(GLuint program) {
    const bool available=query_available();
    if (glGetError()!=GL_NO_ERROR || !available) return std::nullopt;
    const auto getInterface=reinterpret_cast<PFNGLGETPROGRAMINTERFACEIVPROC>(
        eglGetProcAddress("glGetProgramInterfaceiv"));
    const auto getResource=reinterpret_cast<PFNGLGETPROGRAMRESOURCEIVPROC>(
        eglGetProcAddress("glGetProgramResourceiv"));
    if (!getInterface || !getResource) return std::nullopt;
    GLint count=-1;
    getInterface(program,GL_PROGRAM_OUTPUT,GL_ACTIVE_RESOURCES,&count);
    if (glGetError()!=GL_NO_ERROR) return std::nullopt;
    if (count<0 || count>128) return unknown_outputs();
    constexpr GLenum properties[]{GL_TYPE,GL_LOCATION,GL_ARRAY_SIZE,GL_LOCATION_INDEX};
    WebGLFragmentOutputs outputs{};
    for (GLint index=0; index<count; ++index) {
        GLint data[4]{};
        GLsizei length=0;
        getResource(program,GL_PROGRAM_OUTPUT,GLuint(index),4,properties,4,&length,data);
        if (glGetError()!=GL_NO_ERROR) return std::nullopt;
        if (length!=4 || data[2]<1) return unknown_outputs();
        const GLint location=data[1];
        if (location<0 || location>=GLint(outputs.size())) continue;
        const auto kind=data[3]==0 ? output_class(GLenum(data[0])) : Output::unknown;
        const GLint slots=std::min(data[2],GLint(outputs.size())-location);
        for (GLint offset=0; offset<slots; ++offset) {
            auto& output=outputs[location+offset];
            output=output==Output::missing ? kind : Output::unknown;
        }
    }
    return outputs;
}

inline std::string_view token(std::string_view& text) {
    const auto start=text.find_first_not_of(whitespace);
    if (start==std::string_view::npos) { text={};return {}; }
    text.remove_prefix(start);
    std::size_t length=1;
    if (identifier_char(text.front()))
        while (length<text.size() && identifier_char(text[length])) ++length;
    const auto item=text.substr(0,length);
    text.remove_prefix(length);
    return item;
}

inline bool identifier(std::string_view item) {
    return !item.empty() && identifier_char(item.front()) &&
        (item.front()<'0' || item.front()>'9');
}

inline Output declared_class(std::string_view type) {
    if (type=="float" || type=="vec2" || type=="vec3" || type=="vec4") return Output::floating;
    if (type=="int" || type=="ivec2" || type=="ivec3" || type=="ivec4") return Output::signedInteger;
    if (type=="uint" || type=="uvec2" || type=="uvec3" || type=="uvec4") return Output::unsignedInteger;
    return Output::unknown;
}

template<class Locate>
bool read_declaration(std::string_view declaration,WebGLFragmentOutputs& outputs,const Locate& locate) {
    bool out=false;
    Output kind=Output::unknown;
    for (auto item=token(declaration); !item.empty(); item=token(declaration)) {
        if (item=="out") { out=true;continue; }
        if (item=="highp" || item=="mediump" || item=="lowp" || item=="invariant" ||
            item=="precise" || item=="flat" || item=="smooth" || item=="noperspective" ||
            item=="centroid" || item=="sample") continue;
        if (item=="layout") {
            if (token(declaration)!="(") return false;
            unsigned depth=1;
            while (depth) {
                const auto part=token(declaration);
                if (part.empty() || part=="index" || part=="component") return false;
                if (part=="(") ++depth;
                if (part==")") --depth;
            }
            continue;
        }
        kind=declared_class(item);
        break;
    }
    if (!out || kind==Output::unknown) return false;
    for (;;) {
        const auto name=token(declaration);
        if (!identifier(name) || name.size()>1024) return false;
        auto next=token(declaration);
        int size=1;
        const bool array=next=="[";
        if (array) {
            const auto number=token(declaration);
            if (number.empty() || number.front()=='0') return false;
            const auto end=number.data()+number.size();
            const auto parsed=std::from_chars(number.data(),end,size);
            if (parsed.ec!=std::errc{} || parsed.ptr!=end || size<1 ||
                size>int(outputs.size()) || token(declaration)!="]") return false;
            next=token(declaration);
        }
        for (int index=0; index<size; ++index) {
            std::string linkedName(name);
            if (array) linkedName+="["+std::to_string(index)+"]";
            const GLint location=locate(linkedName.c_str());
            if (location<0 || location>=GLint(outputs.size())) continue;
            auto& output=outputs[location];
            if (output!=Output::missing) return false;
            output=kind;
        }
        if (next==",") continue;
        return next==";" && token(declaration).empty();
    }
}

inline bool safe_macro(std::string_view replacement) {
    // Global macro use is rejected below. A body macro may not affect the
    // structural scan or manufacture tokens through preprocessing operators.
    if (replacement.find_first_of("{}#")!=std::string_view::npos) return false;
    int parens=0,brackets=0;
    for (const char ch:replacement) {
        if (ch=='(') ++parens;
        if (ch==')' && --parens<0) return false;
        if (ch=='[') ++brackets;
        if (ch==']' && --brackets<0) return false;
    }
    return parens==0 && brackets==0;
}

template<class Locate>
WebGLFragmentOutputs parsed_outputs(std::string_view source,const Locate& locate) {
    std::string lexical;
    lexical.reserve(source.size());
    for (std::size_t at=0; at<source.size();) {
        if (const auto length=continuation_length(source,at)) at+=length;
        else lexical.push_back(source[at++]);
    }
    if (!blank_comments(lexical)) return unknown_outputs();
    const auto first=lexical.find_first_not_of(whitespace);
    if (first!=std::string::npos) {
        auto version=std::string_view(lexical).substr(first,lexical.find_first_of(line_breaks,first)-first);
        if (directive_name(version)=="version" && token(version)=="330")
            lexical=desktop_declarations(lexical);
    }

    // Collect names even from inactive branches. Any such use in a global
    // declaration leaves its actual expansion indeterminate on this path.
    std::set<std::string_view> macros;
    std::string_view text(lexical);
    for (std::size_t at=0; at<text.size();) {
        const auto end=text.find_first_of(line_breaks,at);
        auto line=text.substr(at,end-at);
        if (directive_name(line)=="define") {
            const auto name=token(line);
            if (!identifier(name) || !safe_macro(line)) return unknown_outputs();
            macros.insert(name);
            if (macros.size()>256) return unknown_outputs();
        }
        if (end==std::string_view::npos) break;
        at=end+1;
    }

    WebGLFragmentOutputs outputs{};
    std::array<unsigned,3> depth{};
    std::vector<std::array<unsigned,3>> conditions;
    std::size_t start=0;
    bool atBoundary=true,hasOutput=false;
    for (std::size_t at=0; at<text.size();) {
        const auto ch=text[at];
        if (whitespace.find(ch)!=std::string_view::npos) { ++at;continue; }
        if (ch=='#') {
            const auto end=text.find_first_of(line_breaks,at);
            auto line=text.substr(at,end-at);
            const auto directive=directive_name(line);
            if (!depth[0] && !atBoundary) return unknown_outputs();
            if (directive=="if" || directive=="ifdef" || directive=="ifndef") {
                conditions.push_back(depth);
                if (conditions.size()>64) return unknown_outputs();
            } else if (directive=="elif" || directive=="else" || directive=="endif") {
                if (conditions.empty() || depth!=conditions.back()) return unknown_outputs();
                if (directive=="endif") conditions.pop_back();
            } else if (directive!="version" && directive!="define" && directive!="undef" &&
                       directive!="line" && directive!="extension" && directive!="pragma")
                return unknown_outputs();
            at=end==std::string_view::npos ? text.size() : end+1;
            if (!depth[0]) start=at;
            continue;
        }
        if (identifier_char(ch)) {
            const auto begin=at++;
            while (at<text.size() && identifier_char(text[at])) ++at;
            if (!depth[0]) {
                const auto item=text.substr(begin,at-begin);
                if (macros.count(item)) return unknown_outputs();
                hasOutput|=item=="out" && !depth[1] && !depth[2];
                atBoundary=false;
            }
            continue;
        }
        ++at;
        if (ch=='{') {
            if (hasOutput || depth[1] || depth[2]) return unknown_outputs();
            ++depth[0];
        } else if (ch=='}') {
            if (!depth[0] || depth[1] || depth[2]) return unknown_outputs();
            if (!--depth[0]) { start=at;atBoundary=true; }
        } else if (ch=='(') ++depth[1];
        else if (ch==')') {
            if (!depth[1]) return unknown_outputs();
            --depth[1];
        } else if (ch=='[') ++depth[2];
        else if (ch==']') {
            if (!depth[2]) return unknown_outputs();
            --depth[2];
        } else if (!depth[0] && !depth[1] && !depth[2] && ch==';') {
            if (hasOutput && (!conditions.empty() ||
                !read_declaration(text.substr(start,at-start),outputs,locate))) return unknown_outputs();
            start=at;
            atBoundary=true;
            hasOutput=false;
        }
    }
    return !conditions.empty() || depth[0] || depth[1] || depth[2] || hasOutput ?
        unknown_outputs() : outputs;
}
} // namespace web_gl_fragment_output_detail

inline WebGLFragmentOutputs reflect_webgl_fragment_outputs(GLuint linkedProgram,GLuint fragmentShader) {
    using namespace web_gl_fragment_output_detail;
    if (const auto queried=queried_outputs(linkedProgram)) return *queried;
    if (!fragmentShader) return unknown_outputs();
    GLint bytes=0;
    glGetShaderiv(fragmentShader,GL_SHADER_SOURCE_LENGTH,&bytes);
    constexpr auto maxBytes=max_webgl2_shader_bytes+16*1024;
    if (bytes<2 || std::size_t(bytes)>maxBytes) return unknown_outputs();
    std::string source(std::size_t(bytes),'\0');
    GLsizei length=0;
    glGetShaderSource(fragmentShader,bytes,&length,source.data());
    if (length<=0 || length>=bytes) return unknown_outputs();
    return parsed_outputs(std::string_view(source.data(),std::size_t(length)),[linkedProgram](const char* name) {
        return glGetFragDataLocation(linkedProgram,name);
    });
}

inline WebGLFragmentOutputs reflect_webgl1_fragment_outputs(GLuint linkedProgram) {
    // The legacy translator owns these names and always emits floating outputs.
    // This also works on GL 3.3 without program interface queries.
    using Output=WebGLFragmentOutput;
    WebGLFragmentOutputs outputs{};
    const auto markOutput=[&](const char* name) {
        const auto location=glGetFragDataLocation(linkedProgram,name);
        if(location>=0&&location<GLint(outputs.size()))outputs[location]=Output::floating;
    };
    markOutput("ls_webgl_frag_color");
    if(outputs[0]==Output::missing) {
        constexpr auto prefix="ls_webgl_frag_outputs[";
        for(std::size_t index=0;index<outputs.size();++index) {
            const auto name=prefix+std::to_string(index)+"]";
            markOutput(name.c_str());
        }
    }
    return outputs;
}

} // namespace liveshell_web
