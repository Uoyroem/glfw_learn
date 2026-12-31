#include "glfw_learn/sandbox/fps_meter.h"

#include <cmath>

namespace glfw_learn::sandbox {

void FpsMeter::OnDrawnFrame(float host_time) {
  if (!started_) {
    started_ = true;
    window_start_ = host_time;
    frames_ = 1;
    return;
  }
  ++frames_;
  const float elapsed = host_time - window_start_;
  if (elapsed < 0.25f) {
    return;
  }
  if (elapsed > 0.0f) {
    fps_ = static_cast<int>(std::lround(static_cast<double>(frames_) /
                                        static_cast<double>(elapsed)));
  }
  if (elapsed >= 0.50f) {
    window_start_ = host_time;
    frames_ = 0;
  }
}

}  // namespace glfw_learn::sandbox
