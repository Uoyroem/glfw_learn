#include "glfw_learn/application/world_snapshot.h"

namespace glfw_learn::application {

WorldSnapshot CaptureWorldSnapshot(domain::World& world,
                                   std::uint64_t generation) {
  world.RebuildLight();
  WorldSnapshot snapshot;
  snapshot.generation = generation;
  snapshot.voxels = world.All();
  snapshot.lights = world.LightCells();
  snapshot.changes = world.DrainChanges();
  return snapshot;
}

}  // namespace glfw_learn::application
