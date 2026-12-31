#pragma once

#include <cstdint>
#include <vector>

#include "glfw_learn/domain/types.h"
#include "glfw_learn/domain/world.h"

namespace glfw_learn::application {

// Immutable picture of the world for picking and meshing. Bodies stay in the
// live World; the snapshot copies voxels and the drained journal only.
struct WorldSnapshot {
  std::uint64_t generation = 0;
  std::vector<domain::Voxel> voxels;
  std::vector<domain::WorldChange> changes;
};

inline std::vector<domain::Voxel> VoxelsOverlapping(
    const std::vector<domain::Voxel>& voxels, const domain::Aabb& box) {
  std::vector<domain::Voxel> found;
  for (const domain::Voxel& voxel : voxels) {
    if (domain::Overlaps(voxel.Bounds(), box)) {
      found.push_back(voxel);
    }
  }
  return found;
}

// Face culling needs the neighbor halo. Lighting also needs lamps in the
// cutoff and occluders along the sun ray.
inline std::vector<domain::Voxel> VoxelsForSectionMesh(
    const std::vector<domain::Voxel>& voxels,
    const domain::Aabb& snapshot_bounds) {
  return VoxelsOverlapping(
      voxels, domain::Union(snapshot_bounds,
                            domain::LightQueryBounds(snapshot_bounds)));
}

// Owner-only: copies voxels and drains the journal once.
WorldSnapshot CaptureWorldSnapshot(domain::World& world,
                                   std::uint64_t generation);

}  // namespace glfw_learn::application
