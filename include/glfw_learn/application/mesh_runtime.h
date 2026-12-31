#pragma once

#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <queue>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "glfw_learn/application/ports.h"
#include "glfw_learn/application/world_snapshot.h"

namespace glfw_learn::application {

struct MeshResult {
  SectionId id{};
  std::uint64_t generation = 0;
  std::uint64_t epoch = 0;
  SectionMesh mesh;
};

// Builds section meshes from immutable snapshots. GPU upload stays on the
// caller thread.
class MeshRuntime {
 public:
  MeshRuntime(ISectionIndex& sections, IMesher& mesher);
  ~MeshRuntime();

  MeshRuntime(const MeshRuntime&) = delete;
  MeshRuntime& operator=(const MeshRuntime&) = delete;

  void Start();
  void Stop();
  bool HasLiveThread() const;

  void Submit(std::shared_ptr<const WorldSnapshot> snapshot, SectionId id,
              std::uint64_t generation, std::uint64_t epoch = 0);
  std::vector<MeshResult> DrainReady();
  bool Busy(SectionId id) const;

 private:
  struct Job {
    std::shared_ptr<const WorldSnapshot> snapshot;
    SectionId id{};
    std::uint64_t generation = 0;
    std::uint64_t epoch = 0;
  };

  void WorkerLoop();
  MeshResult Build(const Job& job);
  bool TakeOldestJob(Job& job);

  ISectionIndex& sections_;
  IMesher& mesher_;
  std::queue<Job> jobs_;
  std::unordered_map<SectionId, Job, SectionIdHash> follow_up_;
  std::unordered_set<SectionId, SectionIdHash> in_flight_;
  std::vector<MeshResult> ready_;

  mutable std::mutex mutex_;
  std::condition_variable cv_;
  std::thread worker_;
  bool started_ = false;
  bool stop_ = false;
};

}  // namespace glfw_learn::application
