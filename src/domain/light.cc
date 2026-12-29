#include "glfw_learn/domain/world.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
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

LightRgb MaxLight(LightRgb a, LightRgb b) {
  return LightRgb{std::max(a.r, b.r), std::max(a.g, b.g), std::max(a.b, b.b)};
}

bool EmptyLight(LightRgb light) {
  return light.r == 0 && light.g == 0 && light.b == 0;
}

int MaxChannel(LightRgb light) {
  return std::max(light.r, std::max(light.g, light.b));
}

LightRgb SeedLight(Emissive emissive) {
  const int level = std::min<int>(emissive.level, kMaxLightLevel);
  if (level <= 0) {
    return {};
  }
  const auto channel = [level](std::uint8_t value) {
    return static_cast<std::uint16_t>(
        (static_cast<int>(value) * level * kMaxLightReachCells) /
        (255 * kMaxLightLevel));
  };
  return LightRgb{channel(emissive.r), channel(emissive.g), channel(emissive.b)};
}

LightRgb Decay(LightRgb seed, int distance) {
  const auto channel = [distance](std::uint16_t value) {
    if (value <= distance) {
      return static_cast<std::uint16_t>(0);
    }
    return static_cast<std::uint16_t>(value - distance);
  };
  return LightRgb{channel(seed.r), channel(seed.g), channel(seed.b)};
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
  // Ignore a hit that only touches the start or the end cell.
  return t1 > 0.001 && t0 < 0.999;
}

}  // namespace

LightSampler::LightSampler(const std::vector<Voxel>& voxels) : voxels_(voxels) {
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

LightRgb LightSampler::Compute(Vec3i cell) const {
  LightRgb received{};
  const Voxel* occupant = OccupantAt(cell);
  if (occupant != nullptr && occupant->emissive.level > 0) {
    received = SeedLight(occupant->emissive);
  }

  for (const std::size_t lamp_index : lamps_) {
    const Voxel& lamp = voxels_[lamp_index];
    const LightRgb seed = SeedLight(lamp.emissive);
    if (EmptyLight(seed)) {
      continue;
    }
    if (occupant != nullptr && occupant->id == lamp.id) {
      continue;
    }
    const Aabb lamp_box = lamp.Bounds();
    const int distance = DistanceToBox(cell, lamp_box);
    if (distance <= 0 || distance >= MaxChannel(seed)) {
      if (distance <= 0) {
        received = MaxLight(received, seed);
      }
      continue;
    }

    const Vec3i from = ClosestCell(lamp_box, cell);
    const Aabb ray_box = SegmentBounds(from, cell);
    const int min_x = FloorDiv(ray_box.min.x, kOverlapCell);
    const int min_y = FloorDiv(ray_box.min.y, kOverlapCell);
    const int min_z = FloorDiv(ray_box.min.z, kOverlapCell);
    const int max_x = FloorDiv(ray_box.max.x - 1, kOverlapCell);
    const int max_y = FloorDiv(ray_box.max.y - 1, kOverlapCell);
    const int max_z = FloorDiv(ray_box.max.z - 1, kOverlapCell);
    bool blocked = false;
    std::vector<std::size_t> seen;
    for (int z = min_z; z <= max_z && !blocked; ++z) {
      for (int y = min_y; y <= max_y && !blocked; ++y) {
        for (int x = min_x; x <= max_x && !blocked; ++x) {
          const auto bucket = buckets_.find(CellKey(x, y, z));
          if (bucket == buckets_.end()) {
            continue;
          }
          for (const std::size_t index : bucket->second) {
            if (std::find(seen.begin(), seen.end(), index) != seen.end()) {
              continue;
            }
            seen.push_back(index);
            const Voxel& other = voxels_[index];
            if (other.id == lamp.id) {
              continue;
            }
            if (occupant != nullptr && other.id == occupant->id) {
              continue;
            }
            if (SegmentHitsBox(from, cell, other.Bounds())) {
              blocked = true;
              break;
            }
          }
        }
      }
    }
    if (!blocked) {
      received = MaxLight(received, Decay(seed, distance));
    }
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
                                 Inflate(light_change_bounds_,
                                         kMaxLightReachCells)});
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
