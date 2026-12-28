#pragma once

#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "glfw_learn/domain/types.h"

namespace glfw_learn::domain {

class World {
 public:
  std::optional<VoxelId> AddVoxel(Vec3i origin, int level, FaceProps fill);
  bool RemoveVoxel(VoxelId id);
  bool SetFace(VoxelId id, FaceDir face, FaceProps props);
  bool SetEditGrid(int size);
  bool Push(VoxelId id, Vec3i delta);
  int StepGravity();
  std::optional<std::vector<VoxelId>> Split(VoxelId id);
  std::optional<VoxelId> Merge(VoxelId id);
  int Impact(VoxelId id, int force);

  const Voxel* Find(VoxelId id) const;
  const Voxel* OccupantAt(Vec3i point) const;
  std::vector<Voxel> All() const;
  std::vector<Voxel> Overlapping(const Aabb& box) const;

  const EditGrid& Grid() const { return grid_; }
  std::vector<WorldChange> DrainChanges();

 private:
  bool OverlapsAny(const Aabb& box, VoxelId ignore = 0) const;
  const Voxel* FindExact(Vec3i origin, int size) const;
  VoxelId Insert(Voxel voxel);
  void IndexInsert(VoxelId id, const Aabb& box);
  void IndexErase(VoxelId id, const Aabb& box);
  void CollectOverlapping(const Aabb& box, std::vector<VoxelId>& ids) const;

  VoxelId next_id_ = 1;
  EditGrid grid_{};
  std::unordered_map<VoxelId, Voxel> voxels_;
  std::unordered_map<std::uint64_t, std::vector<VoxelId>> buckets_;
  std::vector<WorldChange> changes_;
};

}  // namespace glfw_learn::domain
