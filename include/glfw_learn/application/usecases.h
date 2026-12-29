#pragma once

#include "glfw_learn/application/ports.h"
#include "glfw_learn/application/world_snapshot.h"

namespace glfw_learn::application {

class CreateDemoWorld {
 public:
  explicit CreateDemoWorld(IWorldStore& store) : store_(store) {}
  void Execute();

 private:
  IWorldStore& store_;
};

class PaintVoxelFace {
 public:
  explicit PaintVoxelFace(IWorldStore& store) : store_(store) {}
  bool Execute(domain::VoxelId id, domain::FaceDir face,
               domain::FaceProps props);

 private:
  IWorldStore& store_;
};

class PushVoxel {
 public:
  explicit PushVoxel(IWorldStore& store) : store_(store) {}
  bool Execute(domain::VoxelId id, domain::Vec3i delta);

 private:
  IWorldStore& store_;
};

class SplitVoxel {
 public:
  explicit SplitVoxel(IWorldStore& store) : store_(store) {}
  std::optional<std::vector<domain::VoxelId>> Execute(domain::VoxelId id);

 private:
  IWorldStore& store_;
};

class MergeVoxel {
 public:
  explicit MergeVoxel(IWorldStore& store) : store_(store) {}
  std::optional<domain::VoxelId> Execute(domain::VoxelId id);

 private:
  IWorldStore& store_;
};

class ImpactVoxel {
 public:
  explicit ImpactVoxel(IWorldStore& store) : store_(store) {}
  int Execute(domain::VoxelId id, int force);

 private:
  IWorldStore& store_;
};

class StepVoxelPhysics {
 public:
  explicit StepVoxelPhysics(IWorldStore& store) : store_(store) {}
  int Execute(double dt, domain::PushIntent push = {});

 private:
  IWorldStore& store_;
};

class SyncPresentation {
 public:
  SyncPresentation(ISectionIndex& sections, IMesher& mesher, IGpuCache& gpu)
      : sections_(sections), mesher_(mesher), gpu_(gpu) {}

  void Execute(const WorldSnapshot& snapshot);

 private:
  ISectionIndex& sections_;
  IMesher& mesher_;
  IGpuCache& gpu_;
};

}  // namespace glfw_learn::application
