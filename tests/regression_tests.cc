#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <thread>
#include <utility>
#include <vector>

#include "glfw_learn/adapters/memory/memory_world_store.h"
#include "glfw_learn/adapters/mesh/naive_mesher.h"
#include "glfw_learn/application/physics_runtime.h"
#include "glfw_learn/domain/light_cache.h"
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

std::vector<domain::VoxelId> SplitToFinest(domain::World& world,
                                           domain::VoxelId id) {
  std::vector<domain::VoxelId> pieces{id};
  while (domain::LevelFromSize(world.Find(pieces.front())->size) <
         domain::kMaxVoxelLevel) {
    std::vector<domain::VoxelId> next;
    for (const domain::VoxelId piece : pieces) {
      const auto children = world.Split(piece).value();
      next.insert(next.end(), children.begin(), children.end());
    }
    pieces = std::move(next);
  }
  return pieces;
}

template <typename Work>
double ElapsedMs(Work&& work) {
  const auto started = std::chrono::steady_clock::now();
  work();
  return std::chrono::duration<double, std::milli>(
             std::chrono::steady_clock::now() - started)
      .count();
}

void TestRestingPileIsCheap() {
  domain::World world;
  world.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {}, domain::VoxelTypeId::Ground);
  const std::vector<domain::VoxelId> pieces = SplitToFinest(
      world, world.AddVoxel(domain::Vec3i{0, 32, 0}, 1, {}).value());
  Expect(pieces.size() == 32768, "a level-1 cube splits to the finest cells");
  Settle(world);
  // One step took over a second before bodies could rest, so the limit is far
  // from both that and the real cost.
  const double ms = ElapsedMs([&world] {
    for (int i = 0; i < 20; ++i) {
      world.StepPhysics(kDt);
    }
  });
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

bool SameMesh(const application::SectionMesh& a,
              const application::SectionMesh& b) {
  const auto same_vertex = [](const application::MeshVertex& left,
                              const application::MeshVertex& right) {
    return left.x == right.x && left.y == right.y && left.z == right.z &&
           left.r == right.r && left.g == right.g && left.b == right.b;
  };
  return a.indices == b.indices &&
         std::equal(a.vertices.begin(), a.vertices.end(), b.vertices.begin(),
                    b.vertices.end(), same_vertex);
}

void TestFinestPileMeshesFast() {
  domain::World world;
  world.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {}, domain::VoxelTypeId::Ground);
  SplitToFinest(world,
                world.AddVoxel(domain::Vec3i{0, 32, 0}, 1, {}).value());
  const std::vector<domain::Voxel> voxels = world.All();
  adapters::NaiveMesher mesher;
  mesher.SetLighting(false, 16);
  application::SectionMesh mesh;
  // Took over four seconds while every face walked its whole hash cell.
  const double ms = ElapsedMs(
      [&] { mesh = mesher.Build(application::SectionId{0, 0, 0}, voxels, 1); });
  Expect(ms < 1500.0, "a cube split to the finest cells meshes quickly");
  // Five open sides of the pile, and five of the ground tile under it. The
  // ground bottom is the sixth open side.
  Expect(mesh.indices.size() / 6 == 5 * 32 * 32 + 5,
         "only the outer faces of the pile are drawn");
}

void TestLightSyncIsCheapAfterBigChange() {
  domain::World world;
  const domain::VoxelId cube =
      world.AddVoxel(domain::Vec3i{0, 32, 0}, 1, {}).value();
  domain::LightSampleCache cache;
  cache.Sync(world.All(), 1);
  for (int x = 0; x < 300; ++x) {
    for (int z = 0; z < 300; ++z) {
      cache.At(domain::Vec3i{x + 64, 32, z + 64});
    }
  }
  SplitToFinest(world, cube);
  const std::vector<domain::Voxel> voxels = world.All();
  // Took seconds while every cached cell checked every changed voxel.
  const double ms = ElapsedMs([&] { cache.Sync(voxels, 2); });
  Expect(ms < 700.0, "light sync does not check every cell against each change");
  Expect(cache.Size() == 300 * 300, "cells away from the change stay cached");
}

void TestLightCacheForgetsOldPlaces() {
  domain::World world;
  for (int i = 0; i < 10; ++i) {
    for (int j = 0; j < 2; ++j) {
      world.AddVoxel(domain::Vec3i{i * 32, 0, j * 32}, 1, {},
                     domain::VoxelTypeId::Ground);
    }
  }
  const domain::VoxelId crate =
      world
          .AddVoxel(domain::Vec3i{192, 32, 0}, 1, {}, domain::VoxelTypeId::Crate,
                    domain::Emissive{255, 120, 40, 10})
          .value();
  const application::SectionId sections[] = {{0, 0, 0}, {1, 0, 0}};
  adapters::NaiveMesher warm;
  std::uint64_t generation = 0;
  const auto build = [&](adapters::NaiveMesher& mesher,
                         application::SectionId id) {
    mesher.PrepareSnapshot(world.All(), generation);
    return mesher.Build(id, world.All(), generation);
  };
  ++generation;
  for (const application::SectionId id : sections) {
    build(warm, id);
  }
  // Out and back over the section border.
  for (int i = 0; i < 160; ++i) {
    world.Push(crate, domain::Vec3i{i < 80 ? 1 : -1, 0, 0});
    ++generation;
    for (const application::SectionId id : sections) {
      build(warm, id);
    }
  }
  adapters::NaiveMesher cold;
  for (const application::SectionId id : sections) {
    Expect(SameMesh(build(warm, id), build(cold, id)),
           "a long-used cache builds the same mesh as a new one");
  }
  Expect(warm.Cache().Size() == cold.Cache().Size(),
         "the light cache does not keep places a voxel has left");

  const std::size_t before = warm.Cache().Size();
  build(warm, sections[0]);
  Expect(warm.Cache().Size() == before,
         "rebuilding one section keeps the samples of another");
}

void TestLightSyncWithRepeatedGeneration() {
  domain::World first;
  first.AddVoxel(domain::Vec3i{32, 0, 0}, 2, {});
  domain::World second;
  second.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  for (int z = 0; z < 32; z += 16) {
    for (int y = 0; y < 32; y += 16) {
      second.AddVoxel(domain::Vec3i{32, y, z}, 2, {});
    }
  }
  adapters::NaiveMesher warm;
  for (const domain::World* world : {&first, &second, &first, &second}) {
    adapters::NaiveMesher cold;
    const application::SectionId id{0, 0, 0};
    Expect(SameMesh(warm.Build(id, world->All()), cold.Build(id, world->All())),
           "a new voxel list under the same generation updates the light");
  }
}

// Reused faces must be exactly what a new mesher would build.
void TestReusedFacesMatchColdMesh() {
  domain::World world;
  for (int i = 0; i < 10; ++i) {
    for (int j = 0; j < 2; ++j) {
      world.AddVoxel(domain::Vec3i{i * 32, 0, j * 32}, 1, {},
                     domain::VoxelTypeId::Ground);
    }
  }
  const auto add = [&world](domain::Vec3i at, int level,
                            domain::Emissive emissive = {}) {
    return world
        .AddVoxel(at, level, {}, domain::VoxelTypeId::Crate, emissive)
        .value();
  };
  const domain::VoxelId crate = add({192, 32, 0}, 1);
  const domain::VoxelId lamp =
      add({64, 32, 0}, 2, domain::Emissive{255, 120, 40, 10});
  const domain::VoxelId tile = world.OccupantAt(domain::Vec3i{160, 0, 0})->id;

  const application::SectionId left{0, 0, 0};
  const application::SectionId right{1, 0, 0};
  adapters::NaiveMesher warm;
  int quality = 16;
  std::uint64_t generation = 0;
  const auto build = [&](adapters::NaiveMesher& mesher,
                         application::SectionId id) {
    mesher.SetLighting(true, quality);
    mesher.PrepareSnapshot(world.All(), generation);
    return mesher.Build(id, world.All(), generation);
  };
  const auto check = [&](application::SectionId id, const char* message) {
    adapters::NaiveMesher cold;
    Expect(SameMesh(build(warm, id), build(cold, id)), message);
  };
  const auto check_both = [&](const char* message) {
    ++generation;
    check(left, message);
    check(right, message);
  };

  check_both("the first build matches a cold mesh");
  check_both("an unchanged world matches a cold mesh");
  world.Push(crate, domain::Vec3i{1, 0, 0});
  check_both("a moved voxel matches a cold mesh");
  world.Push(lamp, domain::Vec3i{1, 0, 0});
  check_both("a moved lamp matches a cold mesh");
  domain::FaceProps red;
  red.r = 220;
  world.SetFace(tile, domain::FaceDir::Top, red);
  check_both("a painted face matches a cold mesh");
  world.SetEmissive(crate, domain::Emissive{40, 80, 255, 12});
  check_both("a voxel that starts to glow matches a cold mesh");
  const domain::VoxelId extra = add({128, 32, 0}, 3);
  check_both("an added voxel matches a cold mesh");
  world.Split(crate);
  check_both("a split voxel matches a cold mesh");
  world.RemoveVoxel(extra);
  check_both("a removed voxel matches a cold mesh");

  // The left section misses these generations and must still notice them.
  for (int i = 0; i < 5; ++i) {
    world.Push(lamp, domain::Vec3i{1, 0, 0});
    ++generation;
    check(right, "a section built every time matches a cold mesh");
  }
  check(left, "a section that skipped generations matches a cold mesh");
  quality = 4;
  check_both("another light quality matches a cold mesh");
}

// Sun rays stop where the world ends, not earlier.
void TestFarVoxelStillShadows() {
  domain::World world;
  world.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {}, domain::VoxelTypeId::Ground);
  const domain::Vec3i probe{16, 32, 16};
  const domain::LightRgb open = domain::SampleLight(world.All(), probe);
  // About 40 m along the sun direction.
  const double length =
      std::sqrt(domain::kSunDirX * domain::kSunDirX +
                domain::kSunDirY * domain::kSunDirY +
                domain::kSunDirZ * domain::kSunDirZ);
  const auto along = [&](int start, double direction) {
    const int cell = start + static_cast<int>(
                                 domain::CellsFromMeters(40.0) * direction /
                                 length);
    return cell / 32 * 32;
  };
  world.AddVoxel(domain::Vec3i{along(probe.x, domain::kSunDirX),
                               along(probe.y, domain::kSunDirY),
                               along(probe.z, domain::kSunDirZ)},
                 1, {});
  const domain::LightRgb shaded = domain::SampleLight(world.All(), probe);
  Expect(open.r > 0 && shaded.r < open.r, "a voxel 40 m away blocks the sun");
}

}  // namespace

int main() {
  TestReusedFacesMatchColdMesh();
  TestFarVoxelStillShadows();
  TestLightSyncWithRepeatedGeneration();
  TestFinestPileMeshesFast();
  TestLightSyncIsCheapAfterBigChange();
  TestLightCacheForgetsOldPlaces();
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
