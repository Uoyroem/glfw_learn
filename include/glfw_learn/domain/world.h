#pragma once

#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

#include "glfw_learn/domain/types.h"

namespace glfw_learn::domain {

struct LampSourceSample {
  VoxelId id = 0;
  bool occluded = false;
  bool seed_touch = false;
  LightRgb contribution{};
};

struct CellLightSources {
  VoxelId occupant = 0;
  LightRgb seed{};
  bool sun_open = false;
  std::vector<LampSourceSample> lamps;
  LightRgb combined{};
};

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

  // Bounds sit next to the id so an overlap query does not look up every
  // voxel of a crowded cell.
  struct BucketEntry {
    VoxelId id = 0;
    Aabb bounds{};
  };

  bool OverlapsAny(const Aabb& box, VoxelId ignore = 0) const;
  const Voxel* FindExact(Vec3i origin, int size) const;
  VoxelId Insert(Voxel voxel);
  void BindBody(VoxelId id, VoxelTypeId type, int extent);
  void UnbindBody(VoxelId id);
  bool IsStatic(VoxelId id) const;
  bool IsSplittable(VoxelId id) const;
  bool GatherPushChain(VoxelId id, Vec3i delta, std::vector<VoxelId>& group) const;
  bool ShiftOccupancy(const std::vector<VoxelId>& group, Vec3i delta);
  bool PushChain(VoxelId id, Vec3i delta, std::vector<VoxelId>& moved);
  void IndexInsert(VoxelId id, const Aabb& box);
  void IndexErase(VoxelId id, const Aabb& box);
  // Ids that really overlap the box, sorted and without repeats.
  void CollectOverlapping(const Aabb& box, std::vector<VoxelId>& ids) const;
  void WakeBody(VoxelId id);
  // Wakes bodies that rest on, or rested on, a volume that changed.
  void WakeRiders(const Aabb& before, const Aabb& after);
  void NoteLightChange(Aabb bounds);
  int ApplyImpactEnergy(VoxelId id, double energy, int depth_left);

  VoxelId next_id_ = 1;
  EditGrid grid_{};
  std::unordered_map<VoxelId, Voxel> voxels_;
  std::unordered_map<std::uint64_t, std::vector<BucketEntry>> buckets_;
  std::vector<WorldChange> changes_;
  Aabb light_change_bounds_{};
  bool light_dirty_ = false;
  bool light_change_any_ = false;
  std::unique_ptr<Impl> impl_;
};

// Samples received light at one grid cell from lamps and the sun.
// The field is not stored per cell: lamps fall with 1/r^2 in meters, the sun
// is directional with constant irradiance, and a solid voxel on the shared
// occlusion ray blocks that source.
class LightSampler {
 public:
  explicit LightSampler(const std::vector<Voxel>& voxels);

  LightRgb At(Vec3i cell) const;
  CellLightSources ComputeSources(Vec3i cell) const;
  LightRgb ComputeLamp(Vec3i cell, VoxelId lamp_id, bool& occluded,
                       bool& seed_touch) const;
  bool ComputeSunOpen(Vec3i cell) const;
  const Voxel* OccupantAt(Vec3i cell) const;

 private:
  bool Occluded(Vec3i from, Vec3i to, VoxelId ignore_a, VoxelId ignore_b) const;
  LightRgb Compute(Vec3i cell) const;

  std::vector<Voxel> voxels_;
  std::unordered_map<std::uint64_t, std::vector<std::size_t>> buckets_;
  std::vector<std::size_t> lamps_;
  // Overlap cells that hold any voxel, inclusive. A ray that has left them can
  // not hit anything more.
  Vec3i first_bucket_{};
  Vec3i last_bucket_{};
  mutable std::unordered_map<std::uint64_t, LightRgb> cache_;
  mutable std::vector<std::uint32_t> seen_;
  mutable std::uint32_t seen_tick_ = 1;
};

LightRgb SampleLight(const std::vector<Voxel>& voxels, Vec3i cell);

// Bounds a world change can affect: lamp cutoff around the change, plus the
// sun-shadow extrusion opposite the sun for `kSunRayMeters`.
Aabb LightDirtyBounds(Aabb changed);

// Voxels a sample in `sample_bounds` can see: lamp cutoff, plus the sun ray
// toward the sun for `kSunRayMeters`.
Aabb LightQueryBounds(Aabb sample_bounds);

}  // namespace glfw_learn::domain
