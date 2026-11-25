// Deterministic clock tests and real QuickJS interrupt integration. GPL-3.0.
#include "../src/liveshell_runtime_budget.hpp"
#include <quickjs.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <thread>

using liveshell_budget::RuntimeBudget;

namespace {
double cpu_now = 0, wall_now = 0;
bool cpu_ok = true, wall_ok = true;
unsigned cpu_reads = 0, wall_reads = 0;
bool cpu(double &value) { ++cpu_reads; value = cpu_now; return cpu_ok; }
bool wall(double &value) { ++wall_reads; value = wall_now; return wall_ok; }
void check(bool value, const char *message) {
    if (!value) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
void reset() {
    cpu_now = 10; wall_now = 1000;
    cpu_ok = wall_ok = true;
    cpu_reads = wall_reads = 0;
}
void fake_clock_tests() {
    reset();
    RuntimeBudget budget(cpu, wall);
    check(!budget.expired(), "inactive budget");
    budget.begin(24);
    check(budget.uses_thread_cpu(), "prefer thread CPU");
    cpu_now += 1; wall_now += 100;
    check(!budget.expired(), "100 ms preemption with 1 ms CPU stays within budget");
    check(budget.elapsed_ms() == 1 && wall_reads == 0, "CPU epoch only");
    cpu_now += 23;
    check(budget.expired(), "exact CPU limit expires");
    budget.begin(24);
    cpu_now += 25;
    check(budget.expired(), "CPU beyond limit expires");

    reset(); cpu_ok = false;
    budget.begin(24);
    check(!budget.uses_thread_cpu(), "unavailable CPU falls back at begin");
    cpu_ok = true; cpu_now = 1e9; wall_now += 1;
    check(!budget.expired() && cpu_reads == 1, "fallback stays in wall epoch");
    wall_now += 23;
    check(budget.expired(), "fallback wall limit expires");

    reset(); budget.begin(24); cpu_ok = false;
    check(budget.expired() && wall_reads == 0, "mid-budget CPU failure fails closed");
    cpu_ok = true;
    check(budget.expired(), "clock failure stays expired");
    budget.begin(24);
    check(!budget.expired(), "new scope clears clock failure");
    cpu_now -= 1;
    check(budget.expired(), "backward CPU fails closed");
    reset(); budget.begin(24); cpu_now += 2;
    check(!budget.expired(), "first advancing sample");
    cpu_now -= 1;
    check(budget.expired(), "backward movement after first sample fails closed");

    reset(); cpu_ok = false; budget.begin(24); wall_ok = false;
    check(budget.expired(), "mid-budget wall failure fails closed");
    reset(); cpu_ok = false; budget.begin(24); --wall_now;
    check(budget.expired(), "backward wall fails closed");
    reset(); cpu_ok = wall_ok = false; budget.begin(24);
    check(budget.expired(), "both clocks unavailable fail closed");
    reset(); cpu_now = std::numeric_limits<double>::quiet_NaN();
    budget.begin(24);
    check(!budget.uses_thread_cpu() && !budget.expired(), "invalid CPU start can fall back");
    wall_now = std::numeric_limits<double>::infinity();
    check(budget.expired(), "nonfinite subsequent sample fails closed");
    reset(); budget.begin(24); cpu_now = std::numeric_limits<double>::quiet_NaN();
    check(budget.expired() && wall_reads == 0, "nonfinite CPU sample never changes epoch");
    reset(); cpu_now = -std::numeric_limits<double>::max(); budget.begin(24);
    cpu_now = std::numeric_limits<double>::max();
    check(budget.expired(), "overflowed elapsed difference fails closed");

    const double invalid[] = {0, -1, std::numeric_limits<double>::infinity(),
                             std::numeric_limits<double>::quiet_NaN()};
    for (double ms : invalid) {
        reset(); budget.begin(ms);
        check(budget.expired() && cpu_reads == 0 && wall_reads == 0,
              "invalid duration fails closed without reading clocks");
    }
    budget.clear();
    check(!budget.expired() && !budget.uses_thread_cpu() && budget.elapsed_ms() == 0,
          "clear removes active budget and diagnostics");
    reset(); budget.begin(24);
    check(!budget.expired() && budget.limit_ms() == 24, "new scope after clear");
    reset(); budget.begin(24);
    double nativeAllowance = 40;
    cpu_now += 5;
    check(!budget.expired(), "script time sampled before native work");
    cpu_now += 35;
    check(!budget.expired(&nativeAllowance) && budget.elapsed_ms() == 5 && nativeAllowance == 5,
          "native work consumes only its own measured allowance");
    cpu_now += 20;
    check(!budget.expired(&nativeAllowance) && budget.elapsed_ms() == 20 && nativeAllowance == 0,
          "work past the native allowance still consumes script time");
    cpu_now += 4;
    check(budget.expired(), "charging native work preserves the script deadline");
    RuntimeBudget missing(nullptr, nullptr); missing.begin(24);
    check(missing.expired(), "missing injected readers fail closed");
    std::puts("fake_clocks result=PASS preemption_wall_ms=100 preemption_cpu_ms=1");
}

struct InterruptState {
    RuntimeBudget budget;
    unsigned calls = 0;
    bool sleep_once = false;
    bool slept = false;
};
int interrupt(JSRuntime *, void *opaque) {
    auto &state = *static_cast<InterruptState *>(opaque);
    ++state.calls;
    if (state.sleep_once && !state.slept) {
        state.slept = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
    }
    return state.budget.expired() ? 1 : 0;
}
double wall_ms(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();
}
void quickjs_tests() {
    JSRuntime *runtime = JS_NewRuntime();
    check(runtime != nullptr, "QuickJS runtime allocation");
    JSContext *context = JS_NewContext(runtime);
    check(context != nullptr, "QuickJS context allocation");
    InterruptState state;
    JS_SetInterruptHandler(runtime, interrupt, &state);

    errno = EDOM;
    state.budget.begin(24);
    check(errno == EDOM, "real begin preserves errno");
    check(state.budget.uses_thread_cpu(), "host has real thread CPU clock");
    check(!state.budget.expired() && errno == EDOM, "real sample preserves errno");
    std::printf("clock_source=thread_cpu limit_ms=%.0f\n", state.budget.limit_ms());

    state.sleep_once = true;
    state.budget.begin(24);
    auto start = std::chrono::steady_clock::now();
    const char *finite = "var total=0; for(var i=0;i<10000;++i) total+=i; total;";
    JSValue result = JS_Eval(context, finite, std::strlen(finite), "finite.js", JS_EVAL_TYPE_GLOBAL);
    const double finite_wall = wall_ms(start);
    check(!JS_IsException(result), "finite JavaScript survives simulated preemption");
    int64_t total = 0;
    check(JS_ToInt64(context, &total, result) == 0 && total == 49995000,
          "finite JavaScript actual result");
    check(state.slept && state.calls > 0 && finite_wall >= 35,
          "interrupt callback actually slept 40 ms");
    check(!state.budget.expired(), "finite JavaScript consumed under 24 CPU ms");
    std::printf("finite_js result=%lld wall_ms=%.3f cpu_ms=%.3f interrupts=%u slept_ms=40\n",
                static_cast<long long>(total), finite_wall, state.budget.elapsed_ms(), state.calls);
    JS_FreeValue(context, result);

    state.calls = 0;
    state.sleep_once = false;
    state.budget.begin(24);
    start = std::chrono::steady_clock::now();
    const char *infinite = "while(true){}";
    result = JS_Eval(context, infinite, std::strlen(infinite), "infinite.js", JS_EVAL_TYPE_GLOBAL);
    const double infinite_wall = wall_ms(start);
    check(JS_IsException(result), "unbounded JavaScript interrupts");
    check(state.budget.expired() && state.calls > 0 && infinite_wall < 2000,
          "unbounded loop expires within two wall seconds");
    JSValue exception = JS_GetException(context);
    const char *message = JS_ToCString(context, exception);
    check(message != nullptr && std::strstr(message, "interrupted") != nullptr,
          "actual QuickJS exception reports interruption");
    std::printf("infinite_js exception=%s wall_ms=%.3f cpu_ms=%.3f interrupts=%u\n",
                message, infinite_wall, state.budget.elapsed_ms(), state.calls);
    JS_FreeCString(context, message);
    JS_FreeValue(context, exception);
    JS_FreeValue(context, result);

    state.budget.clear();
    state.budget.begin(24);
    result = JS_Eval(context, "6*7", 3, "recovery.js", JS_EVAL_TYPE_GLOBAL);
    int32_t recovery = 0;
    check(!JS_IsException(result) && JS_ToInt32(context, &recovery, result) == 0 && recovery == 42,
          "same runtime recovers in a new budget scope");
    std::printf("recovery_js result=%d\n", recovery);
    JS_FreeValue(context, result);
    state.budget.clear();
    JS_SetInterruptHandler(runtime, nullptr, nullptr);
    JS_FreeContext(context);
    JS_FreeRuntime(runtime);
}
} // namespace

int main() {
    fake_clock_tests();
    quickjs_tests();
    std::puts("runtime_budget result=PASS actual_quickjs=1 host_only=1");
}
