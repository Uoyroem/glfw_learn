#pragma once

#include <cmath>

#include "glfw_learn/domain/types.h"

namespace glfw_learn::sandbox {

inline void HorizontalLookDir(float x, float z, float& dir_x, float& dir_z) {
  const float length = std::sqrt(x * x + z * z);
  if (length < 1.0e-4f) {
    dir_x = 0.0f;
    dir_z = -1.0f;
    return;
  }
  dir_x = x / length;
  dir_z = z / length;
}

inline domain::Vec3i HorizontalGridStep(float x, float z, int step) {
  if (std::fabs(x) < 1.0e-4f && std::fabs(z) < 1.0e-4f) {
    return domain::Vec3i{0, 0, -step};
  }
  if (std::fabs(x) >= std::fabs(z)) {
    return domain::Vec3i{x >= 0.0f ? step : -step, 0, 0};
  }
  return domain::Vec3i{0, 0, z >= 0.0f ? step : -step};
}

}  // namespace glfw_learn::sandbox
