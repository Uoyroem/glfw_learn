#include "glfw_learn/application/usecases.h"

#include <cstdint>

namespace glfw_learn::application {
namespace {

int Cell(double meters) { return domain::CellsFromMetersRounded(meters); }

}  // namespace

void CreateDemoWorld::Execute() {
  domain::World& world = store_.GetWorld();
  const int tile = domain::VoxelExtent(domain::SizeCodeFromLevel(1));
  for (int i = 0; i < 10; ++i) {
    for (int j = 0; j < 10; ++j) {
      domain::FaceProps fill;
      fill.r = static_cast<std::uint8_t>((i * 17 + j * 9) % 40);
      fill.g = static_cast<std::uint8_t>(170 + (i * 13 + j * 7) % 80);
      fill.b = static_cast<std::uint8_t>((i * 5 + j * 11) % 30);
      world.AddVoxel(domain::Vec3i{i * tile, 0, j * tile}, 1, fill,
                     domain::VoxelTypeId::Ground);
    }
  }

  domain::FaceProps big;
  big.r = 40;
  big.g = 120;
  big.b = 220;
  world.AddVoxel(domain::Vec3i{Cell(5.0), 0, 0}, 1, big,
                 domain::VoxelTypeId::Plain);
  world.AddVoxel(domain::Vec3i{Cell(5.0), Cell(1.0), 0}, 1, big,
                 domain::VoxelTypeId::Plain,
                 domain::Emissive{255, 255, 240, 15});

  domain::FaceProps cap;
  cap.r = 220;
  cap.g = 180;
  cap.b = 40;
  world.AddVoxel(domain::Vec3i{Cell(5.0), Cell(0.5), 0}, 1, cap,
                 domain::VoxelTypeId::Plain);

  domain::FaceProps crate;
  crate.r = 210;
  crate.g = 90;
  crate.b = 40;
  world.AddVoxel(domain::Vec3i{Cell(2.0), Cell(0.5), Cell(2.0)}, 1, crate,
                 domain::VoxelTypeId::Crate,
                 domain::Emissive{255, 120, 40, 10});
  world.AddVoxel(domain::Vec3i{Cell(3.0), Cell(0.5), Cell(2.5)}, 1, crate,
                 domain::VoxelTypeId::Crate);
  world.AddVoxel(domain::Vec3i{Cell(3.0), Cell(1.0), Cell(2.5)}, 1, crate,
                 domain::VoxelTypeId::Crate);
  domain::FaceProps tiny;
  tiny.r = 80;
  tiny.g = 220;
  tiny.b = 255;
  world.AddVoxel(domain::Vec3i{Cell(4.5), Cell(0.5), Cell(0.5)}, 5, tiny,
                 domain::VoxelTypeId::Plain,
                 domain::Emissive{80, 255, 255, 12});
}

bool PaintVoxelFace::Execute(domain::VoxelId id, domain::FaceDir face,
                             domain::FaceProps props) {
  return store_.GetWorld().SetFace(id, face, props);
}

bool PushVoxel::Execute(domain::VoxelId id, domain::Vec3i delta) {
  return store_.GetWorld().Push(id, delta);
}

std::optional<std::vector<domain::VoxelId>> SplitVoxel::Execute(
    domain::VoxelId id) {
  return store_.GetWorld().Split(id);
}

std::optional<domain::VoxelId> MergeVoxel::Execute(domain::VoxelId id) {
  return store_.GetWorld().Merge(id);
}

int ImpactVoxel::Execute(domain::VoxelId id, int force) {
  return store_.GetWorld().Impact(id, force);
}

int StepVoxelPhysics::Execute(double dt, domain::PushIntent push) {
  return store_.GetWorld().StepPhysics(dt, push);
}

}  // namespace glfw_learn::application
