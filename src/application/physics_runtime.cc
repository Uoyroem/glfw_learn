#include "glfw_learn/application/physics_runtime.h"

#include <utility>

namespace glfw_learn::application {

PhysicsRuntime::PhysicsRuntime(IWorldStore& store) : store_(store) {
  std::lock_guard<std::mutex> lock(mutex_);
  PublishLocked();
}

PhysicsRuntime::~PhysicsRuntime() { Stop(); }

void PhysicsRuntime::PublishLocked() {
  ++generation_;
  auto snapshot = std::make_shared<WorldSnapshot>(
      CaptureWorldSnapshot(store_.GetWorld(), generation_));
  presentation_journal_.insert(presentation_journal_.end(),
                               snapshot->changes.begin(),
                               snapshot->changes.end());
  published_ = std::move(snapshot);
}

void PhysicsRuntime::ApplyCommands(std::queue<WorldCommand>& commands) {
  domain::World& world = store_.GetWorld();
  while (!commands.empty()) {
    const WorldCommand command = commands.front();
    commands.pop();
    switch (command.kind) {
      case WorldCommandKind::Paint:
        world.SetFace(command.id, command.face, command.props);
        break;
      case WorldCommandKind::Split:
        world.Split(command.id);
        break;
      case WorldCommandKind::Merge:
        world.Merge(command.id);
        break;
      case WorldCommandKind::Impact:
        world.Impact(command.id, command.force);
        break;
      case WorldCommandKind::SharpPush: {
        domain::PushIntent sharp = command.sharp;
        sharp.active = true;
        sharp.sharp = true;
        pending_sharps_.push(sharp);
        break;
      }
    }
  }
}

void PhysicsRuntime::Tick(double frame_dt, bool can_draw,
                          std::queue<WorldCommand> commands,
                          domain::PushIntent hold) {
  if (!can_draw) {
    accumulator_.Reset();
    return;
  }

  ApplyCommands(commands);
  const int steps = accumulator_.Consume(frame_dt);
  domain::World& world = store_.GetWorld();
  for (int step = 0; step < steps; ++step) {
    domain::PushIntent intent = hold;
    if (!pending_sharps_.empty()) {
      intent = pending_sharps_.front();
      pending_sharps_.pop();
    }
    world.StepPhysics(kPhysicsStepSeconds, intent);
  }

  std::lock_guard<std::mutex> lock(mutex_);
  steps_run_ += static_cast<std::uint64_t>(steps);
  PublishLocked();
}

void PhysicsRuntime::Start() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (started_) {
    return;
  }
  stop_ = false;
  wake_ = false;
  started_ = true;
  worker_ = std::thread([this] { WorkerLoop(); });
}

void PhysicsRuntime::Stop() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!started_ && !worker_.joinable()) {
      return;
    }
    stop_ = true;
    wake_ = true;
  }
  cv_.notify_all();
  if (worker_.joinable()) {
    worker_.join();
  }
  std::lock_guard<std::mutex> lock(mutex_);
  started_ = false;
  stop_ = false;
  wake_ = false;
  pending_dt_ = 0.0;
}

bool PhysicsRuntime::HasLiveThread() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return worker_.joinable();
}

void PhysicsRuntime::QueuePaint(domain::VoxelId id, domain::FaceDir face,
                                domain::FaceProps props) {
  WorldCommand command;
  command.kind = WorldCommandKind::Paint;
  command.id = id;
  command.face = face;
  command.props = props;
  std::lock_guard<std::mutex> lock(mutex_);
  commands_.push(command);
}

void PhysicsRuntime::QueueSplit(domain::VoxelId id) {
  WorldCommand command;
  command.kind = WorldCommandKind::Split;
  command.id = id;
  std::lock_guard<std::mutex> lock(mutex_);
  commands_.push(command);
}

void PhysicsRuntime::QueueMerge(domain::VoxelId id) {
  WorldCommand command;
  command.kind = WorldCommandKind::Merge;
  command.id = id;
  std::lock_guard<std::mutex> lock(mutex_);
  commands_.push(command);
}

void PhysicsRuntime::QueueImpact(domain::VoxelId id, int force) {
  WorldCommand command;
  command.kind = WorldCommandKind::Impact;
  command.id = id;
  command.force = force;
  std::lock_guard<std::mutex> lock(mutex_);
  commands_.push(command);
}

void PhysicsRuntime::QueueSharp(domain::PushIntent intent) {
  WorldCommand command;
  command.kind = WorldCommandKind::SharpPush;
  command.id = intent.id;
  command.sharp = intent;
  std::lock_guard<std::mutex> lock(mutex_);
  commands_.push(command);
}

void PhysicsRuntime::SetHoldIntent(domain::PushIntent intent) {
  std::lock_guard<std::mutex> lock(mutex_);
  hold_intent_ = intent;
}

void PhysicsRuntime::Wake(double frame_dt, bool can_draw) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    can_draw_ = can_draw;
    if (!can_draw) {
      pending_dt_ = 0.0;
    } else if (frame_dt > 0.0) {
      pending_dt_ += frame_dt;
    }
    wake_ = true;
  }
  cv_.notify_one();
}

void PhysicsRuntime::RunTick(double frame_dt, bool can_draw) {
  std::queue<WorldCommand> commands;
  domain::PushIntent hold;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (started_) {
      return;
    }
    if (can_draw) {
      commands.swap(commands_);
      hold = hold_intent_;
    }
  }
  Tick(frame_dt, can_draw, std::move(commands), hold);
}

std::shared_ptr<const WorldSnapshot> PhysicsRuntime::LatestSnapshot() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return published_;
}

PresentationFrame PhysicsRuntime::TakePresentationFrame() {
  std::lock_guard<std::mutex> lock(mutex_);
  PresentationFrame frame;
  frame.snapshot = published_;
  frame.journal = std::move(presentation_journal_);
  presentation_journal_.clear();
  return frame;
}

std::uint64_t PhysicsRuntime::StepsRun() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return steps_run_;
}

void PhysicsRuntime::WorkerLoop() {
  for (;;) {
    std::queue<WorldCommand> commands;
    domain::PushIntent hold;
    double frame_dt = 0.0;
    bool can_draw = true;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      cv_.wait(lock, [this] { return stop_ || wake_; });
      if (stop_) {
        return;
      }
      wake_ = false;
      frame_dt = pending_dt_;
      pending_dt_ = 0.0;
      can_draw = can_draw_;
      if (can_draw) {
        commands.swap(commands_);
        hold = hold_intent_;
      }
    }
    Tick(frame_dt, can_draw, std::move(commands), hold);
  }
}

}  // namespace glfw_learn::application
