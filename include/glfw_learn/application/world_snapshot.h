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
  std::vector<domain::LightCell> lights;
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

// Owner-only: copies voxels and drains the journal once.
WorldSnapshot CaptureWorldSnapshot(domain::World& world,
                                   std::uint64_t generation);

}  // namespace glfw_learn::application
