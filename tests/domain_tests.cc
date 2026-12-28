#include <cstdlib>
#include <iostream>

#include "glfw_learn/adapters/mesh/naive_mesher.h"
#include "glfw_learn/adapters/sections/section_index.h"
#include "glfw_learn/application/usecases.h"
#include "glfw_learn/adapters/memory/memory_world_store.h"
#include "glfw_learn/domain/world.h"

namespace {

int failures = 0;

void Expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
  }
}

}  // namespace

int main() {
  using namespace glfw_learn;

  domain::World world;
  Expect(domain::IsPowerOfTwoSize(4), "size 4 is a power of two");
  Expect(!domain::IsPowerOfTwoSize(3), "size 3 is rejected");

  const auto big = world.AddVoxel(domain::Vec3i{0, 0, 0}, 4, {});
  Expect(big.has_value(), "aligned size-4 voxel is created");
  Expect(world.OccupantAt(domain::Vec3i{3, 3, 3}) != nullptr,
         "size-4 voxel occupies its volume");
  Expect(!world.AddVoxel(domain::Vec3i{2, 0, 0}, 2, {}).has_value(),
         "size-2 voxel cannot overlap a size-4 voxel");

  domain::World split_space;
  int placed = 0;
  for (int z = 0; z < 4; z += 2) {
    for (int y = 0; y < 4; y += 2) {
      for (int x = 0; x < 4; x += 2) {
        if (split_space.AddVoxel(domain::Vec3i{x, y, z}, 2, {})) {
          ++placed;
        }
      }
    }
  }
  Expect(placed == 8, "size-4 volume holds 8 voxels of size 2");

  domain::FaceProps red;
  red.r = 255;
  red.g = 0;
  Expect(world.SetFace(*big, domain::FaceDir::Top, red), "face paint succeeds");
  const auto changes = world.DrainChanges();
  Expect(changes.size() == 2, "create and face paint are journaled");

  adapters::SectionIndex sections;
  const auto dirty = sections.DirtySections(changes);
  Expect(!dirty.empty(), "changes mark at least one section dirty");

  adapters::MemoryWorldStore store;
  application::CreateDemoWorld(store).Execute();
  adapters::NaiveMesher mesher;
  const auto snapshot = store.GetWorld().Overlapping(
      sections.SnapshotBounds(application::SectionId{0, 0, 0}));
  const auto mesh = mesher.Build(application::SectionId{0, 0, 0}, snapshot);
  Expect(!mesh.vertices.empty(), "demo world produces a section mesh");
  Expect(mesh.indices.size() % 3 == 0, "mesh indices form triangles");

  if (failures != 0) {
    std::cerr << failures << " checks failed\n";
    return EXIT_FAILURE;
  }
  std::cout << "all checks passed\n";
  return EXIT_SUCCESS;
}
