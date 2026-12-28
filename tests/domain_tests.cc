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
  Expect(domain::IsPowerOfTwoSize(domain::kMaxVoxelSize),
         "max voxel size is accepted");
  Expect(!domain::IsPowerOfTwoSize(domain::kMaxVoxelSize * 2),
         "size above the max is rejected");
  Expect(domain::kMaxVoxelSize == 4096, "default max voxel size is 4096");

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

  domain::World mixed;
  mixed.AddVoxel(domain::Vec3i{0, 0, 0}, 4, {});
  mixed.AddVoxel(domain::Vec3i{4, 0, 0}, 2, {});
  const auto mixed_snapshot = mixed.All();
  const auto mixed_mesh =
      mesher.Build(application::SectionId{0, 0, 0}, mixed_snapshot);
  const auto mixed_quads = mixed_mesh.indices.size() / 6;

  domain::World isolated_big;
  isolated_big.AddVoxel(domain::Vec3i{0, 0, 0}, 4, {});
  domain::World isolated_small;
  isolated_small.AddVoxel(domain::Vec3i{4, 0, 0}, 2, {});
  const auto isolated_quads =
      mesher.Build(application::SectionId{0, 0, 0}, isolated_big.All())
          .indices.size() /
          6 +
      mesher.Build(application::SectionId{0, 0, 0}, isolated_small.All())
          .indices.size() /
          6;
  Expect(isolated_quads == 12, "isolated mixed-size voxels keep full faces");
  bool contact_face_visible = false;
  for (std::size_t i = 0; i + 5 < mixed_mesh.indices.size(); i += 6) {
    bool on_contact_patch = true;
    for (int corner = 0; corner < 6; ++corner) {
      const auto& vertex = mixed_mesh.vertices[mixed_mesh.indices[i + corner]];
      if (vertex.x != 4.0f || vertex.y < 0.0f || vertex.y > 2.0f ||
          vertex.z < 0.0f || vertex.z > 2.0f) {
        on_contact_patch = false;
        break;
      }
    }
    contact_face_visible = contact_face_visible || on_contact_patch;
  }
  Expect(!contact_face_visible,
         "mixed-size contact patch is not emitted");

  domain::World covered_side;
  covered_side.AddVoxel(domain::Vec3i{0, 0, 0}, 4, {});
  for (int z = 0; z < 4; z += 2) {
    for (int y = 0; y < 4; y += 2) {
      covered_side.AddVoxel(domain::Vec3i{4, y, z}, 2, {});
    }
  }
  const auto covered_quads =
      mesher.Build(application::SectionId{0, 0, 0}, covered_side.All())
          .indices.size() /
      6;
  Expect(covered_quads == 17,
         "fully covered mixed-size side hides the large face");

  domain::World oversized;
  Expect(!oversized
              .AddVoxel(domain::Vec3i{0, 0, 0}, domain::kMaxVoxelSize * 2, {})
              .has_value(),
         "voxel larger than the max grid size is rejected");
  Expect(oversized.AddVoxel(domain::Vec3i{0, 0, 0}, domain::kMaxVoxelSize, {})
             .has_value(),
         "voxel of the max grid size is created");
  Expect(!oversized.SetEditGrid(domain::kMaxVoxelSize * 2),
         "edit grid cannot exceed the max size");
  Expect(oversized.SetEditGrid(domain::kMaxVoxelSize),
         "edit grid can use the max size");

  domain::World sliding;
  const auto slider = sliding.AddVoxel(domain::Vec3i{0, 0, 0}, 4, {});
  Expect(slider.has_value(), "size-4 voxel is created for sliding");
  Expect(sliding.Push(*slider, domain::Vec3i{domain::kGridStep, 0, 0}),
         "voxel moves by one grid step");
  Expect(sliding.Find(*slider)->origin.x == domain::kGridStep,
         "moved voxel stays on the grid");
  Expect(!sliding.Push(*slider, domain::Vec3i{1, 0, 0}),
         "sub-grid step is rejected");
  Expect(!sliding.Push(
             *slider, domain::Vec3i{domain::kGridStep, domain::kGridStep, 0}),
         "diagonal step is rejected");

  domain::World pushing;
  const auto first = pushing.AddVoxel(domain::Vec3i{0, 0, 0}, 2, {});
  const auto second = pushing.AddVoxel(domain::Vec3i{2, 0, 0}, 2, {});
  const auto third = pushing.AddVoxel(domain::Vec3i{4, 0, 0}, 2, {});
  Expect(first && second && third, "push chain voxels are created");
  Expect(pushing.Push(*first, domain::Vec3i{domain::kGridStep, 0, 0}),
         "push moves a blocked chain");
  Expect(pushing.Find(*first)->origin.x == 2, "pusher advances one step");
  Expect(pushing.Find(*second)->origin.x == 4, "middle voxel is pushed");
  Expect(pushing.Find(*third)->origin.x == 6, "last voxel is pushed");
  Expect(pushing.Overlapping(pushing.Find(*first)->Bounds()).size() == 1,
         "pushed voxels do not overlap");

  domain::World falling;
  const auto floater = falling.AddVoxel(domain::Vec3i{0, 4, 0}, 2, {});
  Expect(floater.has_value(), "floating voxel is created");
  Expect(falling.StepGravity() == 1, "unsupported voxel falls one grid step");
  Expect(falling.Find(*floater)->origin.y == 2,
         "fallen voxel stays on the grid");
  falling.StepGravity();
  Expect(falling.Find(*floater)->origin.y == 0, "voxel falls onto the ground");
  Expect(falling.StepGravity() == 0, "grounded voxel does not fall through");
  Expect(!falling.Push(*floater, domain::Vec3i{0, -domain::kGridStep, 0}),
         "push into the ground is rejected");

  domain::World stacked;
  stacked.AddVoxel(domain::Vec3i{0, 0, 0}, 2, {});
  const auto top = stacked.AddVoxel(domain::Vec3i{0, 2, 0}, 2, {});
  Expect(stacked.StepGravity() == 0, "supported voxel does not fall");
  Expect(stacked.Find(*top)->origin.y == 2, "supported voxel keeps its height");

  if (failures != 0) {
    std::cerr << failures << " checks failed\n";
    return EXIT_FAILURE;
  }
  std::cout << "all checks passed\n";
  return EXIT_SUCCESS;
}
