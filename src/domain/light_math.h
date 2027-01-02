#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "glfw_learn/domain/types.h"

namespace glfw_learn::domain {

inline std::uint64_t LightCellKey(int x, int y, int z) {
  const auto pack = [](int value) {
    return static_cast<std::uint64_t>(static_cast<std::uint32_t>(value) &
                                      0x1fffffu);
  };
  return pack(x) | (pack(y) << 21) | (pack(z) << 42);
}

inline int LightFloorDiv(int value, int divisor) {
  if (value >= 0) {
    return value / divisor;
  }
  return -(((-value) + divisor - 1) / divisor);
}

inline std::uint16_t QuantizeLight(double value) {
  const double clamped = std::max(0.0, std::min(1.0, value));
  return static_cast<std::uint16_t>(std::lround(clamped * kLightMax));
}

inline LightRgb AddLight(LightRgb a, LightRgb b) {
  const auto add = [](std::uint16_t left, std::uint16_t right) {
    return static_cast<std::uint16_t>(
        std::min<int>(kLightMax, static_cast<int>(left) + right));
  };
  return LightRgb{add(a.r, b.r), add(a.g, b.g), add(a.b, b.b)};
}

inline LightRgb ColorLight(std::uint8_t r, std::uint8_t g, std::uint8_t b,
                           double intensity) {
  return LightRgb{QuantizeLight(intensity * (static_cast<double>(r) / 255.0)),
                  QuantizeLight(intensity * (static_cast<double>(g) / 255.0)),
                  QuantizeLight(intensity * (static_cast<double>(b) / 255.0))};
}

inline double LampStrength(Emissive emissive) {
  const int level = std::min<int>(emissive.level, kMaxLightLevel);
  if (level <= 0) {
    return 0.0;
  }
  return kLampIntensity * (static_cast<double>(level) / kMaxLightLevel);
}

inline LightRgb SeedLight(Emissive emissive) {
  return ColorLight(emissive.r, emissive.g, emissive.b, LampStrength(emissive));
}

inline double LampFalloff(double distance_m, double intensity) {
  if (distance_m >= kLampCutoffMeters) {
    return 0.0;
  }
  const double radius = std::max(distance_m, kLampMinMeters);
  return std::min(1.0, intensity / (radius * radius));
}

inline int AxisDistance(int point, int min, int max_exclusive) {
  if (point < min) {
    return min - point;
  }
  if (point >= max_exclusive) {
    return point - (max_exclusive - 1);
  }
  return 0;
}

inline int DistanceToBox(Vec3i point, const Aabb& box) {
  const int dx = AxisDistance(point.x, box.min.x, box.max.x);
  const int dy = AxisDistance(point.y, box.min.y, box.max.y);
  const int dz = AxisDistance(point.z, box.min.z, box.max.z);
  return static_cast<int>(
      std::lround(std::sqrt(static_cast<double>(dx) * dx +
                            static_cast<double>(dy) * dy +
                            static_cast<double>(dz) * dz)));
}

inline Vec3i ClosestCell(const Aabb& box, Vec3i point) {
  const auto clamp_axis = [](int value, int min, int max_exclusive) {
    if (value < min) {
      return min;
    }
    if (value >= max_exclusive) {
      return max_exclusive - 1;
    }
    return value;
  };
  return Vec3i{clamp_axis(point.x, box.min.x, box.max.x),
               clamp_axis(point.y, box.min.y, box.max.y),
               clamp_axis(point.z, box.min.z, box.max.z)};
}

inline Aabb InflateAabb(Aabb box, int amount) {
  box.min.x -= amount;
  box.min.y -= amount;
  box.min.z -= amount;
  box.max.x += amount;
  box.max.y += amount;
  box.max.z += amount;
  return box;
}

inline bool SegmentHitsBox(Vec3i from, Vec3i to, const Aabb& box) {
  const double origin[3] = {from.x + 0.5, from.y + 0.5, from.z + 0.5};
  const double target[3] = {to.x + 0.5, to.y + 0.5, to.z + 0.5};
  const double bounds_min[3] = {static_cast<double>(box.min.x),
                                static_cast<double>(box.min.y),
                                static_cast<double>(box.min.z)};
  const double bounds_max[3] = {static_cast<double>(box.max.x),
                                static_cast<double>(box.max.y),
                                static_cast<double>(box.max.z)};
  double t0 = 0.0;
  double t1 = 1.0;
  for (int axis = 0; axis < 3; ++axis) {
    const double delta = target[axis] - origin[axis];
    if (std::abs(delta) < 1e-9) {
      if (origin[axis] < bounds_min[axis] || origin[axis] >= bounds_max[axis]) {
        return false;
      }
      continue;
    }
    double enter = (bounds_min[axis] - origin[axis]) / delta;
    double leave = (bounds_max[axis] - origin[axis]) / delta;
    if (enter > leave) {
      std::swap(enter, leave);
    }
    t0 = std::max(t0, enter);
    t1 = std::min(t1, leave);
    if (t0 > t1) {
      return false;
    }
  }
  return t1 > 0.001 && t0 < 0.999;
}

inline void SunDirection(double& x, double& y, double& z) {
  const double length =
      std::sqrt(kSunDirX * kSunDirX + kSunDirY * kSunDirY + kSunDirZ * kSunDirZ);
  x = kSunDirX / length;
  y = kSunDirY / length;
  z = kSunDirZ / length;
}

inline Aabb ExtrudeAabb(Aabb box, double dir_x, double dir_y, double dir_z,
                        double meters) {
  const int reach = CellsFromMetersRounded(meters);
  const int dx = static_cast<int>(std::lround(dir_x * reach));
  const int dy = static_cast<int>(std::lround(dir_y * reach));
  const int dz = static_cast<int>(std::lround(dir_z * reach));
  if (dx < 0) {
    box.min.x += dx;
  } else {
    box.max.x += dx;
  }
  if (dy < 0) {
    box.min.y += dy;
  } else {
    box.max.y += dy;
  }
  if (dz < 0) {
    box.min.z += dz;
  } else {
    box.max.z += dz;
  }
  return box;
}

inline Vec3i SunRayEnd(Vec3i cell) {
  double sun_x = 0;
  double sun_y = 0;
  double sun_z = 0;
  SunDirection(sun_x, sun_y, sun_z);
  const int reach = CellsFromMetersRounded(kSunRayMeters);
  return Vec3i{cell.x + static_cast<int>(std::lround(sun_x * reach)),
               cell.y + static_cast<int>(std::lround(sun_y * reach)),
               cell.z + static_cast<int>(std::lround(sun_z * reach))};
}

inline bool LampTouchesCell(Vec3i cell, const Aabb& lamp_box, Emissive emissive) {
  if (LampStrength(emissive) <= 0.0) {
    return false;
  }
  // Same answer as LampFalloff of the rounded DistanceToBox being above zero,
  // without the square root: every cached cell asks this for every lamp.
  constexpr double kReach = CellsFromMeters(kLampCutoffMeters) - 0.5;
  const double dx = AxisDistance(cell.x, lamp_box.min.x, lamp_box.max.x);
  const double dy = AxisDistance(cell.y, lamp_box.min.y, lamp_box.max.y);
  const double dz = AxisDistance(cell.z, lamp_box.min.z, lamp_box.max.z);
  return dx * dx + dy * dy + dz * dz < kReach * kReach;
}

}  // namespace glfw_learn::domain
