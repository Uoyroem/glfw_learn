#pragma once

namespace glfw_learn::sandbox {

// Present-rate FPS from host time. A skipped frame does not count.
class FpsMeter {
 public:
  void OnDrawnFrame(float host_time);
  int Fps() const { return fps_; }

 private:
  float window_start_ = 0;
  int frames_ = 0;
  int fps_ = 0;
  bool started_ = false;
};

}  // namespace glfw_learn::sandbox
