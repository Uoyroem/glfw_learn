#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "glfw_learn/application/mesh_runtime.h"
#include "glfw_learn/application/ports.h"
#include "glfw_learn/application/world_snapshot.h"

namespace glfw_learn::application {

inline constexpr int kMaxUploadsPerFrame = 4;

class PresentationRuntime {
 public:
  PresentationRuntime(ISectionIndex& sections, IMesher& mesher, IGpuCache& gpu);

  void Bootstrap(const WorldSnapshot& snapshot,
                 const std::function<void()>& pump = {});
  void InvalidateMeshes(const WorldSnapshot& snapshot);
  void Merge(const std::vector<domain::WorldChange>& journal,
             std::uint64_t generation,
             const std::vector<domain::Voxel>* voxels = nullptr);
  void Dispatch(MeshRuntime& mesh,
                const std::shared_ptr<const WorldSnapshot>& snapshot);
  void Collect(MeshRuntime& mesh);
  int UploadReady(int limit);

  bool Dirty(SectionId id) const;
  std::size_t DirtyCount() const;
  std::uint64_t TargetGeneration(SectionId id) const;
  void AcceptReady(SectionId id, std::uint64_t generation, SectionMesh mesh,
                   std::uint64_t epoch = 0);

 private:
  struct SectionState {
    std::uint64_t target_generation = 0;
    std::uint64_t ready_generation = 0;
    std::uint64_t gpu_generation = 0;
    std::uint64_t target_epoch = 0;
    std::uint64_t ready_epoch = 0;
    std::uint64_t gpu_epoch = 0;
    bool mesh_pending = false;
    bool mesh_ready = false;
    bool structural = false;
    SectionMesh ready_mesh;
    SectionMesh gpu_mesh;
  };

  std::vector<SectionId> OrderedDirty() const;
  void MarkDirty(SectionId id, std::uint64_t generation, bool structural);
  bool NeedsRebuild(SectionId id,
                    const std::vector<domain::Voxel>* voxels) const;

  ISectionIndex& sections_;
  IMesher& mesher_;
  IGpuCache& gpu_;
  std::unordered_map<SectionId, SectionState, SectionIdHash> states_;
  std::unordered_set<SectionId, SectionIdHash> dirty_;
  std::uint64_t last_merged_generation_ = 0;
  std::uint64_t mesh_epoch_ = 0;
};

}  // namespace glfw_learn::application
