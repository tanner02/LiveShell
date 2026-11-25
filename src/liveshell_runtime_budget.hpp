// Per-thread script execution budget. GPL-3.0.
#pragma once

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <limits>
#include <time.h>

namespace liveshell_budget {

// A budget must be begun and checked on the same thread. Readers return
// milliseconds in one monotonic epoch; injected readers must not throw.
class RuntimeBudget {
public:
    using Reader = bool (*)(double &);

    explicit RuntimeBudget(Reader cpu = read_thread_cpu, Reader wall = read_wall)
        : cpu_(cpu), wall_(wall) {}

    void begin(double ms) {
        clear();
        active_ = true;
        limit_ = ms;
        if (!std::isfinite(ms) || ms <= 0) {
            fail();
            return;
        }
        double now = 0;
        if (read_valid(cpu_, now)) {
            selected_ = cpu_;
            thread_cpu_ = true;
        } else if (read_valid(wall_, now)) {
            selected_ = wall_;
        } else {
            fail();
            return;
        }
        start_ = last_ = now;
    }

    void clear() {
        active_ = failed_ = thread_cpu_ = false;
        selected_ = nullptr;
        start_ = last_ = limit_ = elapsed_ = 0;
    }

    // Sample immediately before and after synchronous native work to charge
    // that interval to the caller's remaining native allowance.
    bool expired(double* nativeAllowance = nullptr) {
        if (!active_) return false;
        if (failed_) return true;
        double now = 0;
        if (!read_valid(selected_, now) || now < last_) {
            fail();
            return true;
        }
        if (nativeAllowance && *nativeAllowance > 0) {
            const double credit = std::min(now - last_, *nativeAllowance);
            start_ += credit;
            *nativeAllowance -= credit;
        }
        last_ = now;
        elapsed_ = now - start_;
        if (!std::isfinite(elapsed_)) fail();
        if (elapsed_ >= limit_) failed_ = true;
        return failed_;
    }

    bool uses_thread_cpu() const { return thread_cpu_; }
    // Last sampled elapsed time; no additional clock read or epoch changes.
    double elapsed_ms() const { return elapsed_; }
    double limit_ms() const { return limit_; }

private:
    static bool read_valid(Reader reader, double &value) {
        return reader && reader(value) && std::isfinite(value);
    }

    static bool read_thread_cpu(double &ms) {
        const int saved_errno = errno;
        bool ok = false;
#ifdef CLOCK_THREAD_CPUTIME_ID
        timespec ts{};
        if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) == 0 &&
            ts.tv_sec >= 0 && ts.tv_nsec >= 0 && ts.tv_nsec < 1000000000L) {
            ms = static_cast<double>(ts.tv_sec) * 1000.0 +
                 static_cast<double>(ts.tv_nsec) / 1000000.0;
            ok = std::isfinite(ms);
        }
#else
        (void)ms;
#endif
        errno = saved_errno;
        return ok;
    }

    static bool read_wall(double &ms) {
        const int saved_errno = errno;
        ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        errno = saved_errno;
        return std::isfinite(ms);
    }

    void fail() {
        failed_ = true;
        elapsed_ = std::numeric_limits<double>::infinity();
    }

    Reader cpu_;
    Reader wall_;
    Reader selected_ = nullptr;
    bool active_ = false;
    bool failed_ = false;
    bool thread_cpu_ = false;
    double start_ = 0;
    double last_ = 0;
    double limit_ = 0;
    double elapsed_ = 0;
};

} // namespace liveshell_budget
