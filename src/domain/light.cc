#include "glfw_learn/domain/world.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <vector>

#include "domain/light_math.h"

namespace glfw_learn::domain {

Aabb LightDirtyBounds(Aabb changed) {
  double sun_x = 0;
  double sun_y = 0;
  double sun_z = 0;
  SunDirection(sun_x, sun_y, sun_z);
  const Aabb lamp = InflateAabb(changed, kMaxLightReachCells);
  const Aabb shadow =
      ExtrudeAabb(changed, -sun_x, -sun_y, -sun_z, kSunRayMeters);
  return Union(lamp, shadow);
}

Aabb LightQueryBounds(Aabb sample_bounds) {
  double sun_x = 0;
  double sun_y = 0;
  double sun_z = 0;
  SunDirection(sun_x, sun_y, sun_z);
  sample_bounds = InflateAabb(sample_bounds, 1);
  const Aabb lamp = InflateAabb(sample_bounds, kMaxLightReachCells);
  const Aabb sun = ExtrudeAabb(sample_bounds, sun_x, sun_y, sun_z, kSunRayMeters);
  return Union(lamp, sun);
}

LightSampler::LightSampler(const std::vector<Voxel>& voxels)
    : voxels_(voxels), seen_(voxels.size(), 0) {
  for (std::size_t i = 0; i < voxels_.size(); ++i) {
    const Aabb box = voxels_[i].Bounds();
    const int min_x = LightFloorDiv(box.min.x, kOverlapCell);
    const int min_y = LightFloorDiv(box.min.y, kOverlapCell);
    const int min_z = LightFloorDiv(box.min.z, kOverlapCell);
    const int max_x = LightFloorDiv(box.max.x - 1, kOverlapCell);
    const int max_y = LightFloorDiv(box.max.y - 1, kOverlapCell);
    const int max_z = LightFloorDiv(box.max.z - 1, kOverlapCell);
    if (i == 0) {
      first_bucket_ = Vec3i{min_x, min_y, min_z};
      last_bucket_ = Vec3i{max_x, max_y, max_z};
    } else {
      first_bucket_ = Vec3i{std::min(first_bucket_.x, min_x),
                            std::min(first_bucket_.y, min_y),
                            std::min(first_bucket_.z, min_z)};
      last_bucket_ = Vec3i{std::max(last_bucket_.x, max_x),
                           std::max(last_bucket_.y, max_y),
                           std::max(last_bucket_.z, max_z)};
    }
    for (int z = min_z; z <= max_z; ++z) {
      for (int y = min_y; y <= max_y; ++y) {
        for (int x = min_x; x <= max_x; ++x) {
          buckets_[LightCellKey(x, y, z)].push_back(i);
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
      LightCellKey(LightFloorDiv(cell.x, kOverlapCell),
                   LightFloorDiv(cell.y, kOverlapCell),
                   LightFloorDiv(cell.z, kOverlapCell)));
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
  const std::uint64_t key = LightCellKey(cell.x, cell.y, cell.z);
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

  int hash_x = LightFloorDiv(from.x, kOverlapCell);
  int hash_y = LightFloorDiv(from.y, kOverlapCell);
  int hash_z = LightFloorDiv(from.z, kOverlapCell);
  const int end_x = LightFloorDiv(to.x, kOverlapCell);
  const int end_y = LightFloorDiv(to.y, kOverlapCell);
  const int end_z = LightFloorDiv(to.z, kOverlapCell);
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
    const auto bucket = buckets_.find(LightCellKey(x, y, z));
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

  const auto left_world = [](int hash, int step, int first, int last) {
    return (step >= 0 && hash > last) || (step <= 0 && hash < first);
  };
  const int max_steps = std::abs(end_x - hash_x) + std::abs(end_y - hash_y) +
                        std::abs(end_z - hash_z) + 3;
  for (int step = 0; step <= max_steps; ++step) {
    if (left_world(hash_x, step_x, first_bucket_.x, last_bucket_.x) ||
        left_world(hash_y, step_y, first_bucket_.y, last_bucket_.y) ||
        left_world(hash_z, step_z, first_bucket_.z, last_bucket_.z)) {
      return false;
    }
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

LightRgb CombineLightSources(const CellLightSources& sources) {
  LightRgb received = sources.seed;
  for (const LampSourceSample& lamp : sources.lamps) {
    if (lamp.seed_touch) {
      received = AddLight(received, lamp.contribution);
      continue;
    }
    if (!lamp.occluded) {
      received = AddLight(received, lamp.contribution);
    }
  }
  if (sources.sun_open) {
    received = AddLight(received, ColorLight(255, 255, 255, kSunIrradiance));
  }
  return received;
}

LightRgb LightSampler::ComputeLamp(Vec3i cell, VoxelId lamp_id, bool& occluded,
                                   bool& seed_touch) const {
  occluded = false;
  seed_touch = false;
  const Voxel* lamp = nullptr;
  for (const std::size_t lamp_index : lamps_) {
    if (voxels_[lamp_index].id == lamp_id) {
      lamp = &voxels_[lamp_index];
      break;
    }
  }
  if (lamp == nullptr) {
    return {};
  }
  const Voxel* occupant = OccupantAt(cell);
  const double intensity = LampStrength(lamp->emissive);
  if (intensity <= 0.0) {
    return {};
  }
  if (occupant != nullptr && occupant->id == lamp->id) {
    return {};
  }
  const Aabb lamp_box = lamp->Bounds();
  const int distance_cells = DistanceToBox(cell, lamp_box);
  const double distance_m =
      MetersFromCells(static_cast<double>(distance_cells));
  const double falloff = LampFalloff(distance_m, intensity);
  if (falloff <= 0.0) {
    if (distance_cells <= 0) {
      seed_touch = true;
      return SeedLight(lamp->emissive);
    }
    return {};
  }

  const Vec3i from = ClosestCell(lamp_box, cell);
  occluded = Occluded(from, cell, lamp->id, occupant == nullptr ? 0 : occupant->id);
  if (occluded) {
    return {};
  }
  return ColorLight(lamp->emissive.r, lamp->emissive.g, lamp->emissive.b,
                    falloff);
}

bool LightSampler::ComputeSunOpen(Vec3i cell) const {
  const Voxel* occupant = OccupantAt(cell);
  const Vec3i sun_end = SunRayEnd(cell);
  return !Occluded(cell, sun_end, occupant == nullptr ? 0 : occupant->id, 0);
}

CellLightSources LightSampler::ComputeSources(Vec3i cell) const {
  CellLightSources sources;
  const Voxel* occupant = OccupantAt(cell);
  if (occupant != nullptr) {
    sources.occupant = occupant->id;
    if (occupant->emissive.level > 0) {
      sources.seed = SeedLight(occupant->emissive);
    }
  }

  sources.lamps.reserve(lamps_.size());
  for (const std::size_t lamp_index : lamps_) {
    const Voxel& lamp = voxels_[lamp_index];
    LampSourceSample sample;
    sample.id = lamp.id;
    sample.contribution =
        ComputeLamp(cell, lamp.id, sample.occluded, sample.seed_touch);
    sources.lamps.push_back(sample);
  }

  sources.sun_open = ComputeSunOpen(cell);
  sources.combined = CombineLightSources(sources);
  return sources;
}

LightRgb LightSampler::Compute(Vec3i cell) const {
  return ComputeSources(cell).combined;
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
