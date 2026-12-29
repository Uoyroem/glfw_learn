#pragma once

namespace glfw_learn::application {

inline constexpr double kPhysicsStepSeconds = 1.0 / 60.0;
inline constexpr int kMaxPhysicsStepsPerFrame = 4;
inline constexpr double kMaxFrameDtSeconds = 0.1;

// Accumulates frame time and yields 1/60 s physics steps. A long frame runs at
// most four steps; leftover whole steps are discarded so the remainder stays
// below one step. Below about 15 FPS the world lags the clock on purpose.
class FixedStepAccumulator {
 public:
  int Consume(double frame_dt);
  double Remainder() const { return remainder_; }
  void Reset() { remainder_ = 0.0; }

 private:
  double remainder_ = 0.0;
};

}  // namespace glfw_learn::application
