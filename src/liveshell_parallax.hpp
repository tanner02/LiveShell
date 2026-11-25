// Planar camera parallax input and smoothing. GPL-3.0.
#pragma once
#include <array>
#include <cmath>

namespace liveshell_parallax {
using Point = std::array<double,2>;

struct Settings {
    double amount=.5,delay=.1,influence=.5;
};

inline bool valid(const Settings& value) noexcept {
    return value.amount>=0&&value.amount<=16&&value.delay>=0&&value.delay<=60&&
        std::abs(value.influence)<=1000;
}

inline bool validDepth(Point depth) noexcept {
    return std::abs(depth[0])<=1000&&std::abs(depth[1])<=1000;
}

class Motion {
public:
    bool setPointer(double x,double y) noexcept {
        if(!(x>=0&&x<=1&&y>=0&&y<=1))return false;
        // Input uses a top-left origin; scene coordinates increase upward.
        target_={x-.5,.5-y};
        return true;
    }

    Point evaluate(double seconds,double delay) noexcept {
        if(started_&&seconds<previous_)current_={};
        const double elapsed=started_&&seconds>=previous_?seconds-previous_:0;
        started_=true;
        previous_=seconds;
        const double fraction=delay==0?1:-std::expm1(-elapsed/delay);
        for(unsigned axis=0;axis<2;++axis)current_[axis]+=(target_[axis]-current_[axis])*fraction;
        return current_;
    }

private:
    Point target_{},current_{};
    double previous_=0;
    bool started_=false;
};
} // namespace liveshell_parallax
