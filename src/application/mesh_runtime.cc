#include "glfw_learn/application/mesh_runtime.h"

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
                         SectionId id, std::uint64_t generation) {
  if (!snapshot) {
    return;
  }
  Job job;
  job.snapshot = std::move(snapshot);
  job.id = id;
  job.generation = generation;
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

MeshResult MeshRuntime::Build(const Job& job) const {
  MeshResult result;
  result.id = job.id;
  result.generation = job.generation;
  const std::vector<domain::Voxel> section_voxels =
      VoxelsOverlapping(job.snapshot->voxels, sections_.SnapshotBounds(job.id));
  result.mesh = mesher_.Build(job.id, section_voxels, job.snapshot->lights);
  return result;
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
      job = std::move(jobs_.front());
      jobs_.pop();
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
