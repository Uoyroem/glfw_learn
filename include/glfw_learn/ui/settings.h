#pragma once

namespace glfw_learn::ui {

struct Settings {
  bool lighting_grid = true;
  int light_quality = 16;
  bool show_fps = true;
  float camera_speed_mps = 3.0f;
};

inline constexpr int kLightQualitySteps[] = {4, 8, 16};
inline constexpr int kCameraSpeedMinMps = 1;
inline constexpr int kCameraSpeedMaxMps = 6;

}  // namespace glfw_learn::ui
