// Timestamped normalized pointer input for particle emission. GPL-3.0.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <utility>

namespace liveshell_particle_pointer {
using Point = std::array<double, 2>;

inline bool valid(Point point) noexcept {
    return point[0] >= 0 && point[0] <= 1 && point[1] >= 0 && point[1] <= 1;
}

class Trace {
public:
    static constexpr std::size_t maxSamples = 4096;
    static constexpr std::uint64_t windowUs = 60000000;

    Trace() = default;
    Trace(const Trace&) = default;
    Trace(Trace&& other) : samples_(std::move(other.samples_)), latest_(other.latest_) {
        other.noteChange(0);
    }

    Trace& operator=(const Trace& other) {
        if (this != &other) {
            noteChange(0);
            samples_ = other.samples_;
            latest_ = other.latest_;
        }
        return *this;
    }

    Trace& operator=(Trace&& other) {
        if (this != &other) {
            noteChange(0);
            other.noteChange(0);
            samples_ = std::move(other.samples_);
            latest_ = other.latest_;
        }
        return *this;
    }

    std::uint64_t revision() const noexcept { return revision_; }

    // Timestamps are inclusive. Lost journal entries require a rebuild.
    bool unchangedBetween(std::uint64_t revision, std::uint64_t firstUs, std::uint64_t lastUs) const noexcept {
        if (revision > revision_ || revision_ - revision > changes_.size()) return false;
        while (revision != revision_) {
            const auto& change = changes_[revision % changes_.size()];
            if (change.firstUs <= lastUs && firstUs <= change.lastUs) return false;
            ++revision;
        }
        return true;
    }

    // A seek can read retained input without changing the recording frontier.
    bool advance(std::uint64_t us) noexcept {
        if (us < latest_) return false;
        latest_ = us;
        const auto oldest = us > windowUs ? us - windowUs : 0;
        // Keep the value in effect at the edge of the retained interval.
        auto dirtyUs = maxUs;
        while (samples_.size() > 1 && samples_[1].us <= oldest) {
            // An evicted value becomes the default up to the next retained sample.
            if (dirtyUs == maxUs && samples_.front().point != defaultPoint) dirtyUs = samples_.front().us;
            samples_.pop_front();
        }
        if (dirtyUs != maxUs) noteChange(dirtyUs, samples_.front().us - 1);
        return true;
    }

    bool record(std::uint64_t us, Point point) {
        if (!valid(point) || !advance(us)) return false;
        if (!samples_.empty() && samples_.back().us == us) {
            if (samples_.back().point != point) {
                samples_.back().point = point;
                noteChange(us);
            }
        } else if (samples_.empty() || samples_.back().point != point) {
            const auto previous = samples_.empty() ? defaultPoint : samples_.back().point;
            samples_.push_back({us, point});
            if (samples_.size() > maxSamples) {
                if (samples_.front().point != defaultPoint) noteChange(samples_.front().us, samples_[1].us - 1);
                samples_.pop_front();
            }
            if (previous != point) noteChange(us);
        }
        return true;
    }

    Point at(std::uint64_t us) const noexcept {
        const auto next = std::upper_bound(samples_.begin(), samples_.end(), us,
            [](std::uint64_t time, const Sample& sample) { return time < sample.us; });
        return next == samples_.begin() ? defaultPoint : (next - 1)->point;
    }

private:
    static constexpr Point defaultPoint{0.5, 0.5};
    static constexpr auto maxUs = std::numeric_limits<std::uint64_t>::max();

    struct Change {
        std::uint64_t firstUs;
        std::uint64_t lastUs;
    };

    void noteChange(std::uint64_t firstUs, std::uint64_t lastUs = maxUs) noexcept {
        changes_[revision_ % changes_.size()] = {firstUs, lastUs};
        ++revision_;
    }

    struct Sample {
        std::uint64_t us;
        Point point;
    };
    std::deque<Sample> samples_;
    std::uint64_t latest_ = 0;
    std::array<Change, 32> changes_{};
    std::uint64_t revision_ = 0;
};
} // namespace liveshell_particle_pointer
