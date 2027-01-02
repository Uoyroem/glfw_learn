#include <chrono>
#include <cmath>
#include <iostream>
#include <thread>
#include <utility>
#include <vector>

#include "glfw_learn/adapters/memory/memory_world_store.h"
#include "glfw_learn/application/physics_runtime.h"
#include "glfw_learn/domain/world.h"

namespace {

using namespace glfw_learn;

int failures = 0;

void Expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
  }
}

constexpr double kDt = 1.0 / 60.0;
constexpr double kTinyDt = 1.0e-6;

struct Pair {
  domain::World world;
  domain::VoxelId rear = 0;
  domain::VoxelId front = 0;

  explicit Pair(bool rear_first) {
    for (int i = 0; i < 40; ++i) {
      world.AddVoxel(domain::Vec3i{i * 32, 0, 0}, 1, {},
                     domain::VoxelTypeId::Ground);
    }
    const domain::Vec3i rear_at{0, 32, 0};
    const domain::Vec3i front_at{32, 32, 0};
    if (rear_first) {
      rear = world.AddVoxel(rear_at, 1, {}).value();
      front = world.AddVoxel(front_at, 1, {}).value();
    } else {
      front = world.AddVoxel(front_at, 1, {}).value();
      rear = world.AddVoxel(rear_at, 1, {}).value();
    }
  }

  // Sharp pushes over a tiny step set the speed and leave the place alone.
  void Kick(domain::VoxelId id, int times) {
    domain::PushIntent push;
    push.active = true;
    push.sharp = true;
    push.id = id;
    push.dir_x = 1.0;
    for (int i = 0; i < times; ++i) {
      world.StepPhysics(kTinyDt, push);
    }
  }

  double Speed(domain::VoxelId id) const { return world.BodyOf(id)->vx; }
  int X(domain::VoxelId id) const { return world.Find(id)->origin.x; }
};

void TestLeavingVoxelKeepsSpeed() {
  int rear_x[2] = {};
  int front_x[2] = {};
  for (const bool rear_first : {true, false}) {
    Pair pair(rear_first);
    pair.Kick(pair.rear, 1);
    pair.Kick(pair.front, 3);
    const double rear_before = pair.Speed(pair.rear);
    const double front_before = pair.Speed(pair.front);
    pair.world.StepPhysics(kDt);
    Expect(pair.Speed(pair.front) > 0.95 * front_before,
           "a slower voxel behind does not brake a leaving voxel");
    Expect(pair.Speed(pair.rear) <= rear_before,
           "a leaving voxel does not pull the slower voxel behind it");
    for (int i = 0; i < 300; ++i) {
      pair.world.StepPhysics(kDt);
    }
    rear_x[rear_first ? 1 : 0] = pair.X(pair.rear);
    front_x[rear_first ? 1 : 0] = pair.X(pair.front);
    Expect(pair.X(pair.rear) > 32, "the waiting voxel still moves on");
  }
  Expect(std::abs(rear_x[0] - rear_x[1]) <= 1 &&
             std::abs(front_x[0] - front_x[1]) <= 1,
         "a leaving pair stops at the same place for either id order");
}

void TestCatchingVoxelStillShares() {
  for (const bool rear_first : {true, false}) {
    Pair pair(rear_first);
    pair.Kick(pair.rear, 3);
    const double before = pair.Speed(pair.rear);
    pair.world.StepPhysics(kDt);
    Expect(std::fabs(pair.Speed(pair.rear) - pair.Speed(pair.front)) < 1.0e-6,
           "a voxel that catches another shares one speed with it");
    Expect(std::fabs(pair.Speed(pair.rear) - before * 0.5) < 0.05 * before,
           "equal masses share half the speed each");
  }
}

// The worker publishes while the frame reads. A frame must report a repaint
// exactly when its snapshot first shows the new color.
void TestPresentationFrameIsConsistent() {
  adapters::MemoryWorldStore store;
  const domain::VoxelId id =
      store.GetWorld()
          .AddVoxel(domain::Vec3i{0, 0, 0}, 1, {}, domain::VoxelTypeId::Ground)
          .value();
  application::PhysicsRuntime runtime(store);
  const auto color_of = [id](const application::WorldSnapshot& snapshot) {
    for (const domain::Voxel& voxel : snapshot.voxels) {
      if (voxel.id == id) {
        return static_cast<int>(
            voxel.faces[static_cast<int>(domain::FaceDir::Top)].r);
      }
    }
    return -1;
  };
  int shown = color_of(*runtime.TakePresentationFrame().snapshot);
  runtime.Start();

  int color = shown;
  int repaints = 0;
  int mismatches = 0;
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
  while (std::chrono::steady_clock::now() < deadline) {
    if (color == shown) {
      color = (color + 1) % 256;
      domain::FaceProps props;
      props.r = static_cast<std::uint8_t>(color);
      runtime.QueuePaint(id, domain::FaceDir::Top, props);
      runtime.Wake(0.0, true);
    }
    const application::PresentationFrame frame =
        runtime.TakePresentationFrame();
    const int now = color_of(*frame.snapshot);
    bool reported = false;
    for (const domain::WorldChange& change : frame.journal) {
      reported = reported || change.kind == domain::ChangeKind::FaceChanged;
    }
    if (reported != (now != shown)) {
      ++mismatches;
    }
    if (now != shown) {
      ++repaints;
    }
    shown = now;
  }
  runtime.Stop();
  Expect(repaints > 50, "the worker repaints while frames are taken");
  Expect(mismatches == 0, "the journal matches the snapshot taken with it");
}

void Settle(domain::World& world) {
  for (int i = 0; i < 10; ++i) {
    world.StepPhysics(kDt);
  }
}

void TestRestingPileIsCheap() {
  domain::World world;
  world.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {}, domain::VoxelTypeId::Ground);
  std::vector<domain::VoxelId> pieces{
      world.AddVoxel(domain::Vec3i{0, 32, 0}, 1, {}).value()};
  for (int depth = 0; depth < 5; ++depth) {
    std::vector<domain::VoxelId> next;
    for (const domain::VoxelId id : pieces) {
      const auto children = world.Split(id).value();
      next.insert(next.end(), children.begin(), children.end());
    }
    pieces = std::move(next);
  }
  Expect(pieces.size() == 32768, "a level-1 cube splits to the finest cells");
  Settle(world);
  // One step took over a second before bodies could rest, so the limit is far
  // from both that and the real cost.
  const auto started = std::chrono::steady_clock::now();
  for (int i = 0; i < 20; ++i) {
    world.StepPhysics(kDt);
  }
  const double ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - started)
                        .count();
  Expect(ms / 20.0 < 5.0, "a resting pile of 32768 voxels is cheap to step");
}

void TestRestingBodiesWake() {
  for (const bool remove_support : {true, false}) {
    domain::World world;
    for (int i = 0; i < 10; ++i) {
      world.AddVoxel(domain::Vec3i{i * 32, 0, 0}, 1, {},
                     domain::VoxelTypeId::Ground);
    }
    const auto add = [&world](int x, int y) {
      return world.AddVoxel(domain::Vec3i{x, y, 0}, 1, {}).value();
    };
    const domain::VoxelId bottom = add(0, 32);
    const domain::VoxelId middle = add(0, 64);
    const domain::VoxelId top = add(0, 96);
    const domain::VoxelId neighbor = add(64, 32);
    Settle(world);

    if (remove_support) {
      world.RemoveVoxel(bottom);
      for (int i = 0; i < 60; ++i) {
        world.StepPhysics(kDt);
      }
      Expect(world.Find(middle)->origin.y == 32 &&
                 world.Find(top)->origin.y == 64,
             "a resting stack falls when its support disappears");
      continue;
    }

    domain::PushIntent push;
    push.active = true;
    push.id = bottom;
    push.dir_x = 1.0;
    for (int i = 0; i < 20; ++i) {
      world.StepPhysics(kDt, push);
    }
    const int x = world.Find(bottom)->origin.x;
    Expect(x > 1, "a resting stack starts moving");
    Expect(world.Find(middle)->origin.x == x && world.Find(top)->origin.x == x,
           "a push at the bottom wakes the whole stack");
    Expect(world.Find(neighbor)->origin.x == 64, "the neighbor still rests");
    for (int i = 0; i < 40; ++i) {
      world.StepPhysics(kDt, push);
    }
    Expect(world.Find(neighbor)->origin.x > 64,
           "a shove wakes a resting voxel");
  }
}

void TestPushDoesNotPressVoxelBehind() {
  domain::World world;
  world.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {}, domain::VoxelTypeId::Ground);
  // Small enough for both to share one overlap cell.
  const domain::VoxelId behind =
      world.AddVoxel(domain::Vec3i{0, 32, 0}, 5, {}).value();
  const domain::VoxelId pushed =
      world.AddVoxel(domain::Vec3i{0, 32, 2}, 5, {}).value();
  // The wall keeps the pair together, and a heavy lifter could carry it.
  world.AddVoxel(domain::Vec3i{0, 32, 4}, 4, {}, domain::VoxelTypeId::Ground);
  world.SetMass(pushed, 100.0 * world.BodyOf(pushed)->mass);
  domain::PushIntent push;
  push.active = true;
  push.id = pushed;
  push.dir_y = 1.0;
  push.dir_z = 1.0;
  for (int i = 0; i < 20; ++i) {
    world.StepPhysics(kDt, push);
  }
  Expect(world.Find(pushed)->origin.y > 32, "the pushed voxel lifts");
  Expect(world.Find(behind)->origin.y == 32,
         "a voxel behind the push is not pressed and lifted");
}

}  // namespace

int main() {
  TestRestingPileIsCheap();
  TestRestingBodiesWake();
  TestPushDoesNotPressVoxelBehind();
  TestLeavingVoxelKeepsSpeed();
  TestCatchingVoxelStillShares();
  TestPresentationFrameIsConsistent();
  if (failures != 0) {
    std::cerr << failures << " regression check(s) failed\n";
    return 1;
  }
  return 0;
}
