// Text layout using provided glyph metrics. No rasterizer/GL/VM.
#pragma once
#include "liveshell_mesh2d.hpp"
#include "liveshell_text_utf8.hpp"
#include <algorithm>
#include <array>
#include <optional>
#include <string_view>
#include <utility>

namespace liveshell_text {
inline constexpr std::size_t maxAsciiGlyphs = 95;
inline constexpr std::size_t maxUnicodeGlyphs = 512;
inline constexpr std::size_t maxTextScalars = liveshell_text_utf8::max_run_length;

using Anchor = std::optional<std::array<double,2>>;
inline bool parseAnchor(std::string_view name, Anchor& result) noexcept {
    constexpr std::array<std::pair<std::string_view,std::array<double,2>>,9> anchors{{
        {"center",{.5,.5}},{"top",{.5,1}},{"topright",{1,1}},
        {"right",{1,.5}},{"bottomright",{1,0}},{"bottom",{.5,0}},
        {"bottomleft",{0,0}},{"left",{0,.5}},{"topleft",{0,1}}
    }};
    if(name=="none"){
        result.reset();
        return true;
    }
    const auto found=std::find_if(anchors.begin(),anchors.end(),[name](const auto& entry){return entry.first==name;});
    if(found==anchors.end())return false;
    result=found->second;
    return true;
}

inline bool singleLineScalar(unsigned code) noexcept {
    return liveshell_text_utf8::single_line_scalar(code);
}

struct Glyph {
    unsigned code = 0;
    int x = 0, y = 0, width = 0, height = 0; // Atlas pixels, top-left origin.
    double bearingX = 0, bearingY = 0, advance = 0; // bearingY points UP.
};
struct Font {
    int atlasWidth = 0, atlasHeight = 0;
    double em = 0, ascent = 0, descent = 0;
    const Glyph* glyphs = nullptr;
    std::size_t glyphCount = 0;
};
enum class Horizontal { Left, Center, Right };
enum class Vertical { Top, Center, Bottom };
struct Options {
    double boxWidth = 0, boxHeight = 0, padding = 0, fontSizePx = 0;
    Horizontal horizontal = Horizontal::Left;
    Vertical vertical = Vertical::Top;
    double maxWidth = 0;
    std::size_t maxRows = 0;
    bool ellipsis = false;
};
namespace detail {
inline bool reject(const char*& error,const char* why) noexcept { error=why; return false; }
inline bool finite(double x) noexcept { return std::isfinite(x); }
inline bool coordinate(double x) noexcept { return finite(x)&&std::abs(x)<=1e9; }
struct Quad { double left,right,top,bottom,u0,u1,v0,v1; };
struct Row { std::size_t first=0, end=0, suffixCount=0; };
inline bool decodeText(const char* text, std::size_t length, bool unicode,
                       liveshell_text_utf8::Codepoints& decoded) noexcept {
    if (unicode) return liveshell_text_utf8::decode(text, length, decoded);
    if ((!text && length) || length > maxTextScalars) return false;
    for (std::size_t i = 0; i < length; ++i) {
        const auto code = static_cast<unsigned char>(text[i]);
        if (code < 32 || code > 126) return false;
        decoded.values[i] = code;
    }
    decoded.count = length;
    return true;
}

struct GlyphLookup {
    std::array<const Glyph*, maxAsciiGlyphs> ascii{};
    std::array<const Glyph*, maxUnicodeGlyphs> nonAscii;
    std::size_t nonAsciiCount = 0;

    bool build(const Font& font, bool unicode) {
        if (font.glyphCount > (unicode ? maxUnicodeGlyphs : maxAsciiGlyphs) ||
            (!font.glyphs && font.glyphCount)) return false;
        for (std::size_t i = 0; i < font.glyphCount; ++i) {
            const auto& glyph = font.glyphs[i];
            if (glyph.code >= 32 && glyph.code <= 126) {
                auto& entry = ascii[glyph.code - 32];
                if (entry) return false;
                entry = &glyph;
            } else {
                if (!unicode || !singleLineScalar(glyph.code)) return false;
                nonAscii[nonAsciiCount++] = &glyph;
            }
        }
        const auto last = nonAscii.begin() + nonAsciiCount;
        std::sort(nonAscii.begin(), last, [](const Glyph* a, const Glyph* b) {
            return a->code < b->code;
        });
        return std::adjacent_find(nonAscii.begin(), last, [](const Glyph* a, const Glyph* b) {
            return a->code == b->code;
        }) == last;
    }

    const Glyph* find(unsigned code) const {
        if (code >= 32 && code <= 126) return ascii[code - 32];
        const auto last = nonAscii.begin() + nonAsciiCount;
        const auto found = std::lower_bound(nonAscii.begin(), last, code,
            [](const Glyph* glyph, unsigned value) { return glyph->code < value; });
        return found != last && (*found)->code == code ? *found : nullptr;
    }
};
}

inline bool validString(const char* text, std::size_t length, bool unicode) noexcept {
    liveshell_text_utf8::Codepoints decoded;
    return detail::decodeText(text, length, unicode, decoded);
}

inline bool hasGlyphs(const Font& font, const char* text, std::size_t length, bool unicode) {
    liveshell_text_utf8::Codepoints decoded;
    detail::GlyphLookup lookup;
    if (!detail::decodeText(text, length, unicode, decoded) || !lookup.build(font, unicode)) return false;
    for (std::size_t i = 0; i < decoded.count; ++i)
        if (!lookup.find(decoded.values[i])) return false;
    return true;
}

// Caller owns readable arrays matching non-null counts. No pointer probing.
// All invalid-value returns preserve out. Allocation failure follows standard
// vector behavior (termination with -fno-exceptions), not a false return.
inline bool layout(const Font& font,const Options& options,const char* text,std::size_t length,
                   liveshell_mesh2d::Mesh& out,const char*& error,bool unicode=false) {
    using namespace detail;
    if(font.atlasWidth<1||font.atlasWidth>2048||font.atlasHeight<1||font.atlasHeight>2048||
       !finite(font.em)||font.em<=0||font.em>2048||!finite(font.ascent)||font.ascent<0||font.ascent>4096||
       !finite(font.descent)||font.descent<0||font.descent>4096||
       font.glyphCount>(unicode?maxUnicodeGlyphs:maxAsciiGlyphs)||(!font.glyphs&&font.glyphCount))
        return reject(error,"Invalid font metadata or glyph count");
    GlyphLookup lookup;
    if(!lookup.build(font,unicode))return reject(error,"Invalid or duplicate glyph");
    for(std::size_t i=0;i<font.glyphCount;++i){
        const auto& g=font.glyphs[i];
        if(g.x<0||g.y<0||g.width<0||g.height<0||
           g.x>font.atlasWidth||g.y>font.atlasHeight||g.width>font.atlasWidth-g.x||g.height>font.atlasHeight-g.y||
           !finite(g.bearingX)||std::abs(g.bearingX)>4096||!finite(g.bearingY)||std::abs(g.bearingY)>4096||
           !finite(g.advance)||g.advance<0||g.advance>4096)
            return reject(error,"Invalid or duplicate glyph");
    }
    const auto& o=options;
    if(!finite(o.boxWidth)||o.boxWidth<=0||o.boxWidth>1e6||!finite(o.boxHeight)||o.boxHeight<=0||o.boxHeight>1e6||
       !finite(o.padding)||o.padding<0||o.padding>o.boxWidth/2||o.padding>o.boxHeight/2||
       !finite(o.fontSizePx)||o.fontSizePx<=0||o.fontSizePx>2048||
       !finite(o.maxWidth)||o.maxWidth<0||o.maxWidth>1e6||o.maxRows>maxTextScalars||
       (o.horizontal!=Horizontal::Left&&o.horizontal!=Horizontal::Center&&o.horizontal!=Horizontal::Right)||
       (o.vertical!=Vertical::Top&&o.vertical!=Vertical::Center&&o.vertical!=Vertical::Bottom))
        return reject(error,"Invalid layout options");
    if(length>maxTextScalars*(unicode?4:1)||(!text&&length))
        return reject(error,"Invalid text pointer or count");
    liveshell_text_utf8::Codepoints decoded;
    if(!decodeText(text,length,unicode,decoded))return reject(error,"Unsupported or missing text glyph");
    std::array<const Glyph*,maxTextScalars> glyphs;
    std::array<double,maxTextScalars+1> advances{};
    for(std::size_t i=0;i<decoded.count;++i){
        glyphs[i]=lookup.find(decoded.values[i]);
        if(!glyphs[i])return reject(error,"Unsupported or missing text glyph");
        advances[i+1]=advances[i]+glyphs[i]->advance;
    }
    const double scale=o.fontSizePx/font.em;
    const double ascent=font.ascent*scale,descent=font.descent*scale,lineHeight=ascent+descent,advance=advances[decoded.count]*scale;
    if(!coordinate(scale)||scale<=0||!coordinate(ascent)||!coordinate(descent)||!coordinate(lineHeight)||!coordinate(advance))
        return reject(error,"Unrepresentable scaled font metrics");
    const double innerLeft=-o.boxWidth/2+o.padding,innerTop=o.boxHeight/2-o.padding;
    const double innerWidth=o.boxWidth-2*o.padding,innerHeight=o.boxHeight-2*o.padding;
    // Reserve padding inside the authored box so a rasterized row retains its suffix.
    const double lineWidth=std::min(o.maxWidth,innerWidth);
    const double horizontal=o.horizontal==Horizontal::Left?0:o.horizontal==Horizontal::Center?.5:1;
    const double vertical=o.vertical==Vertical::Top?0:o.vertical==Vertical::Center?.5:1;
    const auto width=[&](std::size_t first,std::size_t end){return (advances[end]-advances[first])*scale;};
    std::array<Row,maxTextScalars> rows;
    const auto rowLimit=o.maxRows?o.maxRows:maxTextScalars;
    std::size_t rowCount=0,first=0,retained=0;
    const Glyph* suffix=nullptr;
    while(first<decoded.count&&rowCount<rowLimit){
        auto end=decoded.count;
        if(o.maxWidth&&width(first,end)>lineWidth){
            end=first+1; // An oversized glyph still occupies one row.
            auto boundary=first;
            while(end<decoded.count&&width(first,end+1)<=lineWidth){
                if(decoded.values[end]==32)boundary=end;
                ++end;
            }
            if(end<decoded.count&&decoded.values[end]!=32&&boundary>first)end=boundary;
        }
        auto next=end;
        if(end<decoded.count){
            while(end>first&&decoded.values[end-1]==32)--end;
            while(next<decoded.count&&decoded.values[next]==32)++next;
        }
        if(end==first){first=next;continue;}
        Row row{first,end,0};
        if(o.ellipsis&&rowCount+1==rowLimit&&next<decoded.count){
            suffix=unicode?lookup.find(0x2026):nullptr;
            std::size_t suffixCount=suffix?1:3;
            if(!suffix)suffix=lookup.find('.');
            if(suffix&&suffix->advance*scale*suffixCount<=lineWidth&&suffixCount<=maxTextScalars-retained){
                const double suffixWidth=suffix->advance*scale*suffixCount;
                while(width(first,row.end)+suffixWidth>lineWidth||
                      row.end-first+suffixCount>maxTextScalars-retained)--row.end;
                while(row.end>first&&decoded.values[row.end-1]==32)--row.end;
                row.suffixCount=suffixCount;
            }
        }
        retained+=row.end-first;
        rows[rowCount++]=row;
        first=next;
    }
    const double blockHeight=lineHeight*rowCount;
    const double firstTop=innerTop-(innerHeight-blockHeight)*vertical;
    if(!coordinate(blockHeight)||!coordinate(firstTop))return reject(error,"Unrepresentable aligned origin");
    std::array<Quad,maxTextScalars> quads{};std::size_t count=0;
    for(std::size_t line=0;line<rowCount;++line){
        const auto& row=rows[line];
        const double rowWidth=width(row.first,row.end)+(row.suffixCount?suffix->advance*scale*row.suffixCount:0.);
        double pen=innerLeft+(innerWidth-rowWidth)*horizontal;
        const double baseline=firstTop-lineHeight*line-ascent;
        if(!coordinate(pen)||!coordinate(baseline))return reject(error,"Unrepresentable aligned origin");
        for(std::size_t i=row.first;i<row.end+row.suffixCount;++i){
            const auto& g=*(i<row.end?glyphs[i]:suffix);
            if(g.width&&g.height){
                const double bx=g.bearingX*scale,by=g.bearingY*scale,w=g.width*scale,h=g.height*scale;
                for(double x:{bx,by,w,h})if(!coordinate(x))return reject(error,"Unrepresentable scaled glyph metrics");
                Quad q{};q.left=pen+bx;q.right=q.left+w;
                q.top=baseline+by;q.bottom=q.top-h;
                q.u0=double(g.x)/font.atlasWidth;q.u1=double(g.x+g.width)/font.atlasWidth;
                q.v0=double(g.y)/font.atlasHeight;q.v1=double(g.y+g.height)/font.atlasHeight;
                for(double x:{q.left,q.right,q.top,q.bottom,q.u0,q.u1,q.v0,q.v1})
                    if(!coordinate(x))return reject(error,"Unrepresentable glyph geometry");
                quads[count++]=q;
            }
            pen+=g.advance*scale;
            if(!coordinate(pen))return reject(error,"Unrepresentable pen position");
        }
    }
    liveshell_mesh2d::Mesh candidate;
    candidate.vertices.reserve(count*4);candidate.indices.reserve(count*6);
    for(std::size_t i=0;i<count;++i){
        const auto& q=quads[i];const auto first=static_cast<uint32_t>(candidate.vertices.size());
        // CCW Cartesian geometry; top-left atlas V increases downward.
        candidate.vertices.push_back({q.left,q.bottom,q.u0,q.v1});
        candidate.vertices.push_back({q.right,q.bottom,q.u1,q.v1});
        candidate.vertices.push_back({q.right,q.top,q.u1,q.v0});
        candidate.vertices.push_back({q.left,q.top,q.u0,q.v0});
        for(unsigned index:{0u,1u,2u,0u,2u,3u})candidate.indices.push_back(first+index);
    }
    out=std::move(candidate);error=nullptr;return true;
}
} // namespace liveshell_text
