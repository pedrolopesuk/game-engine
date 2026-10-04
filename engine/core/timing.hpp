#pragma once

#include <array>
#include <chrono>
#include <cstddef>

namespace fps::core {

struct FrameSample {
    double realSeconds;
    double clampedSeconds;
};

struct FrameStats {
    double averageSeconds = 0;
    double maximumSeconds = 0;
    std::size_t count = 0;
};

// Fixed-size rolling diagnostics retain real deltas, including stalls. Clamp is for future
// simulation consumers, not a way to hide slow frames.
class FrameTiming {
  public:
    explicit FrameTiming(double maximumDeltaSeconds = 0.25);
    FrameSample record(double realSeconds);
    FrameStats statistics() const;

  private:
    double maximumDelta;
    std::array<double, 120> samples{};
    std::size_t next = 0;
    std::size_t count = 0;
};

// Monotonic elapsed time since the prior tick; independent of wall-clock adjustments.
class FrameClock {
  public:
    double tick();

  private:
    std::chrono::steady_clock::time_point previous = std::chrono::steady_clock::now();
};

inline constexpr double simulationStepSeconds = 1.0 / 60.0;

struct FixedSteps {
    unsigned count = 0;
    double alpha = 0;
    double droppedSeconds = 0;
};

// Plans constant ticks from clamped frame deltas. Drops whole excess ticks after the
// catch-up budget, retaining a fractional interpolation remainder; never changes tick dt.
class FixedStepper {
  public:
    explicit FixedStepper(double step = simulationStepSeconds, unsigned maximumSteps = 8);
    FixedSteps advance(double seconds);
    void reset();

  private:
    double step;
    unsigned maximumSteps;
    double accumulator = 0;
};

} // namespace fps::core
