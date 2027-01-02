#include "glfw_learn/domain/light_cache.h"

#include <algorithm>
#include <atomic>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "domain/light_math.h"

namespace glfw_learn::domain {
namespace {

bool SameLightVoxel(const Voxel& a, const Voxel& b) {
  return a.id == b.id && a.origin.x == b.origin.x && a.origin.y == b.origin.y &&
         a.origin.z == b.origin.z && a.size == b.size &&
         SameEmissive(a.emissive, b.emissive);
}

bool SameLightList(const std::vector<Voxel>& a, const std::vector<Voxel>& b) {
  if (a.size() != b.size()) {
    return false;
  }
  // Snapshots of one world usually list voxels in the same order.
  if (std::equal(a.begin(), a.end(), b.begin(), SameLightVoxel)) {
    return true;
  }
  std::unordered_map<VoxelId, const Voxel*> right;
  right.reserve(b.size());
  for (const Voxel& voxel : b) {
    right.emplace(voxel.id, &voxel);
  }
  for (const Voxel& voxel : a) {
    const auto found = right.find(voxel.id);
    if (found == right.end() || !SameLightVoxel(voxel, *found->second)) {
      return false;
    }
  }
  return true;
}

// Plenty for a whole demo world many times over, and a bound on memory.
constexpr std::size_t kMaxTrackedBlocks = 1u << 18;
constexpr std::size_t kMinParallelItems = 2048;

int BlockOf(int cell) { return LightFloorDiv(cell, kOverlapCell); }

std::uint64_t BlockKey(Vec3i cell) {
  return LightCellKey(BlockOf(cell.x), BlockOf(cell.y), BlockOf(cell.z));
}

std::size_t SlotOf(Vec3i cell) {
  const auto inside = [](int value) {
    return static_cast<std::size_t>(value - BlockOf(value) * kOverlapCell);
  };
  return (inside(cell.z) * kOverlapCell + inside(cell.y)) * kOverlapCell +
         inside(cell.x);
}

template <typename Visit>
void ForEachBlock(const Aabb& box, Visit&& visit) {
  const int max_x = BlockOf(box.max.x - 1);
  const int max_y = BlockOf(box.max.y - 1);
  const int max_z = BlockOf(box.max.z - 1);
  for (int z = BlockOf(box.min.z); z <= max_z; ++z) {
    for (int y = BlockOf(box.min.y); y <= max_y; ++y) {
      for (int x = BlockOf(box.min.x); x <= max_x; ++x) {
        visit(LightCellKey(x, y, z));
      }
    }
  }
}

bool SameReceived(LightRgb a, LightRgb b) {
  return a.r == b.r && a.g == b.g && a.b == b.b;
}

}  // namespace

LightSampleCache::~LightSampleCache() { StopPool(); }

void LightSampleCache::StartPool() {
  std::lock_guard<std::mutex> lock(pool_mutex_);
  if (!pool_.empty()) {
    return;
  }
  pool_stop_ = false;
  const unsigned hardware = std::thread::hardware_concurrency();
  const unsigned workers = hardware > 1 ? hardware : 1;
  if (workers <= 1) {
    return;
  }
  for (unsigned i = 1; i < workers; ++i) {
    pool_.emplace_back([this] { PoolLoop(); });
  }
}

void LightSampleCache::StopPool() {
  {
    std::lock_guard<std::mutex> lock(pool_mutex_);
    if (pool_.empty()) {
      return;
    }
    pool_stop_ = true;
  }
  pool_cv_.notify_all();
  for (std::thread& worker : pool_) {
    if (worker.joinable()) {
      worker.join();
    }
  }
  pool_.clear();
  pool_stop_ = false;
}

void LightSampleCache::PoolLoop() {
  int seen = 0;
  for (;;) {
    std::function<void(std::size_t, std::size_t)> fn;
    {
      std::unique_lock<std::mutex> lock(pool_mutex_);
      pool_cv_.wait(lock,
                    [&] { return pool_stop_ || pool_generation_ != seen; });
      if (pool_stop_) {
        return;
      }
      seen = pool_generation_;
      fn = pool_fn_;
    }
    for (;;) {
      std::size_t begin = 0;
      std::size_t end = 0;
      {
        std::lock_guard<std::mutex> lock(pool_mutex_);
        if (pool_next_ >= pool_count_) {
          break;
        }
        begin = pool_next_;
        const std::size_t chunk = std::max<std::size_t>(
            1, pool_count_ / (pool_.size() * 8 + 8));
        pool_next_ = std::min(pool_count_, pool_next_ + chunk);
        end = pool_next_;
        ++pool_busy_;
      }
      fn(begin, end);
      std::lock_guard<std::mutex> lock(pool_mutex_);
      --pool_busy_;
      if (pool_busy_ == 0 && pool_next_ >= pool_count_) {
        pool_cv_.notify_all();
      }
    }
  }
}

void LightSampleCache::ParallelFor(
    std::size_t count, const std::function<void(std::size_t, std::size_t)>& fn) {
  if (count == 0) {
    return;
  }
  if (pool_.empty() || count < kMinParallelItems) {
    fn(0, count);
    return;
  }
  {
    std::lock_guard<std::mutex> lock(pool_mutex_);
    pool_fn_ = fn;
    pool_count_ = count;
    pool_next_ = 0;
    pool_busy_ = 0;
    ++pool_generation_;
  }
  pool_cv_.notify_all();
  for (;;) {
    std::size_t begin = 0;
    std::size_t end = 0;
    {
      std::lock_guard<std::mutex> lock(pool_mutex_);
      if (pool_next_ >= pool_count_) {
        break;
      }
      begin = pool_next_;
      const std::size_t chunk =
          std::max<std::size_t>(1, pool_count_ / (pool_.size() * 8 + 8));
      pool_next_ = std::min(pool_count_, pool_next_ + chunk);
      end = pool_next_;
      ++pool_busy_;
    }
    fn(begin, end);
    std::lock_guard<std::mutex> lock(pool_mutex_);
    --pool_busy_;
  }
  std::unique_lock<std::mutex> lock(pool_mutex_);
  pool_cv_.wait(lock,
                [&] { return pool_busy_ == 0 && pool_next_ >= pool_count_; });
}

bool LightSampleCache::Matches(const std::vector<Voxel>& voxels,
                               std::uint64_t generation) const {
  return primed_ && generation_ == generation && SameLightList(voxels_, voxels);
}

void LightSampleCache::RebuildSampler() {
  by_id_.clear();
  by_id_.reserve(voxels_.size());
  for (std::size_t i = 0; i < voxels_.size(); ++i) {
    by_id_[voxels_[i].id] = i;
  }
  sampler_ = std::make_unique<LightSampler>(voxels_);
}

const Voxel* LightSampleCache::FindVoxel(VoxelId id) const {
  const auto found = by_id_.find(id);
  if (found == by_id_.end()) {
    return nullptr;
  }
  return &voxels_[found->second];
}

const Voxel* LightSampleCache::FindLamp(VoxelId id) const {
  const Voxel* voxel = FindVoxel(id);
  if (voxel == nullptr || voxel->emissive.level <= 0) {
    return nullptr;
  }
  return voxel;
}

void LightSampleCache::IndexChangedVolumes() {
  changed_buckets_.clear();
  for (std::size_t i = 0; i < changed_volumes_.size(); ++i) {
    ForEachBlock(changed_volumes_[i], [this, i](std::uint64_t block) {
      changed_buckets_[block].push_back(i);
      block_changed_[block] = serial_;
    });
  }
}

LightSampleCache::CachedCell& LightSampleCache::InsertCell(std::uint64_t key,
                                                           CachedCell cached) {
  CachedCell& stored = cells_.emplace(key, std::move(cached)).first->second;
  Block& block = blocks_[BlockKey(stored.cell)];
  stored.member_index = static_cast<std::uint32_t>(block.members.size());
  block.members.push_back(&stored);
  block.slots[SlotOf(stored.cell)] = &stored;
  return stored;
}

LightSampleCache::CachedCell* LightSampleCache::FindCell(Vec3i cell) {
  const std::uint64_t key = BlockKey(cell);
  if (last_block_ == nullptr || last_block_key_ != key) {
    const auto found = blocks_.find(key);
    if (found == blocks_.end()) {
      return nullptr;
    }
    last_block_key_ = key;
    last_block_ = &found->second;
  }
  return last_block_->slots[SlotOf(cell)];
}

void LightSampleCache::EraseCell(std::uint64_t key) {
  const auto found = cells_.find(key);
  if (found == cells_.end()) {
    return;
  }
  const auto block = blocks_.find(BlockKey(found->second.cell));
  std::vector<CachedCell*>& members = block->second.members;
  const std::uint32_t index = found->second.member_index;
  members[index] = members.back();
  members[index]->member_index = index;
  members.pop_back();
  block->second.slots[SlotOf(found->second.cell)] = nullptr;
  if (members.empty()) {
    if (last_block_ == &block->second) {
      last_block_ = nullptr;
    }
    blocks_.erase(block);
  }
  cells_.erase(found);
}

bool LightSampleCache::BlockSegmentHitsChanged(Vec3i from, Vec3i to) const {
  // Rays of a block run beside the ray of its middle cell, at most half a
  // block away on each axis. One more cell covers rounding.
  constexpr int kSpread = kOverlapCell / 2 + 1;
  if (!SegmentHitsBox(from, to, InflateAabb(changed_union_, kSpread))) {
    return false;
  }
  if (changed_volumes_.size() > 32) {
    return true;
  }
  for (const Aabb& box : changed_volumes_) {
    if (SegmentHitsBox(from, to, InflateAabb(box, kSpread))) {
      return true;
    }
  }
  return false;
}

// Whether any check in Sync could touch a cell of this block. It may say yes
// when nothing changes, but never no when a cell does.
bool LightSampleCache::BlockReached(
    Vec3i block_min, const std::vector<const Voxel*>& changed_lamps,
    const std::vector<Voxel>& live_lamps) const {
  if (!has_changed_union_) {
    return false;
  }
  constexpr int kHalf = kOverlapCell / 2;
  const Aabb box{block_min,
                 Vec3i{block_min.x + kOverlapCell, block_min.y + kOverlapCell,
                       block_min.z + kOverlapCell}};
  if (Overlaps(box, changed_union_)) {
    return true;
  }
  const Vec3i middle{block_min.x + kHalf, block_min.y + kHalf,
                     block_min.z + kHalf};
  const auto lamp_reaches = [&middle](const Voxel& lamp) {
    return LampTouchesCell(middle, InflateAabb(lamp.Bounds(), kHalf + 1),
                           lamp.emissive);
  };
  for (const Voxel* lamp : changed_lamps) {
    if (lamp_reaches(*lamp)) {
      return true;
    }
  }
  if (BlockSegmentHitsChanged(middle, SunRayEnd(middle))) {
    return true;
  }
  for (const Voxel& lamp : live_lamps) {
    if (lamp_reaches(lamp) &&
        BlockSegmentHitsChanged(ClosestCell(lamp.Bounds(), middle), middle)) {
      return true;
    }
  }
  return false;
}

bool LightSampleCache::ChangedSince(const Aabb& box,
                                    std::uint64_t serial) const {
  if (serial < oldest_known_serial_) {
    return true;
  }
  bool changed = false;
  ForEachBlock(box, [&](std::uint64_t block) {
    if (!changed) {
      const auto found = block_changed_.find(block);
      changed = found != block_changed_.end() && found->second > serial;
    }
  });
  return changed;
}

bool LightSampleCache::CellInChangedVolume(Vec3i cell) const {
  if (!has_changed_union_ || !Contains(changed_union_, cell)) {
    return false;
  }
  const auto bucket = changed_buckets_.find(
      LightCellKey(LightFloorDiv(cell.x, kOverlapCell),
                   LightFloorDiv(cell.y, kOverlapCell),
                   LightFloorDiv(cell.z, kOverlapCell)));
  if (bucket == changed_buckets_.end()) {
    return false;
  }
  for (const std::size_t index : bucket->second) {
    if (Contains(changed_volumes_[index], cell)) {
      return true;
    }
  }
  return false;
}

bool LightSampleCache::SegmentHitsChanged(Vec3i from, Vec3i to) const {
  if (!has_changed_union_ || !SegmentHitsBox(from, to, changed_union_)) {
    return false;
  }
  if (changed_volumes_.size() == 1) {
    return true;
  }
  for (const Aabb& box : changed_volumes_) {
    if (SegmentHitsBox(from, to, box)) {
      return true;
    }
  }
  return false;
}

void LightSampleCache::FillCell(LightSampler& sampler, Vec3i cell,
                                CachedCell& cached) {
  cached.cell = cell;
  cached.sources = sampler.ComputeSources(cell);
  cached.filled = true;
  cached.drop = false;
}

void LightSampleCache::Recombine(CachedCell& cached) const {
  cached.sources.combined = CombineLightSources(cached.sources);
}

void LightSampleCache::RefreshLamp(LightSampler& sampler, Vec3i cell,
                                   CachedCell& cached, VoxelId lamp_id) {
  LampSourceSample* slot = nullptr;
  for (LampSourceSample& lamp : cached.sources.lamps) {
    if (lamp.id == lamp_id) {
      slot = &lamp;
      break;
    }
  }
  if (slot == nullptr) {
    LampSourceSample sample;
    sample.id = lamp_id;
    cached.sources.lamps.push_back(sample);
    slot = &cached.sources.lamps.back();
  }
  slot->contribution =
      sampler.ComputeLamp(cell, lamp_id, slot->occluded, slot->seed_touch);
}

void LightSampleCache::RefreshSun(LightSampler& sampler, Vec3i cell,
                                  CachedCell& cached) {
  cached.sources.sun_open = sampler.ComputeSunOpen(cell);
}

void LightSampleCache::AlignLamps(LightSampler& sampler, Vec3i cell,
                                  CachedCell& cached) {
  std::unordered_map<VoxelId, LampSourceSample> previous;
  previous.reserve(cached.sources.lamps.size());
  for (const LampSourceSample& lamp : cached.sources.lamps) {
    previous.emplace(lamp.id, lamp);
  }
  cached.sources.lamps.clear();
  for (const Voxel& voxel : voxels_) {
    if (voxel.emissive.level <= 0) {
      continue;
    }
    const auto found = previous.find(voxel.id);
    if (found != previous.end()) {
      cached.sources.lamps.push_back(found->second);
      continue;
    }
    LampSourceSample sample;
    sample.id = voxel.id;
    sample.contribution =
        sampler.ComputeLamp(cell, voxel.id, sample.occluded, sample.seed_touch);
    cached.sources.lamps.push_back(sample);
  }
}

void LightSampleCache::Sync(const std::vector<Voxel>& voxels,
                            std::uint64_t generation) {
  stats_ = {};
  if (Matches(voxels, generation)) {
    return;
  }

  std::unordered_map<VoxelId, Voxel> previous;
  previous.reserve(voxels_.size());
  for (const Voxel& voxel : voxels_) {
    previous.emplace(voxel.id, voxel);
  }

  changed_volumes_.clear();
  has_changed_union_ = false;
  std::unordered_set<VoxelId> changed_lamps;
  std::unordered_set<VoxelId> removed_lamps;
  std::unordered_set<VoxelId> created_lamps;
  std::unordered_map<VoxelId, Voxel> next;
  next.reserve(voxels.size());
  for (const Voxel& voxel : voxels) {
    next.emplace(voxel.id, voxel);
  }

  const bool first_fill = !primed_;
  if (!first_fill) {
    for (const auto& [id, old_voxel] : previous) {
      const auto found = next.find(id);
      if (found == next.end()) {
        changed_volumes_.push_back(old_voxel.Bounds());
        if (old_voxel.emissive.level > 0) {
          removed_lamps.insert(id);
          changed_lamps.insert(id);
        }
        continue;
      }
      const Voxel& now = found->second;
      const bool moved = old_voxel.origin.x != now.origin.x ||
                         old_voxel.origin.y != now.origin.y ||
                         old_voxel.origin.z != now.origin.z ||
                         old_voxel.size != now.size;
      const bool emissive_changed = !SameEmissive(old_voxel.emissive, now.emissive);
      if (moved) {
        changed_volumes_.push_back(Union(old_voxel.Bounds(), now.Bounds()));
      } else if (emissive_changed) {
        changed_volumes_.push_back(now.Bounds());
      }
      if ((moved || emissive_changed) &&
          (old_voxel.emissive.level > 0 || now.emissive.level > 0)) {
        changed_lamps.insert(id);
      }
    }
    for (const auto& [id, voxel] : next) {
      if (previous.find(id) == previous.end()) {
        changed_volumes_.push_back(voxel.Bounds());
        if (voxel.emissive.level > 0) {
          created_lamps.insert(id);
          changed_lamps.insert(id);
        }
      }
    }
  }

  if (!changed_volumes_.empty()) {
    changed_union_ = changed_volumes_.front();
    for (std::size_t i = 1; i < changed_volumes_.size(); ++i) {
      changed_union_ = Union(changed_union_, changed_volumes_[i]);
    }
    has_changed_union_ = true;
  }

  ++serial_;
  if (block_changed_.size() > kMaxTrackedBlocks) {
    block_changed_.clear();
    oldest_known_serial_ = serial_;
  }
  IndexChangedVolumes();

  voxels_ = voxels;
  generation_ = generation;
  primed_ = true;
  RebuildSampler();

  if (first_fill) {
    return;
  }

  const bool lamp_set_changed =
      !removed_lamps.empty() || !created_lamps.empty();
  std::vector<Voxel> live_lamps;
  live_lamps.reserve(8);
  for (const Voxel& voxel : voxels_) {
    if (voxel.emissive.level > 0) {
      live_lamps.push_back(voxel);
    }
  }

  std::vector<const Voxel*> moved_lamps;
  for (const VoxelId id : changed_lamps) {
    if (const auto old = previous.find(id); old != previous.end()) {
      moved_lamps.push_back(&old->second);
    }
    if (const Voxel* lamp = FindLamp(id)) {
      moved_lamps.push_back(lamp);
    }
  }

  std::vector<CachedCell*> items;
  for (const auto& [_, block] : blocks_) {
    const Vec3i cell = block.members.front()->cell;
    const Vec3i block_min{BlockOf(cell.x) * kOverlapCell,
                          BlockOf(cell.y) * kOverlapCell,
                          BlockOf(cell.z) * kOverlapCell};
    // A lamp that appears or goes away changes the lamp list of every cell.
    if (!lamp_set_changed &&
        !BlockReached(block_min, moved_lamps, live_lamps)) {
      stats_.kept += block.members.size();
      continue;
    }
    for (CachedCell* cached : block.members) {
      if (cached->filled) {
        cached->drop = false;
        items.push_back(cached);
      }
    }
  }

  // Names this voxel list for the per-thread samplers. A generation is not
  // enough: the caller may sync another list under the same number.
  static std::atomic<std::uint64_t> next_serial{1};
  const std::uint64_t serial = next_serial.fetch_add(1);
  const bool inline_run = pool_.empty() || items.size() < kMinParallelItems;
  std::mutex stats_mutex;
  ParallelFor(items.size(), [&](std::size_t begin, std::size_t end) {
    thread_local std::unique_ptr<LightSampler> local;
    thread_local std::uint64_t local_serial = 0;
    if (!inline_run && (!local || local_serial != serial)) {
      local = std::make_unique<LightSampler>(voxels_);
      local_serial = serial;
    }
    // A small batch runs on this thread and can use the sampler built above.
    LightSampler& sampler = inline_run ? *sampler_ : *local;
    std::vector<std::uint64_t> changed_blocks;
    LightCacheStats local_stats;
    for (std::size_t i = begin; i < end; ++i) {
      CachedCell& cached = *items[i];
      ++local_stats.walked;
      const Vec3i cell = cached.cell;
      if (CellInChangedVolume(cell)) {
        cached.drop = true;
        ++local_stats.dropped;
        continue;
      }

      bool dirty = false;
      if (lamp_set_changed) {
        cached.sources.lamps.erase(
            std::remove_if(
                cached.sources.lamps.begin(), cached.sources.lamps.end(),
                [&](const LampSourceSample& lamp) {
                  return removed_lamps.count(lamp.id) != 0;
                }),
            cached.sources.lamps.end());
        dirty = true;
      }

      for (const VoxelId lamp_id : changed_lamps) {
        const Voxel* old_lamp = nullptr;
        const auto old_found = previous.find(lamp_id);
        if (old_found != previous.end()) {
          old_lamp = &old_found->second;
        }
        const Voxel* new_lamp = FindLamp(lamp_id);
        const bool old_touch =
            old_lamp != nullptr && old_lamp->emissive.level > 0 &&
            LampTouchesCell(cell, old_lamp->Bounds(), old_lamp->emissive);
        const bool new_touch =
            new_lamp != nullptr &&
            LampTouchesCell(cell, new_lamp->Bounds(), new_lamp->emissive);
        if (old_touch || new_touch) {
          if (new_lamp != nullptr) {
            RefreshLamp(sampler, cell, cached, lamp_id);
          }
          dirty = true;
        }
      }

      for (const Voxel& live : live_lamps) {
        if (changed_lamps.count(live.id) != 0) {
          continue;
        }
        if (!LampTouchesCell(cell, live.Bounds(), live.emissive)) {
          continue;
        }
        const Vec3i from = ClosestCell(live.Bounds(), cell);
        if (SegmentHitsChanged(from, cell)) {
          RefreshLamp(sampler, cell, cached, live.id);
          dirty = true;
        }
      }

      if (SegmentHitsChanged(cell, SunRayEnd(cell))) {
        RefreshSun(sampler, cell, cached);
        dirty = true;
      }

      if (!dirty) {
        ++local_stats.kept;
        continue;
      }

      if (lamp_set_changed) {
        AlignLamps(sampler, cell, cached);
      }
      const LightRgb before = cached.sources.combined;
      Recombine(cached);
      if (!SameReceived(before, cached.sources.combined)) {
        const std::uint64_t block = BlockKey(cell);
        if (changed_blocks.empty() || changed_blocks.back() != block) {
          changed_blocks.push_back(block);
        }
      }
      ++local_stats.refreshed;
    }
    std::lock_guard<std::mutex> lock(stats_mutex);
    for (const std::uint64_t block : changed_blocks) {
      block_changed_[block] = serial_;
    }
    stats_.walked += local_stats.walked;
    stats_.dropped += local_stats.dropped;
    stats_.refreshed += local_stats.refreshed;
    stats_.kept += local_stats.kept;
  });

  for (CachedCell* cached : items) {
    if (!cached->drop) {
      continue;
    }
    if (cached->refs == 0) {
      EraseCell(cached->key);
    } else {
      cached->filled = false;
    }
  }
}

void LightSampleCache::SetReadOnly(bool read_only) { read_only_ = read_only; }

LightRgb LightSampleCache::At(Vec3i cell) {
  const std::uint64_t key = LightCellKey(cell.x, cell.y, cell.z);
  if (read_only_) {
    {
      std::shared_lock<std::shared_mutex> lock(miss_mutex_);
      const auto found = cells_.find(key);
      if (found != cells_.end() && found->second.filled) {
        return found->second.sources.combined;
      }
    }
    std::unique_lock<std::shared_mutex> lock(miss_mutex_);
    const auto found = cells_.find(key);
    if (found != cells_.end() && found->second.filled) {
      return found->second.sources.combined;
    }
    LightSampler local(voxels_);
    if (found != cells_.end()) {
      FillCell(local, cell, found->second);
      return found->second.sources.combined;
    }
    CachedCell cached;
    cached.key = key;
    FillCell(local, cell, cached);
    return InsertCell(key, std::move(cached)).sources.combined;
  }
  CachedCell* cached = FindCell(cell);
  if (cached == nullptr || !cached->filled) {
    if (!sampler_) {
      sampler_ = std::make_unique<LightSampler>(voxels_);
    }
    if (cached == nullptr) {
      CachedCell fresh;
      fresh.key = key;
      FillCell(*sampler_, cell, fresh);
      cached = &InsertCell(key, std::move(fresh));
    } else {
      FillCell(*sampler_, cell, *cached);
    }
  }
  if (in_pass_ && cached->pass != pass_) {
    cached->pass = pass_;
    ++cached->refs;
    pass_cells_.push_back(key);
  }
  return cached->sources.combined;
}

void LightSampleCache::BeginSamples() {
  ++pass_;
  pass_cells_.clear();
  in_pass_ = true;
}

std::vector<std::uint64_t> LightSampleCache::EndSamples() {
  in_pass_ = false;
  return std::vector<std::uint64_t>(pass_cells_.begin(), pass_cells_.end());
}

void LightSampleCache::Release(const std::vector<std::uint64_t>& keys) {
  for (const std::uint64_t key : keys) {
    const auto found = cells_.find(key);
    if (found != cells_.end() && found->second.refs > 0 &&
        --found->second.refs == 0) {
      EraseCell(key);
    }
  }
}

bool LightSampleCache::TryGet(Vec3i cell, LightRgb& light) const {
  const auto found = cells_.find(LightCellKey(cell.x, cell.y, cell.z));
  if (found == cells_.end() || !found->second.filled) {
    return false;
  }
  light = found->second.sources.combined;
  return true;
}

void LightSampleCache::Clear() {
  cells_.clear();
  blocks_.clear();
  last_block_ = nullptr;
  block_changed_.clear();
  ++serial_;
  oldest_known_serial_ = serial_;
  pass_cells_.clear();
  in_pass_ = false;
  voxels_.clear();
  by_id_.clear();
  sampler_.reset();
  changed_volumes_.clear();
  changed_union_ = {};
  has_changed_union_ = false;
  generation_ = 0;
  primed_ = false;
  stats_ = {};
}

void LightSampleCache::CollectCells(std::vector<Vec3i>& cells) const {
  cells.clear();
  cells.reserve(cells_.size());
  for (const auto& [_, cached] : cells_) {
    if (cached.filled) {
      cells.push_back(cached.cell);
    }
  }
}

}  // namespace glfw_learn::domain
