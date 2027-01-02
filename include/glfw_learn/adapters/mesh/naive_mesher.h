#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "glfw_learn/application/ports.h"
#include "glfw_learn/domain/light_cache.h"

namespace glfw_learn::adapters {

class NaiveMesher final : public application::IMesher {
 public:
  void PrepareSnapshot(const std::vector<domain::Voxel>& voxels,
                       std::uint64_t generation) override;
  void StartSamplePool() override;
  void StopSamplePool() override;
  void SetCacheReadOnly(bool read_only) override;
  void SetLighting(bool lighting_grid, int quality) override;
  application::SectionMesh Build(
      application::SectionId id, const std::vector<domain::Voxel>& snapshot,
      std::uint64_t generation = 0) override;

  domain::LightSampleCache& Cache() { return cache_; }
  const domain::LightSampleCache& Cache() const { return cache_; }

 private:
  // One lit face as it was last built, and the light cells it retains.
  struct FaceMesh {
    std::vector<application::MeshVertex> vertices;
    std::vector<std::uint64_t> cells;
  };
  struct VoxelMesh {
    domain::Voxel voxel;
    std::uint64_t serial = 0;
    std::uint64_t build = 0;
    std::array<FaceMesh, domain::kFaceCount> faces;
  };
  using SectionFaces = std::unordered_map<domain::VoxelId, VoxelMesh>;

  void ApplyLightingEpoch();
  application::SectionMesh BuildLit(application::SectionId id,
                                    const std::vector<domain::Voxel>& snapshot,
                                    int quality);

  std::unordered_map<application::SectionId, SectionFaces,
                     application::SectionIdHash>
      sections_;
  std::uint64_t build_ = 0;
  domain::LightSampleCache cache_;
  bool prepared_full_snapshot_ = false;
  std::uint64_t prepared_generation_ = 0;
  std::atomic<bool> lighting_grid_{true};
  std::atomic<int> light_quality_{16};
  std::atomic<std::uint64_t> lighting_epoch_{1};
  std::uint64_t applied_lighting_epoch_ = 0;
};

}  // namespace glfw_learn::adapters
