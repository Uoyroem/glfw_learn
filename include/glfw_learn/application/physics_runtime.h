#pragma once

#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

#include "glfw_learn/application/fixed_step.h"
#include "glfw_learn/application/ports.h"
#include "glfw_learn/application/world_snapshot.h"
#include "glfw_learn/domain/types.h"

namespace glfw_learn::application {

enum class WorldCommandKind { Paint, Split, Merge, Impact, SharpPush };

struct WorldCommand {
  WorldCommandKind kind = WorldCommandKind::Paint;
  domain::VoxelId id = 0;
  domain::FaceDir face = domain::FaceDir::Top;
  domain::FaceProps props{};
  int force = 0;
  domain::PushIntent sharp{};
};

// A snapshot and every change up to it, taken together. The journal never
// holds a change that the snapshot does not show.
struct PresentationFrame {
  std::shared_ptr<const WorldSnapshot> snapshot;
  std::vector<domain::WorldChange> journal;
};

// Owns the live World after Start. The frame thread only queues commands,
// overwrites the hold mailbox, wakes the worker, and reads the last snapshot.
class PhysicsRuntime {
 public:
  explicit PhysicsRuntime(IWorldStore& store);
  ~PhysicsRuntime();

  PhysicsRuntime(const PhysicsRuntime&) = delete;
  PhysicsRuntime& operator=(const PhysicsRuntime&) = delete;

  void Start();
  void Stop();
  bool HasLiveThread() const;

  void QueuePaint(domain::VoxelId id, domain::FaceDir face,
                  domain::FaceProps props);
  void QueueSplit(domain::VoxelId id);
  void QueueMerge(domain::VoxelId id);
  void QueueImpact(domain::VoxelId id, int force);
  void QueueSharp(domain::PushIntent intent);
  void SetHoldIntent(domain::PushIntent intent);

  // Frame-woken tick. can_draw == false drops pending time and skips steps.
  void Wake(double frame_dt, bool can_draw);

  // Same-thread tick for tests before Start.
  void RunTick(double frame_dt, bool can_draw);

  std::shared_ptr<const WorldSnapshot> LatestSnapshot() const;
  PresentationFrame TakePresentationFrame();
  std::uint64_t StepsRun() const;

 private:
  void PublishLocked();
  void Tick(double frame_dt, bool can_draw, std::queue<WorldCommand> commands,
            domain::PushIntent hold);
  void WorkerLoop();
  void ApplyCommands(std::queue<WorldCommand>& commands);

  IWorldStore& store_;
  FixedStepAccumulator accumulator_;
  std::queue<WorldCommand> commands_;
  domain::PushIntent hold_intent_{};
  std::queue<domain::PushIntent> pending_sharps_;
  std::shared_ptr<const WorldSnapshot> published_;
  std::vector<domain::WorldChange> presentation_journal_;
  std::uint64_t generation_ = 0;
  std::uint64_t steps_run_ = 0;

  mutable std::mutex mutex_;
  std::condition_variable cv_;
  std::thread worker_;
  bool started_ = false;
  bool stop_ = false;
  bool wake_ = false;
  bool can_draw_ = true;
  double pending_dt_ = 0.0;
};

}  // namespace glfw_learn::application
