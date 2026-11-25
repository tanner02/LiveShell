// Timestamped planar transforms for particle emission. GPL-3.0.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <iterator>

namespace liveshell_particle_pose {

struct Pose {
    double x = 0;
    double y = 0;
    double scaleX = 1;
    double scaleY = 1;
    double angle = 0;
};

class Trace {
public:
    static constexpr std::size_t maxSamples = 4096;
    static constexpr std::uint64_t windowUs = 60000000;

    void record(std::uint64_t us, Pose pose) {
        // Detect backward seeks even when the previous record was collapsed.
        if (us < latestUs_) samples_.clear();

        if (!samples_.empty() && samples_.back().us == us) {
            if (samples_.size() > 1 && equal(samples_[samples_.size() - 2].pose, pose)) {
                samples_.pop_back();
            } else {
                samples_.back().pose = pose;
            }
        } else if (samples_.empty() || !equal(samples_.back().pose, pose)) {
            samples_.push_back({us, pose});
        }
        latestUs_ = us;

        const auto oldest = us > windowUs ? us - windowUs : 0;
        // Keep the pose in effect at the edge of the retained interval.
        while (samples_.size() > maxSamples || (samples_.size() > 1 && samples_[1].us <= oldest)) {
            samples_.pop_front();
        }
    }

    Pose at(std::uint64_t us) const {
        if (samples_.empty()) return {};
        const auto next = std::upper_bound(samples_.begin(), samples_.end(), us,
                                           [](std::uint64_t time, const Sample& sample) { return time < sample.us; });
        // Prewarm uses the earliest available pose.
        return next == samples_.begin() ? next->pose : std::prev(next)->pose;
    }

private:
    struct Sample {
        std::uint64_t us;
        Pose pose;
    };

    static bool equal(const Pose& a, const Pose& b) {
        return a.x == b.x && a.y == b.y && a.scaleX == b.scaleX && a.scaleY == b.scaleY && a.angle == b.angle;
    }

    std::deque<Sample> samples_;
    std::uint64_t latestUs_ = 0;
};

} // namespace liveshell_particle_pose
