#include "engine/core/timing.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fps::core {

FrameTiming::FrameTiming(double maximumDeltaSeconds) : maximumDelta(maximumDeltaSeconds) {
    if (!std::isfinite(maximumDelta) || maximumDelta <= 0) {
        throw std::invalid_argument("maximum frame delta must be positive and finite");
    }
}

FrameSample FrameTiming::record(double realSeconds) {
    if (!std::isfinite(realSeconds) || realSeconds < 0) {
        throw std::invalid_argument("frame delta must be nonnegative and finite");
    }
    samples[next] = realSeconds;
    next = (next + 1) % samples.size();
    count = std::min(count + 1, samples.size());
    return {realSeconds, std::min(realSeconds, maximumDelta)};
}

FrameStats FrameTiming::statistics() const {
    FrameStats stats;
    stats.count = count;
    for (std::size_t i = 0; i < count; ++i) {
        stats.averageSeconds += samples[i];
        stats.maximumSeconds = std::max(stats.maximumSeconds, samples[i]);
    }
    if (count != 0) {
        stats.averageSeconds /= static_cast<double>(count);
    }
    return stats;
}

double FrameClock::tick() {
    const auto now = std::chrono::steady_clock::now();
    const auto elapsed = std::chrono::duration<double>(now - previous).count();
    previous = now;
    return elapsed;
}

FixedStepper::FixedStepper(double step, unsigned maximumSteps)
    : step(step), maximumSteps(maximumSteps) {
    if (!std::isfinite(step) || step < .001 || step > .25 || maximumSteps == 0 ||
        maximumSteps > 32) {
        throw std::invalid_argument(
            "fixed step must be .001..0.25 seconds with 1..32 catch-up ticks");
    }
}

FixedSteps FixedStepper::advance(double seconds) {
    if (!std::isfinite(seconds) || seconds < 0 || seconds > .25) {
        throw std::invalid_argument(
            "fixed step requires a finite clamped delta in 0..0.25 seconds");
    }
    accumulator += seconds;
    const auto available = static_cast<unsigned>(std::floor((accumulator + step * 1e-9) / step));
    const auto count = std::min(available, maximumSteps);
    accumulator = std::max(0.0, accumulator - available * step);
    return {count, std::min(accumulator / step, 1.0), (available - count) * step};
}

void FixedStepper::reset() {
    accumulator = 0;
}

} // namespace fps::core
