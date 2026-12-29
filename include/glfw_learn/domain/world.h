#pragma once

#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

#include "glfw_learn/domain/types.h"

namespace glfw_learn::domain {

class World {
 public:
  World();
  ~World();
  World(const World&) = delete;
  World& operator=(const World&) = delete;

  std::optional<VoxelId> AddVoxel(Vec3i origin, int level, FaceProps fill,
                                  VoxelTypeId type = VoxelTypeId::Plain,
                                  Emissive emissive = {});
  bool RemoveVoxel(VoxelId id);
  bool SetFace(VoxelId id, FaceDir face, FaceProps props);
  bool SetEmissive(VoxelId id, Emissive emissive);
  void RebuildLight();
  LightRgb LightAt(Vec3i cell) const;
  std::vector<LightCell> LightCells() const;
  bool SetEditGrid(int size);
  bool SetMass(VoxelId id, double mass);
  bool SetFriction(VoxelId id, double friction);
  bool Push(VoxelId id, Vec3i delta);
  int StepPhysics(double dt, PushIntent push = {});
  std::optional<std::vector<VoxelId>> Split(VoxelId id);
  std::optional<VoxelId> Merge(VoxelId id);
  int Impact(VoxelId id, int force);

  const Voxel* Find(VoxelId id) const;
  const Voxel* OccupantAt(Vec3i point) const;
  std::optional<BodyState> BodyOf(VoxelId id) const;
  std::vector<Voxel> All() const;
  std::vector<Voxel> Overlapping(const Aabb& box) const;

  const EditGrid& Grid() const { return grid_; }
  std::vector<WorldChange> DrainChanges();

 private:
  struct Impl;

  bool OverlapsAny(const Aabb& box, VoxelId ignore = 0) const;
  const Voxel* FindExact(Vec3i origin, int size) const;
  VoxelId Insert(Voxel voxel);
  void BindBody(VoxelId id, VoxelTypeId type, int extent);
  void UnbindBody(VoxelId id);
  bool IsStatic(VoxelId id) const;
  bool IsSplittable(VoxelId id) const;
  bool PushChain(VoxelId id, Vec3i delta, std::vector<VoxelId>& moved);
  void IndexInsert(VoxelId id, const Aabb& box);
  void IndexErase(VoxelId id, const Aabb& box);
  void CollectOverlapping(const Aabb& box, std::vector<VoxelId>& ids) const;

  VoxelId next_id_ = 1;
  EditGrid grid_{};
  std::unordered_map<VoxelId, Voxel> voxels_;
  std::unordered_map<std::uint64_t, std::vector<VoxelId>> buckets_;
  std::vector<WorldChange> changes_;
  std::unordered_map<std::uint64_t, LightRgb> lights_;
  Aabb light_bounds_{};
  bool light_dirty_ = true;
  std::unique_ptr<Impl> impl_;
};

}  // namespace glfw_learn::domain
