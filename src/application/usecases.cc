#include "glfw_learn/application/usecases.h"

namespace glfw_learn::application {

void CreateDemoWorld::Execute() {
  domain::World& world = store_.GetWorld();
  for (int i = 0; i < 10; ++i) {
    for (int j = 0; j < 10; ++j) {
      domain::FaceProps fill;
      fill.r = static_cast<std::uint8_t>((i * 17 + j * 9) % 40);
      fill.g = static_cast<std::uint8_t>(170 + (i * 13 + j * 7) % 80);
      fill.b = static_cast<std::uint8_t>((i * 5 + j * 11) % 30);
      world.AddVoxel(domain::Vec3i{i * 2, 0, j * 2}, 2, fill);
    }
  }

  domain::FaceProps big;
  big.r = 40;
  big.g = 120;
  big.b = 220;
  world.AddVoxel(domain::Vec3i{20, 0, 0}, 4, big);

  domain::FaceProps cap;
  cap.r = 220;
  cap.g = 180;
  cap.b = 40;
  world.AddVoxel(domain::Vec3i{20, 4, 0}, 2, cap);
  world.AddVoxel(domain::Vec3i{22, 4, 0}, 2, cap);

  domain::FaceProps crate;
  crate.r = 210;
  crate.g = 90;
  crate.b = 40;
  world.AddVoxel(domain::Vec3i{8, 2, 8}, 2, crate);
  world.AddVoxel(domain::Vec3i{12, 2, 10}, 2, crate);
  world.AddVoxel(domain::Vec3i{12, 4, 10}, 2, crate);
}

bool PaintVoxelFace::Execute(domain::VoxelId id, domain::FaceDir face,
                             domain::FaceProps props) {
  return store_.GetWorld().SetFace(id, face, props);
}

bool PushVoxel::Execute(domain::VoxelId id, domain::Vec3i delta) {
  return store_.GetWorld().Push(id, delta);
}

int StepVoxelPhysics::Execute() { return store_.GetWorld().StepGravity(); }

void SyncPresentation::Execute() {
  const std::vector<domain::WorldChange> changes = store_.DrainChanges();
  if (changes.empty()) {
    return;
  }

  const std::vector<SectionId> dirty = sections_.DirtySections(changes);
  for (const SectionId id : dirty) {
    const std::vector<domain::Voxel> snapshot =
        store_.GetWorld().Overlapping(sections_.SnapshotBounds(id));
    gpu_.Upload(id, mesher_.Build(id, snapshot));
  }
}

}  // namespace glfw_learn::application
