#pragma once

#include <atomic>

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
  void BeginCachedPass();
  void EndCachedPass();

 private:
  void ApplyLightingEpoch();

  domain::LightSampleCache cache_;
  bool prepared_full_snapshot_ = false;
  std::uint64_t prepared_generation_ = 0;
  std::atomic<bool> lighting_grid_{true};
  std::atomic<int> light_quality_{16};
  std::atomic<std::uint64_t> lighting_epoch_{1};
  std::uint64_t applied_lighting_epoch_ = 0;
};

}  // namespace glfw_learn::adapters
