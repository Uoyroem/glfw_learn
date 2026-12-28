#pragma once

#include "glfw_learn/application/ports.h"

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
  bool Execute(domain::VoxelId id, domain::FaceDir face, domain::FaceProps props);

 private:
  IWorldStore& store_;
};

class SyncPresentation {
 public:
  SyncPresentation(IWorldStore& store, ISectionIndex& sections, IMesher& mesher,
                   IGpuCache& gpu)
      : store_(store), sections_(sections), mesher_(mesher), gpu_(gpu) {}

  void Execute();

 private:
  IWorldStore& store_;
  ISectionIndex& sections_;
  IMesher& mesher_;
  IGpuCache& gpu_;
};

}  // namespace glfw_learn::application
