#include "glfw_learn/application/mesh_runtime.h"

#include <algorithm>
#include <utility>

namespace glfw_learn::application {

MeshRuntime::MeshRuntime(ISectionIndex& sections, IMesher& mesher)
    : sections_(sections), mesher_(mesher) {}

MeshRuntime::~MeshRuntime() { Stop(); }

void MeshRuntime::Start() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (started_) {
    return;
  }
  stop_ = false;
  started_ = true;
  mesher_.StartSamplePool();
  worker_ = std::thread([this] { WorkerLoop(); });
}

void MeshRuntime::Stop() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!started_ && !worker_.joinable()) {
      return;
    }
    stop_ = true;
  }
  cv_.notify_all();
  if (worker_.joinable()) {
    worker_.join();
  }
  mesher_.StopSamplePool();
  std::lock_guard<std::mutex> lock(mutex_);
  started_ = false;
  stop_ = false;
  jobs_ = {};
  follow_up_.clear();
  in_flight_.clear();
}

bool MeshRuntime::HasLiveThread() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return worker_.joinable();
}

void MeshRuntime::Submit(std::shared_ptr<const WorldSnapshot> snapshot,
                         SectionId id, std::uint64_t generation,
                         std::uint64_t epoch) {
  if (!snapshot) {
    return;
  }
  Job job;
  job.snapshot = std::move(snapshot);
  job.id = id;
  job.generation = generation;
  job.epoch = epoch;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (in_flight_.count(id) != 0) {
      follow_up_[id] = std::move(job);
      return;
    }
    in_flight_.insert(id);
    jobs_.push(std::move(job));
  }
  cv_.notify_one();
}

std::vector<MeshResult> MeshRuntime::DrainReady() {
  std::lock_guard<std::mutex> lock(mutex_);
  std::vector<MeshResult> ready = std::move(ready_);
  ready_.clear();
  return ready;
}

bool MeshRuntime::Busy(SectionId id) const {
  std::lock_guard<std::mutex> lock(mutex_);
  return in_flight_.count(id) != 0;
}

MeshResult MeshRuntime::Build(const Job& job) {
  MeshResult result;
  result.id = job.id;
  result.generation = job.generation;
  result.epoch = job.epoch;
  mesher_.PrepareSnapshot(job.snapshot->voxels, job.generation);
  const std::vector<domain::Voxel> section_voxels = VoxelsForSectionMesh(
      job.snapshot->voxels, sections_.SnapshotBounds(job.id));
  result.mesh = mesher_.Build(job.id, section_voxels, job.generation);
  return result;
}

bool MeshRuntime::TakeOldestJob(Job& job) {
  if (jobs_.empty()) {
    return false;
  }
  std::uint64_t oldest = jobs_.front().generation;
  std::queue<Job> scan = jobs_;
  while (!scan.empty()) {
    oldest = std::min(oldest, scan.front().generation);
    scan.pop();
  }
  std::queue<Job> kept;
  bool taken = false;
  while (!jobs_.empty()) {
    Job next = std::move(jobs_.front());
    jobs_.pop();
    if (!taken && next.generation == oldest) {
      job = std::move(next);
      taken = true;
      continue;
    }
    kept.push(std::move(next));
  }
  jobs_ = std::move(kept);
  return taken;
}

void MeshRuntime::WorkerLoop() {
  for (;;) {
    Job job;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      cv_.wait(lock, [this] { return stop_ || !jobs_.empty(); });
      if (stop_) {
        return;
      }
      if (!TakeOldestJob(job)) {
        continue;
      }
    }

    MeshResult result = Build(job);

    std::lock_guard<std::mutex> lock(mutex_);
    ready_.push_back(std::move(result));
    const auto follow = follow_up_.find(job.id);
    if (follow != follow_up_.end()) {
      jobs_.push(std::move(follow->second));
      follow_up_.erase(follow);
    } else {
      in_flight_.erase(job.id);
    }
  }
}

}  // namespace glfw_learn::application
