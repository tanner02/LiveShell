// Bounded SVG path-data parser for the Web Canvas Path2D constructor. GPL-3.0.
#pragma once
#include "liveshell_web_path.hpp"
#include <string_view>

namespace liveshell_web {
inline constexpr std::size_t maxSvgPathBytes = 128u << 10;

namespace svg_path_detail {
using Point = liveshell_canvas::PathPoint;
inline constexpr std::array<double,6> identity{1,0,0,1,0,0};
inline constexpr long double pi = 3.141592653589793238462643383279502884L;

class Parser {
    std::string_view input_;
    std::size_t at_ = 0, limit_;
    CanvasPath path_;
    Point current_{}, subpathStart_{}, previousControl_{};
    char previous_ = 0;

    char peek() const { return at_ < input_.size() ? input_[at_] : '\0'; }
    static bool digit(char c) { return c >= '0' && c <= '9'; }
    static bool space(char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
    }
    bool separator(bool comma) {
        const auto before = at_;
        while (space(peek())) ++at_;
        if (comma && peek()==',') {
            ++at_;
            while (space(peek())) ++at_;
        }
        return at_!=before;
    }

    bool numeric(double& value) {
        const bool negative = peek()=='-';
        if (negative || peek()=='+') ++at_;
        long double significand = 0;
        int significant = 0, power = 0;
        bool any = false;
        // Keep enough decimal digits for binary64 and track discarded digits
        // as a decimal exponent. This grammar is independent of the locale.
        const auto takeDigit = [&](bool fraction) {
            const int d = input_[at_++]-'0';
            any = true;
            if (significant < 19) {
                if (fraction) --power;
                if (significant || d) {
                    significand = significand*10+d;
                    ++significant;
                }
            } else if (!fraction) ++power;
        };
        while (digit(peek())) takeDigit(false);
        if (peek()=='.') {
            ++at_;
            while (digit(peek())) takeDigit(true);
        }
        if (!any) return false;
        if (peek()=='e' || peek()=='E') {
            ++at_;
            const bool inverse = peek()=='-';
            if (inverse || peek()=='+') ++at_;
            if (!digit(peek())) return false;
            int exponent = 0;
            while (digit(peek())) exponent = std::min(200000,exponent*10+(input_[at_++]-'0'));
            power += inverse ? -exponent : exponent;
        }
        if (!significant || power < -400) value = 0;
        else {
            if (power > 308) return false;
            value = double(power?significand*std::pow(10.L,power):significand);
            if (!std::isfinite(value)) return false;
        }
        if (negative) value = -value;
        return true;
    }

    static int arguments(char command) {
        switch (command) {
        case 'M': case 'L': case 'T': return 2;
        case 'H': case 'V': return 1;
        case 'C': return 6;
        case 'S': case 'Q': return 4;
        case 'A': return 7;
        case 'Z': return 0;
        default: return -1;
        }
    }
    static bool bounded(Point p) {
        return liveshell_canvas::number(p[0]) && liveshell_canvas::number(p[1]);
    }
    std::size_t available() const { return limit_-path_.size(); }
    bool point(Point p,bool move=false) {
        return bounded(p) && path_.point(identity,p[0],p[1],move,available());
    }
    bool curve(Point first,Point second,Point end,bool quadratic) {
        return bounded(first) && bounded(second) && bounded(end) &&
            path_.curve(identity,{first[0],first[1],second[0],second[1],end[0],end[1]},quadratic,available());
    }

    bool arc(Point end,const std::array<double,7>& values) {
        if (!bounded(end)) return false;
        if (end==current_) return true;
        long double rx=std::abs(values[0]),ry=std::abs(values[1]);
        if (rx==0 || ry==0) return point(end);
        if (!liveshell_canvas::number(double(rx)) || !liveshell_canvas::number(double(ry))) return false;
        const long double rotation=std::remainder(values[2],360.)*pi/180;
        const long double c=std::cos(rotation),s=std::sin(rotation);
        const long double dx=(static_cast<long double>(current_[0])-end[0])/2;
        const long double dy=(static_cast<long double>(current_[1])-end[1])/2;
        // SVG 2 Appendix B.2 converts endpoint coordinates to an ellipse
        // center and scales undersized radii uniformly.
        long double x=(c*dx+s*dy)/rx,y=(-s*dx+c*dy)/ry;
        long double distance=std::hypot(x,y);
        if (!std::isfinite(distance)) return false;
        if (!(distance>0)) return point(end);
        if (distance>1) {
            rx*=distance;ry*=distance;
            x/=distance;y/=distance;
            distance=1;
        }
        const bool clockwise=values[4]==1,large=values[3]==1;
        const auto sign=large==clockwise?-1.L:1.L;
        const auto height=sign*std::sqrt(std::max(0.L,1-distance*distance));
        const long double nx=(y/distance)*height,ny=(-x/distance)*height;
        const long double cx=c*(nx*rx)-s*(ny*ry)+static_cast<long double>(end[0])+dx;
        const long double cy=s*(nx*rx)+c*(ny*ry)+static_cast<long double>(end[1])+dy;
        if (!bounded({double(cx),double(cy)}) || !bounded({double(rx),double(ry)})) return false;
        const long double ax=x-nx,ay=y-ny,bx=-x-nx,by=-y-ny;
        const auto start=std::atan2(ay,ax);
        auto sweep=std::atan2(ax*by-ay*bx,ax*bx+ay*by);
        if (clockwise && sweep<0) sweep+=2*pi;
        if (!clockwise && sweep>0) sweep-=2*pi;
        const auto first=double(start),last=double(start+sweep);
        if (first==last) return point(end);
        const std::array<Point,2> exact{current_,end};
        const auto before=path_.size();
        return path_.ellipse(identity,double(cx),double(cy),double(rx),double(ry),double(rotation),
                             first,last,!clockwise,available(),&exact) && path_.size()>before;
    }

    bool segment(char command,bool relative,const std::array<double,7>& a) {
        const auto x0=relative?current_[0]:0.,y0=relative?current_[1]:0.;
        const auto pair=[&](unsigned i) { return Point{x0+a[i],y0+a[i+1]}; };
        const auto reflect=[&](char longForm,char shortForm) {
            return previous_==longForm||previous_==shortForm
                ? Point{2*current_[0]-previousControl_[0],2*current_[1]-previousControl_[1]}
                : current_;
        };
        Point end{};
        switch (command) {
        case 'M':
            end=pair(0);
            if (!point(end,true)) return false;
            subpathStart_=end;
            break;
        case 'L': case 'H': case 'V':
            end=command=='L'?pair(0):command=='H'?Point{x0+a[0],current_[1]}:Point{current_[0],y0+a[0]};
            if (!point(end)) return false;
            break;
        case 'C': case 'S': {
            const auto first=command=='C'?pair(0):reflect('C','S');
            const auto second=pair(command=='C'?2:0);
            end=pair(command=='C'?4:2);
            if (!curve(first,second,end,false)) return false;
            previousControl_=second;
            break;
        }
        case 'Q': case 'T': {
            const auto control=command=='Q'?pair(0):reflect('Q','T');
            end=pair(command=='Q'?2:0);
            if (!curve(control,end,end,true)) return false;
            previousControl_=control;
            break;
        }
        case 'A':
            end=pair(5);
            if (!arc(end,a)) return false;
            break;
        case 'Z':
            path_.close();
            end=subpathStart_;
            break;
        default:
            return false;
        }
        current_=end;
        previous_=command;
        return true;
    }

public:
    Parser(std::string_view input,std::size_t allowance)
        : input_(input),limit_(std::min(allowance,liveshell_canvas::maxPathPoints)) {}
    bool parse(CanvasPath& output) {
        char command=0;
        bool relative=false;
        for (;;) {
            separator(false);
            if (at_==input_.size()) break;
            const char c=peek();
            const bool explicitCommand=(c>='A'&&c<='Z')||(c>='a'&&c<='z');
            if (explicitCommand) {
                ++at_;
                relative=c>='a'&&c<='z';
                command=relative?char(c-'a'+'A'):c;
            }
            const int count=arguments(command);
            if (count<0 || (!previous_ && command!='M')) break;
            std::array<double,7> values{};
            bool complete=true;
            for (int i=0;i<count;++i) {
                const bool separated=separator(i>0||!explicitCommand);
                if (command=='A'&&(i==3||i==4)) {
                    const auto flag=peek();
                    complete=(i!=3||separated)&&(flag=='0'||flag=='1');
                    if (complete) {values[i]=flag-'0';++at_;}
                } else complete=numeric(values[i]);
                if (!complete) break;
            }
            // An incomplete group contributes no coordinates. All earlier
            // complete segments, including repeats, stay in the path.
            if (!complete) break;
            if (!segment(command,relative,values)) return false;
            if (command=='M') command='L';
            if (command=='Z') command=0;
        }
        if (path_.size() && !point(current_,true)) return false;
        output=std::move(path_);
        return true;
    }
};
} // namespace svg_path_detail

inline bool parseSvgPath(std::string_view source,CanvasPath& output,std::size_t allowance) {
    return source.size()<=maxSvgPathBytes && svg_path_detail::Parser(source,allowance).parse(output);
}
} // namespace liveshell_web
