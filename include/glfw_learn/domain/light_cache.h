#pragma once

#include <array>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "glfw_learn/domain/world.h"

namespace glfw_learn::domain {

struct LightCacheStats {
  // Cells checked one by one. Cells of a skipped block count only as kept.
  std::size_t walked = 0;
  std::size_t dropped = 0;
  std::size_t refreshed = 0;
  std::size_t filled = 0;
  std::size_t kept = 0;
};

LightRgb CombineLightSources(const CellLightSources& sources);

// Session-lived source-split light samples. Sync invalidates from an occupancy
// diff of the last voxel list against the job snapshot. LightUpdated and
// FaceChanged are not inputs.
class LightSampleCache {
 public:
  LightSampleCache() = default;
  ~LightSampleCache();
  LightSampleCache(const LightSampleCache&) = delete;
  LightSampleCache& operator=(const LightSampleCache&) = delete;

  void StartPool();
  void StopPool();

  void Sync(const std::vector<Voxel>& voxels, std::uint64_t generation);
  void Clear();
  LightRgb At(Vec3i cell);
  void SetReadOnly(bool read_only);

  // Cells read by At between these two calls are retained for the caller, which
  // gets their keys and must Release them once it no longer shows them. A cell
  // nobody retains any more is evicted, so the cache follows the current world.
  void BeginSamples();
  std::vector<std::uint64_t> EndSamples();
  void Release(const std::vector<std::uint64_t>& keys);

  // Counts syncs. ChangedSince tells whether occupancy, or the light of a
  // retained cell, may have changed inside the box after that sync.
  std::uint64_t Serial() const { return serial_; }
  bool ChangedSince(const Aabb& box, std::uint64_t serial) const;
  bool ReadOnly() const { return read_only_; }

  std::uint64_t Generation() const { return generation_; }
  bool Empty() const { return cells_.empty(); }
  std::size_t Size() const { return cells_.size(); }
  const LightCacheStats& LastStats() const { return stats_; }
  const std::vector<Voxel>& Voxels() const { return voxels_; }
  bool Matches(const std::vector<Voxel>& voxels, std::uint64_t generation) const;

  bool TryGet(Vec3i cell, LightRgb& light) const;
  void CollectCells(std::vector<Vec3i>& cells) const;

 private:
  struct CachedCell {
    std::uint64_t key = 0;
    Vec3i cell{};
    CellLightSources sources;
    std::uint64_t pass = 0;
    std::uint32_t refs = 0;
    std::uint32_t member_index = 0;
    // False after the place changed while someone still retains the cell. The
    // next read computes it again.
    bool filled = false;
    bool drop = false;
  };

  void RebuildSampler();
  void IndexChangedVolumes();
  CachedCell* FindCell(Vec3i cell);
  CachedCell& InsertCell(std::uint64_t key, CachedCell cached);
  void EraseCell(std::uint64_t key);
  bool BlockReached(Vec3i block_min,
                    const std::vector<const Voxel*>& changed_lamps,
                    const std::vector<Voxel>& live_lamps) const;
  bool BlockSegmentHitsChanged(Vec3i from, Vec3i to) const;
  void FillCell(LightSampler& sampler, Vec3i cell, CachedCell& cached);
  void RefreshLamp(LightSampler& sampler, Vec3i cell, CachedCell& cached,
                   VoxelId lamp_id);
  void RefreshSun(LightSampler& sampler, Vec3i cell, CachedCell& cached);
  void AlignLamps(LightSampler& sampler, Vec3i cell, CachedCell& cached);
  void Recombine(CachedCell& cached) const;
  bool CellInChangedVolume(Vec3i cell) const;
  bool SegmentHitsChanged(Vec3i from, Vec3i to) const;
  const Voxel* FindVoxel(VoxelId id) const;
  const Voxel* FindLamp(VoxelId id) const;
  void ParallelFor(std::size_t count,
                   const std::function<void(std::size_t, std::size_t)>& fn);
  void PoolLoop();

  std::vector<Voxel> voxels_;
  std::unordered_map<VoxelId, std::size_t> by_id_;
  std::unique_ptr<LightSampler> sampler_;
  std::unordered_map<std::uint64_t, CachedCell> cells_;
  // Cached cells of one overlap cell. Sync skips a whole block that no change
  // can reach. Faces read neighboring cells in a row, so a read finds most of
  // them through the slots of the last block.
  struct Block {
    std::vector<CachedCell*> members;
    std::array<CachedCell*, kOverlapCell * kOverlapCell * kOverlapCell>
        slots{};
  };
  std::unordered_map<std::uint64_t, Block> blocks_;
  std::uint64_t last_block_key_ = 0;
  Block* last_block_ = nullptr;
  // Last sync that changed something in the block. Anything older than
  // oldest_known_serial_ counts as changed.
  std::unordered_map<std::uint64_t, std::uint64_t> block_changed_;
  std::uint64_t serial_ = 0;
  std::uint64_t oldest_known_serial_ = 0;
  std::vector<std::uint64_t> pass_cells_;
  std::uint64_t pass_ = 0;
  bool in_pass_ = false;
  std::vector<Aabb> changed_volumes_;
  // Changed volumes by overlap cell, so a cached cell checks only those near.
  std::unordered_map<std::uint64_t, std::vector<std::size_t>> changed_buckets_;
  Aabb changed_union_{};
  bool has_changed_union_ = false;
  std::uint64_t generation_ = 0;
  bool primed_ = false;
  bool read_only_ = false;
  mutable std::shared_mutex miss_mutex_;
  LightCacheStats stats_{};

  std::mutex pool_mutex_;
  std::condition_variable pool_cv_;
  std::vector<std::thread> pool_;
  std::function<void(std::size_t, std::size_t)> pool_fn_;
  std::size_t pool_count_ = 0;
  std::size_t pool_next_ = 0;
  std::size_t pool_busy_ = 0;
  bool pool_stop_ = false;
  int pool_generation_ = 0;
};

}  // namespace glfw_learn::domain
