#include "glfw_learn/application/fixed_step.h"

#include <cmath>

namespace glfw_learn::application {

int FixedStepAccumulator::Consume(double frame_dt) {
  if (frame_dt < 0.0) {
    frame_dt = 0.0;
  } else if (frame_dt > kMaxFrameDtSeconds) {
    frame_dt = kMaxFrameDtSeconds;
  }

  remainder_ += frame_dt;
  int steps = 0;
  while (remainder_ >= kPhysicsStepSeconds &&
         steps < kMaxPhysicsStepsPerFrame) {
    remainder_ -= kPhysicsStepSeconds;
    ++steps;
  }
  if (steps == kMaxPhysicsStepsPerFrame && remainder_ >= kPhysicsStepSeconds) {
    remainder_ = std::fmod(remainder_, kPhysicsStepSeconds);
  }
  if (remainder_ < 0.0) {
    remainder_ = 0.0;
  }
  return steps;
}

}  // namespace glfw_learn::application
