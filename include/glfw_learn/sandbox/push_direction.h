#pragma once

#include <cmath>

#include "glfw_learn/domain/types.h"

namespace glfw_learn::sandbox {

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
