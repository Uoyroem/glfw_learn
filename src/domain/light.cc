#include "glfw_learn/domain/world.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <vector>

namespace glfw_learn::domain {
namespace {

std::uint64_t CellKey(int x, int y, int z) {
  const auto pack = [](int value) {
    return static_cast<std::uint64_t>(static_cast<std::uint32_t>(value) &
                                      0x1fffffu);
  };
  return pack(x) | (pack(y) << 21) | (pack(z) << 42);
}

int FloorDiv(int value, int divisor) {
  if (value >= 0) {
    return value / divisor;
  }
  return -(((-value) + divisor - 1) / divisor);
}

std::uint16_t Quantize(double value) {
  const double clamped = std::max(0.0, std::min(1.0, value));
  return static_cast<std::uint16_t>(std::lround(clamped * kLightMax));
}

LightRgb AddLight(LightRgb a, LightRgb b) {
  const auto add = [](std::uint16_t left, std::uint16_t right) {
    return static_cast<std::uint16_t>(
        std::min<int>(kLightMax, static_cast<int>(left) + right));
  };
  return LightRgb{add(a.r, b.r), add(a.g, b.g), add(a.b, b.b)};
}

bool EmptyLight(LightRgb light) {
  return light.r == 0 && light.g == 0 && light.b == 0;
}

LightRgb ColorLight(std::uint8_t r, std::uint8_t g, std::uint8_t b,
                    double intensity) {
  return LightRgb{Quantize(intensity * (static_cast<double>(r) / 255.0)),
                  Quantize(intensity * (static_cast<double>(g) / 255.0)),
                  Quantize(intensity * (static_cast<double>(b) / 255.0))};
}

double LampStrength(Emissive emissive) {
  const int level = std::min<int>(emissive.level, kMaxLightLevel);
  if (level <= 0) {
    return 0.0;
  }
  return kLampIntensity * (static_cast<double>(level) / kMaxLightLevel);
}

LightRgb SeedLight(Emissive emissive) {
  return ColorLight(emissive.r, emissive.g, emissive.b, LampStrength(emissive));
}

double LampFalloff(double distance_m, double intensity) {
  if (distance_m >= kLampCutoffMeters) {
    return 0.0;
  }
  const double radius = std::max(distance_m, kLampMinMeters);
  return std::min(1.0, intensity / (radius * radius));
}

int AxisDistance(int point, int min, int max_exclusive) {
  if (point < min) {
    return min - point;
  }
  if (point >= max_exclusive) {
    return point - (max_exclusive - 1);
  }
  return 0;
}

int DistanceToBox(Vec3i point, const Aabb& box) {
  const int dx = AxisDistance(point.x, box.min.x, box.max.x);
  const int dy = AxisDistance(point.y, box.min.y, box.max.y);
  const int dz = AxisDistance(point.z, box.min.z, box.max.z);
  return static_cast<int>(
      std::lround(std::sqrt(static_cast<double>(dx) * dx +
                            static_cast<double>(dy) * dy +
                            static_cast<double>(dz) * dz)));
}

Vec3i ClosestCell(const Aabb& box, Vec3i point) {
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

Aabb Inflate(Aabb box, int amount) {
  box.min.x -= amount;
  box.min.y -= amount;
  box.min.z -= amount;
  box.max.x += amount;
  box.max.y += amount;
  box.max.z += amount;
  return box;
}

Aabb SegmentBounds(Vec3i a, Vec3i b) {
  return Aabb{Vec3i{std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)},
              Vec3i{std::max(a.x, b.x) + 1, std::max(a.y, b.y) + 1,
                    std::max(a.z, b.z) + 1}};
}

bool SegmentHitsBox(Vec3i from, Vec3i to, const Aabb& box) {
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

void SunDirection(double& x, double& y, double& z) {
  const double length =
      std::sqrt(kSunDirX * kSunDirX + kSunDirY * kSunDirY + kSunDirZ * kSunDirZ);
  x = kSunDirX / length;
  y = kSunDirY / length;
  z = kSunDirZ / length;
}

Aabb ExtrudeAabb(Aabb box, double dir_x, double dir_y, double dir_z,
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

}  // namespace

Aabb LightDirtyBounds(Aabb changed) {
  double sun_x = 0;
  double sun_y = 0;
  double sun_z = 0;
  SunDirection(sun_x, sun_y, sun_z);
  const Aabb lamp = Inflate(changed, kMaxLightReachCells);
  const Aabb shadow =
      ExtrudeAabb(changed, -sun_x, -sun_y, -sun_z, kSunRayMeters);
  return Union(lamp, shadow);
}

Aabb LightQueryBounds(Aabb sample_bounds) {
  double sun_x = 0;
  double sun_y = 0;
  double sun_z = 0;
  SunDirection(sun_x, sun_y, sun_z);
  sample_bounds = Inflate(sample_bounds, 1);
  const Aabb lamp = Inflate(sample_bounds, kMaxLightReachCells);
  const Aabb sun = ExtrudeAabb(sample_bounds, sun_x, sun_y, sun_z, kSunRayMeters);
  return Union(lamp, sun);
}

LightSampler::LightSampler(const std::vector<Voxel>& voxels)
    : voxels_(voxels), seen_(voxels.size(), 0) {
  for (std::size_t i = 0; i < voxels_.size(); ++i) {
    const Aabb box = voxels_[i].Bounds();
    const int min_x = FloorDiv(box.min.x, kOverlapCell);
    const int min_y = FloorDiv(box.min.y, kOverlapCell);
    const int min_z = FloorDiv(box.min.z, kOverlapCell);
    const int max_x = FloorDiv(box.max.x - 1, kOverlapCell);
    const int max_y = FloorDiv(box.max.y - 1, kOverlapCell);
    const int max_z = FloorDiv(box.max.z - 1, kOverlapCell);
    for (int z = min_z; z <= max_z; ++z) {
      for (int y = min_y; y <= max_y; ++y) {
        for (int x = min_x; x <= max_x; ++x) {
          buckets_[CellKey(x, y, z)].push_back(i);
        }
      }
    }
    if (voxels_[i].emissive.level > 0) {
      lamps_.push_back(i);
    }
  }
}

const Voxel* LightSampler::OccupantAt(Vec3i cell) const {
  const auto bucket = buckets_.find(
      CellKey(FloorDiv(cell.x, kOverlapCell), FloorDiv(cell.y, kOverlapCell),
              FloorDiv(cell.z, kOverlapCell)));
  if (bucket == buckets_.end()) {
    return nullptr;
  }
  for (const std::size_t index : bucket->second) {
    if (Contains(voxels_[index].Bounds(), cell)) {
      return &voxels_[index];
    }
  }
  return nullptr;
}

LightRgb LightSampler::At(Vec3i cell) const {
  const std::uint64_t key = CellKey(cell.x, cell.y, cell.z);
  const auto cached = cache_.find(key);
  if (cached != cache_.end()) {
    return cached->second;
  }
  const LightRgb received = Compute(cell);
  cache_.emplace(key, received);
  return received;
}

bool LightSampler::Occluded(Vec3i from, Vec3i to, VoxelId ignore_a,
                            VoxelId ignore_b) const {
  const double origin_x = from.x + 0.5;
  const double origin_y = from.y + 0.5;
  const double origin_z = from.z + 0.5;
  const double delta_x = (to.x + 0.5) - origin_x;
  const double delta_y = (to.y + 0.5) - origin_y;
  const double delta_z = (to.z + 0.5) - origin_z;
  const double infinity = std::numeric_limits<double>::infinity();

  int hash_x = FloorDiv(from.x, kOverlapCell);
  int hash_y = FloorDiv(from.y, kOverlapCell);
  int hash_z = FloorDiv(from.z, kOverlapCell);
  const int end_x = FloorDiv(to.x, kOverlapCell);
  const int end_y = FloorDiv(to.y, kOverlapCell);
  const int end_z = FloorDiv(to.z, kOverlapCell);
  const int step_x = (delta_x > 0.0) - (delta_x < 0.0);
  const int step_y = (delta_y > 0.0) - (delta_y < 0.0);
  const int step_z = (delta_z > 0.0) - (delta_z < 0.0);

  const auto next_plane = [&](int hash, int step, double origin, double delta) {
    if (step == 0) {
      return infinity;
    }
    const double plane =
        static_cast<double>(step > 0 ? (hash + 1) * kOverlapCell
                                     : hash * kOverlapCell);
    return (plane - origin) / delta;
  };
  double t_max_x = next_plane(hash_x, step_x, origin_x, delta_x);
  double t_max_y = next_plane(hash_y, step_y, origin_y, delta_y);
  double t_max_z = next_plane(hash_z, step_z, origin_z, delta_z);
  const double t_delta_x =
      step_x == 0 ? infinity
                  : std::abs(static_cast<double>(kOverlapCell) / delta_x);
  const double t_delta_y =
      step_y == 0 ? infinity
                  : std::abs(static_cast<double>(kOverlapCell) / delta_y);
  const double t_delta_z =
      step_z == 0 ? infinity
                  : std::abs(static_cast<double>(kOverlapCell) / delta_z);

  if (++seen_tick_ == 0) {
    std::fill(seen_.begin(), seen_.end(), 0);
    seen_tick_ = 1;
  }

  const auto hits_bucket = [&](int x, int y, int z) {
    const auto bucket = buckets_.find(CellKey(x, y, z));
    if (bucket == buckets_.end()) {
      return false;
    }
    for (const std::size_t index : bucket->second) {
      if (seen_[index] == seen_tick_) {
        continue;
      }
      seen_[index] = seen_tick_;
      const Voxel& other = voxels_[index];
      if (other.id == ignore_a || other.id == ignore_b) {
        continue;
      }
      if (SegmentHitsBox(from, to, other.Bounds())) {
        return true;
      }
    }
    return false;
  };

  const int max_steps = std::abs(end_x - hash_x) + std::abs(end_y - hash_y) +
                        std::abs(end_z - hash_z) + 3;
  for (int step = 0; step <= max_steps; ++step) {
    if (hits_bucket(hash_x, hash_y, hash_z)) {
      return true;
    }
    if (hash_x == end_x && hash_y == end_y && hash_z == end_z) {
      break;
    }
    if (t_max_x < t_max_y) {
      if (t_max_x < t_max_z) {
        hash_x += step_x;
        t_max_x += t_delta_x;
      } else {
        hash_z += step_z;
        t_max_z += t_delta_z;
      }
    } else if (t_max_y < t_max_z) {
      hash_y += step_y;
      t_max_y += t_delta_y;
    } else {
      hash_z += step_z;
      t_max_z += t_delta_z;
    }
  }
  return false;
}

LightRgb LightSampler::Compute(Vec3i cell) const {
  LightRgb received{};
  const Voxel* occupant = OccupantAt(cell);
  if (occupant != nullptr && occupant->emissive.level > 0) {
    received = SeedLight(occupant->emissive);
  }

  for (const std::size_t lamp_index : lamps_) {
    const Voxel& lamp = voxels_[lamp_index];
    const double intensity = LampStrength(lamp.emissive);
    if (intensity <= 0.0) {
      continue;
    }
    if (occupant != nullptr && occupant->id == lamp.id) {
      continue;
    }
    const Aabb lamp_box = lamp.Bounds();
    const int distance_cells = DistanceToBox(cell, lamp_box);
    const double distance_m =
        MetersFromCells(static_cast<double>(distance_cells));
    const double falloff = LampFalloff(distance_m, intensity);
    if (falloff <= 0.0) {
      if (distance_cells <= 0) {
        received = AddLight(received, SeedLight(lamp.emissive));
      }
      continue;
    }

    const Vec3i from = ClosestCell(lamp_box, cell);
    if (!Occluded(from, cell, lamp.id,
                  occupant == nullptr ? 0 : occupant->id)) {
      received = AddLight(
          received, ColorLight(lamp.emissive.r, lamp.emissive.g,
                               lamp.emissive.b, falloff));
    }
  }

  double sun_x = 0;
  double sun_y = 0;
  double sun_z = 0;
  SunDirection(sun_x, sun_y, sun_z);
  const int reach = CellsFromMetersRounded(kSunRayMeters);
  const Vec3i sun_end{
      cell.x + static_cast<int>(std::lround(sun_x * reach)),
      cell.y + static_cast<int>(std::lround(sun_y * reach)),
      cell.z + static_cast<int>(std::lround(sun_z * reach))};
  if (!Occluded(cell, sun_end, occupant == nullptr ? 0 : occupant->id, 0)) {
    received = AddLight(received, ColorLight(255, 255, 255, kSunIrradiance));
  }
  return received;
}

LightRgb SampleLight(const std::vector<Voxel>& voxels, Vec3i cell) {
  return LightSampler(voxels).At(cell);
}

void World::NoteLightChange(Aabb bounds) {
  if (!light_change_any_) {
    light_change_bounds_ = bounds;
    light_change_any_ = true;
  } else {
    light_change_bounds_ = Union(light_change_bounds_, bounds);
  }
  light_dirty_ = true;
}

void World::RebuildLight() {
  if (!light_dirty_ || !light_change_any_) {
    light_dirty_ = false;
    return;
  }
  light_dirty_ = false;
  light_change_any_ = false;
  changes_.push_back(WorldChange{ChangeKind::LightUpdated, 0,
                                 LightDirtyBounds(light_change_bounds_)});
}

LightRgb World::LightAt(Vec3i cell) const {
  return LightSampler(All()).At(cell);
}

bool World::SetEmissive(VoxelId id, Emissive emissive) {
  const auto it = voxels_.find(id);
  if (it == voxels_.end()) {
    return false;
  }
  if (emissive.level > kMaxLightLevel) {
    emissive.level = kMaxLightLevel;
  }
  it->second.emissive = emissive;
  NoteLightChange(it->second.Bounds());
  return true;
}

}  // namespace glfw_learn::domain
