#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <thread>
#include <unordered_map>
#include <vector>

#include "glfw_learn/adapters/memory/memory_world_store.h"
#include "glfw_learn/adapters/mesh/naive_mesher.h"
#include "glfw_learn/adapters/platform/touch_controls.h"
#include "glfw_learn/adapters/sections/section_index.h"
#include "glfw_learn/application/fixed_step.h"
#include "glfw_learn/application/mesh_runtime.h"
#include "glfw_learn/application/physics_runtime.h"
#include "glfw_learn/application/presentation_runtime.h"
#include "glfw_learn/application/push_machine.h"
#include "glfw_learn/application/usecases.h"
#include "glfw_learn/application/world_snapshot.h"
#include "glfw_learn/domain/light_cache.h"
#include "glfw_learn/domain/world.h"
#include "glfw_learn/sandbox/fps_meter.h"
#include "glfw_learn/sandbox/push_direction.h"
#include "glfw_learn/ui/font.h"
#include "glfw_learn/ui/menu.h"

namespace {

int failures = 0;

void Expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
  }
}

class CountingGpu final : public glfw_learn::application::IGpuCache {
 public:
  void Upload(glfw_learn::application::SectionId id,
              const glfw_learn::application::SectionMesh& mesh) override {
    ++uploads;
    uploaded.push_back(id);
    last_index_count[id] = mesh.indices.size();
  }

  int uploads = 0;
  std::vector<glfw_learn::application::SectionId> uploaded;
  std::unordered_map<glfw_learn::application::SectionId, std::size_t,
                     glfw_learn::application::SectionIdHash>
      last_index_count;
};

bool SameMesh(const glfw_learn::application::SectionMesh& a,
              const glfw_learn::application::SectionMesh& b) {
  if (a.indices != b.indices || a.vertices.size() != b.vertices.size()) {
    return false;
  }
  for (std::size_t i = 0; i < a.vertices.size(); ++i) {
    const auto& left = a.vertices[i];
    const auto& right = b.vertices[i];
    if (left.x != right.x || left.y != right.y || left.z != right.z ||
        left.r != right.r || left.g != right.g || left.b != right.b) {
      return false;
    }
  }
  return true;
}

glfw_learn::domain::VoxelId VoxelAt(const glfw_learn::domain::World& world,
                                    glfw_learn::domain::Vec3i origin) {
  for (const glfw_learn::domain::Voxel& voxel : world.All()) {
    if (voxel.origin.x == origin.x && voxel.origin.y == origin.y &&
        voxel.origin.z == origin.z) {
      return voxel.id;
    }
  }
  return 0;
}

std::vector<glfw_learn::application::SectionId> OccupiedDemoSections() {
  return {{0, 0, 0}, {1, 0, 0}, {0, 0, 1}, {1, 0, 1}};
}

void RemeshOccupied(glfw_learn::adapters::NaiveMesher& mesher,
                    glfw_learn::adapters::SectionIndex& sections,
                    const glfw_learn::application::WorldSnapshot& snapshot,
                    std::vector<glfw_learn::application::SectionMesh>& meshes) {
  mesher.PrepareSnapshot(snapshot.voxels, snapshot.generation);
  meshes.clear();
  for (const auto id : OccupiedDemoSections()) {
    meshes.push_back(mesher.Build(
        id,
        glfw_learn::application::VoxelsForSectionMesh(
            snapshot.voxels, sections.SnapshotBounds(id)),
        snapshot.generation));
  }
}

bool MeshesMatchCold(const glfw_learn::application::WorldSnapshot& snapshot,
                     glfw_learn::adapters::SectionIndex& sections,
                     const std::vector<glfw_learn::application::SectionMesh>& warm) {
  glfw_learn::adapters::NaiveMesher cold;
  std::vector<glfw_learn::application::SectionMesh> cold_meshes;
  RemeshOccupied(cold, sections, snapshot, cold_meshes);
  if (cold_meshes.size() != warm.size()) {
    return false;
  }
  for (std::size_t i = 0; i < warm.size(); ++i) {
    if (!SameMesh(warm[i], cold_meshes[i])) {
      return false;
    }
  }
  return true;
}

double ElapsedMs(std::chrono::steady_clock::time_point started) {
  return std::chrono::duration<double, std::milli>(
             std::chrono::steady_clock::now() - started)
      .count();
}

bool WaitForSteps(glfw_learn::application::PhysicsRuntime& runtime,
                  std::uint64_t steps) {
  for (int i = 0; i < 200; ++i) {
    if (runtime.StepsRun() >= steps) {
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return false;
}

}  // namespace

int main() {
  using namespace glfw_learn;

  domain::World world;
  Expect(domain::IsPowerOfTwoSize(4), "size 4 is a power of two");
  Expect(!domain::IsPowerOfTwoSize(3), "size 3 is rejected");
  Expect(domain::IsPowerOfTwoSize(domain::kMaxVoxelSize),
         "max voxel size is accepted");
  Expect(!domain::IsPowerOfTwoSize(domain::kMaxVoxelSize * 2),
         "size above the max is rejected");
  Expect(domain::kMaxVoxelSize == 64, "default max voxel size is 64");

  Expect(domain::SizeCodeFromLevel(1) == 2, "level 1 becomes size 2");
  Expect(domain::SizeCodeFromLevel(2) == 4, "level 2 becomes size 4");
  Expect(domain::SizeCodeFromLevel(3) == 8, "level 3 becomes size 8");
  Expect(domain::VoxelExtent(2) == 32, "size 2 is the larger voxel");
  Expect(domain::VoxelExtent(4) == 16, "size 4 is half of size 2");

  const auto big = world.AddVoxel(domain::Vec3i{0, 0, 0}, 2, {});
  Expect(big.has_value(), "aligned level-2 voxel is created");
  Expect(world.Find(*big)->size == 4, "level 2 stores size 4");
  Expect(world.OccupantAt(domain::Vec3i{3, 3, 3}) != nullptr,
         "level-2 voxel occupies its volume");
  Expect(!world.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {}).has_value(),
         "level-1 voxel cannot overlap a level-2 voxel");

  domain::World split_space;
  int placed = 0;
  for (int z = 0; z < 32; z += 16) {
    for (int y = 0; y < 32; y += 16) {
      for (int x = 0; x < 32; x += 16) {
        if (split_space.AddVoxel(domain::Vec3i{x, y, z}, 2, {})) {
          ++placed;
        }
      }
    }
  }
  Expect(placed == 8, "level-1 volume holds 8 voxels of level 2");

  domain::FaceProps red;
  red.r = 255;
  red.g = 0;
  Expect(world.SetFace(*big, domain::FaceDir::Top, red), "face paint succeeds");
  const auto changes = world.DrainChanges();
  Expect(changes.size() == 2, "create and face paint are journaled");

  adapters::SectionIndex sections;
  const auto dirty = sections.DirtySections(changes);
  Expect(!dirty.empty(), "changes mark at least one section dirty");

  adapters::MemoryWorldStore store;
  application::CreateDemoWorld(store).Execute();
  adapters::NaiveMesher mesher;
  const auto snapshot = store.GetWorld().Overlapping(
      sections.SnapshotBounds(application::SectionId{0, 0, 0}));
  const auto mesh = mesher.Build(application::SectionId{0, 0, 0}, snapshot);
  Expect(!mesh.vertices.empty(), "demo world produces a section mesh");
  Expect(mesh.indices.size() % 3 == 0, "mesh indices form triangles");

  domain::World mixed;
  mixed.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  mixed.AddVoxel(domain::Vec3i{32, 0, 0}, 2, {});
  const auto mixed_snapshot = mixed.All();
  const auto mixed_mesh =
      mesher.Build(application::SectionId{0, 0, 0}, mixed_snapshot);
  const auto mixed_quads = mixed_mesh.indices.size() / 6;

  domain::World isolated_big;
  isolated_big.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  domain::World isolated_small;
  isolated_small.AddVoxel(domain::Vec3i{32, 0, 0}, 2, {});
  const auto isolated_quads =
      mesher.Build(application::SectionId{0, 0, 0}, isolated_big.All())
              .indices.size() /
          6 +
      mesher.Build(application::SectionId{0, 0, 0}, isolated_small.All())
              .indices.size() /
          6;
  Expect(isolated_quads >= 12, "isolated mixed-size voxels keep full faces");
  bool contact_face_visible = false;
  for (std::size_t i = 0; i + 5 < mixed_mesh.indices.size(); i += 6) {
    bool on_contact_patch = true;
    for (int corner = 0; corner < 6; ++corner) {
      const auto& vertex = mixed_mesh.vertices[mixed_mesh.indices[i + corner]];
      if (vertex.x != 32.0f || vertex.y < 0.0f || vertex.y > 16.0f ||
          vertex.z < 0.0f || vertex.z > 16.0f) {
        on_contact_patch = false;
        break;
      }
    }
    contact_face_visible = contact_face_visible || on_contact_patch;
  }
  Expect(!contact_face_visible, "mixed-size contact patch is not emitted");

  domain::World covered_side;
  covered_side.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  for (int z = 0; z < 32; z += 16) {
    for (int y = 0; y < 32; y += 16) {
      covered_side.AddVoxel(domain::Vec3i{32, y, z}, 2, {});
    }
  }
  const auto covered_quads =
      mesher.Build(application::SectionId{0, 0, 0}, covered_side.All())
          .indices.size() /
      6;
  Expect(covered_quads < isolated_quads + 24,
         "fully covered mixed-size side hides the large face");

  domain::World shifted;
  shifted.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  const auto shifted_neighbor =
      shifted.AddVoxel(domain::Vec3i{32, 0, 0}, 2, {});
  Expect(shifted_neighbor.has_value() &&
             shifted.Push(*shifted_neighbor, domain::Vec3i{0, 1, 0}),
         "small neighbor can slide by one grid unit");
  const auto shifted_mesh =
      mesher.Build(application::SectionId{0, 0, 0}, shifted.All());
  bool covered_point_visible = false;
  bool open_point_visible = false;
  for (std::size_t i = 0; i + 5 < shifted_mesh.indices.size(); i += 6) {
    const auto& a = shifted_mesh.vertices[shifted_mesh.indices[i]];
    const auto& b = shifted_mesh.vertices[shifted_mesh.indices[i + 1]];
    const auto& c = shifted_mesh.vertices[shifted_mesh.indices[i + 2]];
    const auto& d = shifted_mesh.vertices[shifted_mesh.indices[i + 5]];
    if (a.x != 32.0f || b.x != 32.0f || c.x != 32.0f || d.x != 32.0f) {
      continue;
    }
    const float ymin = std::min(std::min(a.y, b.y), std::min(c.y, d.y));
    const float ymax = std::max(std::max(a.y, b.y), std::max(c.y, d.y));
    const float zmin = std::min(std::min(a.z, b.z), std::min(c.z, d.z));
    const float zmax = std::max(std::max(a.z, b.z), std::max(c.z, d.z));
    covered_point_visible =
        covered_point_visible ||
        (10.0f > ymin && 10.0f < ymax && 10.0f > zmin && 10.0f < zmax);
    open_point_visible =
        open_point_visible ||
        (24.0f > ymin && 24.0f < ymax && 10.0f > zmin && 10.0f < zmax);
  }
  Expect(!covered_point_visible,
         "face culling follows a neighbor that moved off the coarse cell");
  Expect(open_point_visible,
         "the uncovered part of a shifted face stays visible");

  domain::World fine;
  fine.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  fine.AddVoxel(domain::Vec3i{32, 2, 2}, 6, {});
  const auto fine_mesh =
      mesher.Build(application::SectionId{0, 0, 0}, fine.All());
  Expect(fine_mesh.indices.size() / 6 < 16 * 16 * 6,
         "a finest voxel does not explode the large-face mesh");
  bool fine_patch_visible = false;
  bool beside_fine_visible = false;
  for (std::size_t i = 0; i + 5 < fine_mesh.indices.size(); i += 6) {
    const auto& a = fine_mesh.vertices[fine_mesh.indices[i]];
    const auto& b = fine_mesh.vertices[fine_mesh.indices[i + 1]];
    const auto& c = fine_mesh.vertices[fine_mesh.indices[i + 2]];
    const auto& d = fine_mesh.vertices[fine_mesh.indices[i + 5]];
    if (a.x != 32.0f || b.x != 32.0f || c.x != 32.0f || d.x != 32.0f) {
      continue;
    }
    const float ymin = std::min(std::min(a.y, b.y), std::min(c.y, d.y));
    const float ymax = std::max(std::max(a.y, b.y), std::max(c.y, d.y));
    const float zmin = std::min(std::min(a.z, b.z), std::min(c.z, d.z));
    const float zmax = std::max(std::max(a.z, b.z), std::max(c.z, d.z));
    fine_patch_visible = fine_patch_visible || (2.5f > ymin && 2.5f < ymax &&
                                                2.5f > zmin && 2.5f < zmax);
    beside_fine_visible =
        beside_fine_visible ||
        (4.0f > ymin && 4.0f < ymax && 2.5f > zmin && 2.5f < zmax);
  }
  Expect(!fine_patch_visible, "finest voxel hides only its own face patch");
  Expect(beside_fine_visible, "face beside a finest voxel stays visible");

  domain::World oversized;
  Expect(!oversized.AddVoxel(domain::Vec3i{0, 0, 0}, 7, {}).has_value(),
         "level above the max grid size is rejected");
  Expect(oversized.AddVoxel(domain::Vec3i{0, 0, 0}, 6, {}).has_value(),
         "level of the max grid size is created");
  Expect(oversized.Find(1)->Extent() == 1,
         "max size code is the smallest voxel");
  Expect(!oversized.SetEditGrid(7), "edit grid cannot exceed the max size");
  Expect(oversized.SetEditGrid(6), "edit grid can use the max size");

  domain::World sliding;
  const auto slider = sliding.AddVoxel(domain::Vec3i{0, 0, 0}, 2, {});
  Expect(slider.has_value(), "level-2 voxel is created for sliding");
  Expect(sliding.Push(*slider, domain::Vec3i{domain::kGridStep, 0, 0}),
         "voxel moves by one grid step");
  Expect(sliding.Find(*slider)->origin.x == domain::kGridStep,
         "moved voxel stays on the grid");
  Expect(!sliding.Push(*slider, domain::Vec3i{0, 0, 0}),
         "zero step is rejected");
  Expect(!sliding.Push(*slider,
                       domain::Vec3i{domain::kGridStep, domain::kGridStep, 0}),
         "diagonal step is rejected");

  domain::World pushing;
  const auto first = pushing.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  const auto second = pushing.AddVoxel(domain::Vec3i{32, 0, 0}, 1, {});
  const auto third = pushing.AddVoxel(domain::Vec3i{64, 0, 0}, 1, {});
  Expect(first && second && third, "push chain voxels are created");
  Expect(pushing.Push(*first, domain::Vec3i{domain::kGridStep, 0, 0}),
         "push moves a blocked chain");
  Expect(pushing.Find(*first)->origin.x == 1, "pusher advances one step");
  Expect(pushing.Find(*second)->origin.x == 33, "middle voxel is pushed");
  Expect(pushing.Find(*third)->origin.x == 65, "last voxel is pushed");
  Expect(pushing.Overlapping(pushing.Find(*first)->Bounds()).size() == 1,
         "pushed voxels do not overlap");

  domain::World falling;
  const auto floater = falling.AddVoxel(domain::Vec3i{0, 32, 0}, 1, {});
  Expect(floater.has_value(), "floating voxel is created");
  Expect(falling.StepPhysics(0.1) > 0,
         "unsupported voxel falls under physics");
  Expect(falling.Find(*floater)->origin.y < 32 &&
             falling.Find(*floater)->origin.y % domain::kGridStep == 0,
         "fallen voxel stays on the grid");
  while (falling.Find(*floater)->origin.y > 0) {
    falling.StepPhysics(0.1);
  }
  Expect(falling.Find(*floater)->origin.y == 0, "voxel falls onto the ground");
  Expect(falling.StepPhysics(0.1) == 0, "grounded voxel does not fall through");
  Expect(!falling.Push(*floater, domain::Vec3i{0, -domain::kGridStep, 0}),
         "push into the ground is rejected");

  domain::World stacked;
  stacked.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  const auto top = stacked.AddVoxel(domain::Vec3i{0, 32, 0}, 1, {});
  Expect(stacked.StepPhysics(0.1) == 0, "supported voxel does not fall");
  Expect(stacked.Find(*top)->origin.y == 32,
         "supported voxel keeps its height");

  adapters::TouchControls touch;
  touch.Resize(1000.0f, 500.0f);
  const float radius = adapters::TouchMetrics::kStickRadius * 500.0f;
  adapters::PointerEvent stick_down;
  stick_down.id = 1;
  stick_down.phase = adapters::PointerPhase::Down;
  stick_down.x = 120.0f;
  stick_down.y = 300.0f;
  touch.Pointer(stick_down);
  adapters::PointerEvent stick_move = stick_down;
  stick_move.phase = adapters::PointerPhase::Move;
  stick_move.x = 120.0f + radius;
  touch.Pointer(stick_move);
  const adapters::TouchSample stick_sample = touch.Consume();
  Expect(stick_sample.move_x > 0.95f, "stick right moves along +X");
  Expect(stick_sample.move_z > -0.05f && stick_sample.move_z < 0.05f,
         "horizontal stick does not move forward");
  adapters::PointerEvent stick_up = stick_down;
  stick_up.phase = adapters::PointerPhase::Up;
  touch.Pointer(stick_up);
  Expect(touch.Consume().move_x == 0.0f, "released stick stops movement");

  adapters::PointerEvent look_down;
  look_down.id = 2;
  look_down.phase = adapters::PointerPhase::Down;
  look_down.x = 700.0f;
  look_down.y = 200.0f;
  touch.Pointer(look_down);
  adapters::PointerEvent look_move = look_down;
  look_move.phase = adapters::PointerPhase::Move;
  look_move.x = 740.0f;
  look_move.y = 180.0f;
  touch.Pointer(look_move);
  const adapters::TouchSample look_sample = touch.Consume();
  Expect(look_sample.look_dx == 40.0f, "right-side drag yaws the view");
  Expect(look_sample.look_dy == 20.0f, "upward drag pitches the view");
  Expect(look_sample.push_forward == 0 && look_sample.push_strafe == 0,
         "look drag does not push");

  const float fly_x =
      (adapters::TouchMetrics::kFlyUpX + adapters::TouchMetrics::kFlyW * 0.5f) *
      1000.0f;
  const float fly_y =
      (adapters::TouchMetrics::kFlyUpY + adapters::TouchMetrics::kFlyH * 0.5f) *
      500.0f;
  adapters::PointerEvent fly_down;
  fly_down.id = 3;
  fly_down.phase = adapters::PointerPhase::Down;
  fly_down.x = fly_x;
  fly_down.y = fly_y;
  touch.Pointer(fly_down);
  Expect(touch.Consume().move_y == 1.0f, "fly-up button raises the camera");
  adapters::PointerEvent fly_up = fly_down;
  fly_up.phase = adapters::PointerPhase::Up;
  touch.Pointer(fly_up);
  Expect(touch.Consume().move_y == 0.0f, "released fly button stops climbing");

  const float push_x = (adapters::TouchMetrics::kPushCenterX +
                        adapters::TouchMetrics::kPushW * 0.5f) *
                       1000.0f;
  const float push_y = (adapters::TouchMetrics::kPushForwardY +
                        adapters::TouchMetrics::kPushH * 0.5f) *
                       500.0f;
  adapters::PointerEvent push_press;
  push_press.id = 4;
  push_press.phase = adapters::PointerPhase::Down;
  push_press.x = push_x;
  push_press.y = push_y;
  touch.Pointer(push_press);
  Expect(touch.Consume().push_forward == 0,
         "push pad is hidden until a voxel is aimed");
  touch.Pointer(
      adapters::PointerEvent{4, adapters::PointerPhase::Up, push_x, push_y});

  touch.SetAiming(true);
  int push_buttons = 0;
  for (const application::HudRect& rect : touch.Hud()) {
    if (rect.r > 0.9f && rect.g < 0.6f && rect.b < 0.4f) {
      ++push_buttons;
    }
  }
  Expect(push_buttons == 6, "aiming shows six push buttons");
  int impact_buttons = 0;
  for (const application::HudRect& rect : touch.Hud()) {
    if (rect.b > 0.7f && rect.r > 0.4f && rect.g < 0.3f) {
      ++impact_buttons;
    }
  }
  Expect(impact_buttons == 3, "aiming shows three impact buttons");
  touch.Pointer(push_press);
  const adapters::TouchSample pushed = touch.Consume();
  Expect(pushed.push_forward == 1,
         "forward button pushes away from the camera");
  Expect(touch.Consume().push_forward == 1, "held push button keeps pushing");
  touch.Pointer(
      adapters::PointerEvent{4, adapters::PointerPhase::Up, push_x, push_y});
  Expect(touch.Consume().push_forward == 0, "released push button stops");

  domain::World splitting;
  domain::FaceProps painted;
  painted.r = 12;
  painted.g = 34;
  painted.b = 56;
  const auto whole = splitting.AddVoxel(domain::Vec3i{0, 0, 0}, 1, painted);
  Expect(whole.has_value(), "voxel for split is created");
  domain::FaceProps painted_top = painted;
  painted_top.r = 200;
  Expect(splitting.SetFace(*whole, domain::FaceDir::Top, painted_top),
         "top face can be painted before split");
  const auto shards = splitting.Split(*whole);
  Expect(shards.has_value() && shards->size() == 8,
         "split makes eight children");
  Expect(splitting.Find(*whole) == nullptr, "split removes the parent voxel");
  Expect(splitting.All().size() == 8, "split leaves only the children");
  bool children_fit = shards.has_value();
  bool top_kept = shards.has_value();
  if (shards.has_value()) {
    for (const domain::VoxelId child_id : *shards) {
      const domain::Voxel* child = splitting.Find(child_id);
      children_fit =
          children_fit && child != nullptr && child->size == 4 &&
          child->Extent() == 16 &&
          domain::Contains(domain::Aabb{domain::Vec3i{0, 0, 0},
                                        domain::Vec3i{32, 32, 32}},
                           child->origin);
      if (child != nullptr) {
        top_kept =
            top_kept &&
            child->faces[static_cast<int>(domain::FaceDir::Top)].r == 200 &&
            child->faces[static_cast<int>(domain::FaceDir::Bottom)].r == 12;
      }
    }
  }
  Expect(children_fit, "children fill the parent volume at half extent");
  Expect(top_kept, "split copies the parent face colors onto the children");
  Expect(splitting.OccupantAt(domain::Vec3i{20, 20, 20}) != nullptr,
         "split volume stays occupied");

  const auto merged = shards.has_value() ? splitting.Merge(shards->front())
                                         : std::optional<domain::VoxelId>{};
  Expect(merged.has_value(), "eight matching children merge back");
  Expect(splitting.All().size() == 1, "merge leaves one voxel");
  Expect(merged.has_value() && splitting.Find(*merged)->size == 2,
         "merged voxel returns to the parent size");
  Expect(merged.has_value() && splitting.Find(*merged)->origin.x == 0 &&
             splitting.Find(*merged)->origin.y == 0,
         "merged voxel keeps the parent origin");
  Expect(merged.has_value() &&
             splitting.Find(*merged)
                     ->faces[static_cast<int>(domain::FaceDir::Top)]
                     .r == 200,
         "merged top face keeps the painted color");

  domain::World gapped;
  const auto gap_parent = gapped.AddVoxel(domain::Vec3i{0, 0, 0}, 2, {});
  const auto gap_shards = gap_parent
                              ? gapped.Split(*gap_parent)
                              : std::optional<std::vector<domain::VoxelId>>{};
  Expect(gap_shards.has_value(), "level-2 voxel splits into level-3 children");
  domain::VoxelId mover = 0;
  if (gap_shards.has_value()) {
    for (const domain::VoxelId child_id : *gap_shards) {
      const domain::Voxel* child = gapped.Find(child_id);
      if (child != nullptr && child->origin.x == 8 &&
          child->origin.y == 8 && child->origin.z == 8) {
        mover = child_id;
      }
    }
  }
  Expect(
      mover != 0 && gapped.Push(mover, domain::Vec3i{domain::kGridStep, 0, 0}),
      "one child can slide out of the octet");
  Expect(!gapped.Merge(mover).has_value(), "merge refuses a gap");

  domain::World mismatched;
  const auto mismatch_parent =
      mismatched.AddVoxel(domain::Vec3i{0, 0, 0}, 2, {});
  const auto mismatch_shards =
      mismatch_parent ? mismatched.Split(*mismatch_parent)
                      : std::optional<std::vector<domain::VoxelId>>{};
  Expect(mismatch_shards.has_value(), "mismatch case splits");
  if (mismatch_shards.has_value()) {
    domain::FaceProps other;
    other.r = 9;
    mismatched.SetFace(mismatch_shards->front(), domain::FaceDir::Left, other);
  }
  Expect(mismatch_shards.has_value() &&
             !mismatched.Merge(mismatch_shards->front()).has_value(),
         "merge refuses different outer face colors");

  domain::World shifted_group;
  const auto shifted_parent =
      shifted_group.AddVoxel(domain::Vec3i{0, 0, 0}, 2, {});
  Expect(shifted_parent.has_value() &&
             shifted_group.Push(*shifted_parent, domain::Vec3i{1, 0, 0}),
         "parent can move before split");
  const auto shifted_shards =
      shifted_parent ? shifted_group.Split(*shifted_parent)
                     : std::optional<std::vector<domain::VoxelId>>{};
  Expect(shifted_shards.has_value(), "moved voxel still splits");
  bool shifted_origin = false;
  if (shifted_shards.has_value()) {
    for (const domain::VoxelId child_id : *shifted_shards) {
      const domain::Voxel* child = shifted_group.Find(child_id);
      shifted_origin =
          shifted_origin || (child != nullptr && child->origin.x == 1);
    }
  }
  Expect(shifted_origin, "children keep the moved parent origin");
  const auto shifted_merge = shifted_shards.has_value()
                                 ? shifted_group.Merge(shifted_shards->front())
                                 : std::optional<domain::VoxelId>{};
  Expect(shifted_merge.has_value() &&
             shifted_group.Find(*shifted_merge)->origin.x == 1,
         "moved octet merges without snapping back");

  domain::World finest;
  const auto tiny = finest.AddVoxel(domain::Vec3i{0, 0, 0}, 6, {});
  Expect(tiny.has_value() && !finest.Split(*tiny).has_value(),
         "finest voxel cannot split");
  domain::World largest;
  const auto huge = largest.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  Expect(huge.has_value() && !largest.Merge(*huge).has_value(),
         "largest voxel cannot merge past size 2");

  adapters::MemoryWorldStore split_store;
  application::SplitVoxel split_use(split_store);
  application::MergeVoxel merge_use(split_store);
  const auto stored =
      split_store.GetWorld().AddVoxel(domain::Vec3i{0, 0, 0}, 2, {});
  const auto stored_shards =
      stored ? split_use.Execute(*stored)
             : std::optional<std::vector<domain::VoxelId>>{};
  Expect(stored_shards.has_value() && stored_shards->size() == 8,
         "split use case divides the voxel");
  Expect(stored_shards.has_value() &&
             merge_use.Execute(stored_shards->front()).has_value(),
         "merge use case restores the voxel");

  Expect(domain::LevelFromSize(2) == 1, "size 2 is level 1");
  Expect(domain::LevelFromSize(8) == 3, "size 8 is level 3");

  domain::World struck;
  const auto target = struck.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  Expect(target.has_value() && struck.Impact(*target, 0) == 0,
         "zero force does not split");
  Expect(struck.All().size() == 1, "weak force leaves the voxel whole");
  Expect(target.has_value() && struck.Impact(*target, 1) == 1,
         "force 1 splits one level");
  Expect(struck.All().size() == 8, "force 1 leaves eight children");
  bool level_two = true;
  for (const domain::Voxel& voxel : struck.All()) {
    level_two = level_two && domain::LevelFromSize(voxel.size) == 2;
  }
  Expect(level_two, "force 1 raises the split level to 2");

  domain::World harder;
  const auto hard_target = harder.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  Expect(hard_target.has_value() && harder.Impact(*hard_target, 2) == 2,
         "force 2 splits two levels");
  Expect(harder.All().size() == 64, "force 2 leaves sixty-four children");
  bool level_three = true;
  for (const domain::Voxel& voxel : harder.All()) {
    level_three = level_three && domain::LevelFromSize(voxel.size) == 3;
  }
  Expect(level_three, "force 2 raises the split level to 3");

  domain::World capped;
  const auto capped_target = capped.AddVoxel(domain::Vec3i{0, 0, 0}, 5, {});
  Expect(capped_target.has_value() && capped.Impact(*capped_target, 3) == 1,
         "impact stops at the finest voxel");
  Expect(capped.All().size() == 8, "a nearly finest voxel splits only once");

  adapters::MemoryWorldStore impact_store;
  application::ImpactVoxel impact_use(impact_store);
  const auto impact_target =
      impact_store.GetWorld().AddVoxel(domain::Vec3i{0, 0, 0}, 2, {});
  Expect(
      impact_target.has_value() && impact_use.Execute(*impact_target, 1) == 1,
      "impact use case splits by force");

  domain::World tiny_push;
  const auto tiny_a = tiny_push.AddVoxel(domain::Vec3i{0, 0, 0}, 6, {});
  const auto tiny_b = tiny_push.AddVoxel(domain::Vec3i{1, 0, 0}, 6, {});
  Expect(tiny_a.has_value() && tiny_b.has_value(),
         "finest neighbors are created");
  Expect(tiny_push.Push(*tiny_a, domain::Vec3i{domain::kGridStep, 0, 0}),
         "finest push moves a blocked neighbor");
  Expect(tiny_push.Find(*tiny_a)->origin.x == 1 &&
             tiny_push.Find(*tiny_b)->origin.x == 2,
         "finest push advances exactly one grid cell");

  domain::World budget;
  const auto budget_root = budget.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  Expect(budget_root.has_value() && budget.Impact(*budget_root, 3) == 3,
         "force 3 still fits under the voxel cap");
  Expect(budget.All().size() == 512, "force 3 creates 512 fragments");
  auto split_all = [](domain::World& world) {
    bool split_more = true;
    while (split_more) {
      split_more = false;
      std::vector<domain::VoxelId> ids;
      for (const domain::Voxel& voxel : world.All()) {
        ids.push_back(voxel.id);
      }
      for (const domain::VoxelId id : ids) {
        if (world.Split(id).has_value()) {
          split_more = true;
        }
      }
    }
  };
  split_all(budget);
  Expect(budget.All().size() == 32768,
         "a full split of one level-1 cube fits at six levels");
  const auto budget_second = budget.AddVoxel(domain::Vec3i{32, 0, 0}, 1, {});
  Expect(budget_second.has_value(), "second level-1 cube fits before the cap");
  split_all(budget);
  Expect(
      budget.All().size() <= static_cast<std::size_t>(domain::kMaxVoxelCount),
      "split refuses to exceed the voxel cap");
  Expect(budget.All().size() + 7 >
             static_cast<std::size_t>(domain::kMaxVoxelCount),
         "the voxel cap stops the next split");

  const float impact_x = (adapters::TouchMetrics::kImpactX +
                          adapters::TouchMetrics::kImpactW * 0.5f) *
                         1000.0f;
  const float impact_y = (adapters::TouchMetrics::kImpact2Y +
                          adapters::TouchMetrics::kImpactH * 0.5f) *
                         500.0f;
  touch.SetAiming(true);
  adapters::PointerEvent impact_press;
  impact_press.id = 5;
  impact_press.phase = adapters::PointerPhase::Down;
  impact_press.x = impact_x;
  impact_press.y = impact_y;
  touch.Pointer(impact_press);
  Expect(touch.Consume().impact_force == 2,
         "middle impact button strikes with force 2");
  touch.Pointer(adapters::PointerEvent{5, adapters::PointerPhase::Up, impact_x,
                                       impact_y});
  Expect(touch.Consume().impact_force == 0,
         "released impact button stops striking");

  std::vector<application::HudRect> font_rects;
  ui::AppendText(font_rects, "НАСТРОЙКИ", 0, 0, 2.0f, 200.0f, 80.0f, 1, 1, 1, 1);
  Expect(ui::TextWidth("НАСТРОЙКИ", 2.0f) > 0.0f && !font_rects.empty(),
         "font draws НАСТРОЙКИ");
  font_rects.clear();
  ui::AppendText(font_rects, "ВЫЙТИ", 0, 0, 2.0f, 200.0f, 80.0f, 1, 1, 1, 1);
  Expect(ui::TextWidth("ВЫЙТИ", 2.0f) > 0.0f && !font_rects.empty(),
         "font draws ВЫЙТИ");
  font_rects.clear();
  ui::AppendText(font_rects, "СКОРОСТЬ", 0, 0, 2.0f, 200.0f, 80.0f, 1, 1, 1, 1);
  Expect(ui::TextWidth("СКОРОСТЬ", 2.0f) > 0.0f && !font_rects.empty(),
         "font draws СКОРОСТЬ");
  font_rects.clear();
  ui::AppendText(font_rects, "КАЧЕСТВО", 0, 0, 2.0f, 200.0f, 80.0f, 1, 1, 1, 1);
  Expect(ui::TextWidth("КАЧЕСТВО", 2.0f) > 0.0f && !font_rects.empty(),
         "font draws КАЧЕСТВО");
  font_rects.clear();
  ui::AppendText(font_rects, "ПОКАЗАТЬ FPS", 0, 0, 2.0f, 400.0f, 80.0f, 1, 1, 1,
                 1);
  Expect(ui::TextWidth("ПОКАЗАТЬ FPS", 2.0f) > 0.0f && !font_rects.empty(),
         "font draws ПОКАЗАТЬ FPS");
  font_rects.clear();
  ui::AppendText(font_rects, "FPS 60", 0, 0, 2.0f, 200.0f, 80.0f, 1, 1, 1, 1);
  Expect(ui::TextWidth("FPS 60", 2.0f) > 0.0f && !font_rects.empty(),
         "font draws FPS 60");
  font_rects.clear();
  ui::AppendText(font_rects, "0", 0, 0, 2.0f, 40.0f, 40.0f, 1, 1, 1, 1);
  Expect(!font_rects.empty(), "font draws digit 0");
  font_rects.clear();
  ui::AppendText(font_rects, "8", 0, 0, 2.0f, 40.0f, 40.0f, 1, 1, 1, 1);
  Expect(!font_rects.empty(), "font draws digit 8");
  font_rects.clear();
  ui::AppendText(font_rects, "ЙК", 0, 0, 2.0f, 80.0f, 40.0f, 1, 1, 1, 1);
  Expect(!font_rects.empty(), "font draws letters that the 5x7 subset skipped");

  ui::Menu menu;
  menu.Resize(1000.0f, 500.0f);
  menu.SetFps(60);
  Expect(!menu.Open(), "menu starts closed");
  Expect(menu.CurrentSettings().show_fps, "FPS starts visible");
  Expect(menu.Draw().size() > 4, "closed menu draws the icon and FPS");
  const float menu_x = (ui::kMenuButtonX + ui::kMenuButtonW * 0.5f) * 1000.0f;
  const float menu_y = (ui::kMenuButtonY + ui::kMenuButtonH * 0.5f) * 500.0f;
  Expect(!menu.BlocksPointer(10.0f, 10.0f),
         "closed menu leaves the playfield free");
  Expect(menu.BlocksPointer(menu_x, menu_y),
         "closed menu blocks the icon button");
  Expect(
      menu.Pointer(menu_x, menu_y, true) == ui::MenuAction::None && menu.Open(),
      "menu button opens the menu");
  Expect(menu.BlocksPointer(10.0f, 10.0f),
         "open menu blocks the rest of the screen");
  const float pause_x = 0.50f * 1000.0f;
  const float old_split_y = (0.36f + 0.05f) * 500.0f;
  Expect(menu.Pointer(pause_x, old_split_y, true) == ui::MenuAction::Close &&
             !menu.Open(),
         "continue sits where split used to and closes the menu");
  menu.Pointer(menu_x, menu_y, true);
  const float settings_y = (0.50f + 0.05f) * 500.0f;
  Expect(menu.Pointer(pause_x, settings_y, true) == ui::MenuAction::OpenSettings &&
             menu.Open() && menu.Screen() == ui::MenuScreen::Settings,
         "settings opens the settings screen and keeps the menu");
  const float back_y = (0.82f + 0.045f) * 500.0f;
  Expect(menu.Pointer(pause_x, back_y, true) == ui::MenuAction::Back &&
             menu.Screen() == ui::MenuScreen::Pause,
         "back from settings returns to pause");
  const float exit_y = (0.64f + 0.05f) * 500.0f;
  Expect(menu.Pointer(pause_x, exit_y, true) == ui::MenuAction::Exit,
         "exit returns the exit action");
  menu.SetOpen(true);
  menu.Pointer(pause_x, settings_y, true);
  const float lighting_x = 0.50f * 1000.0f;
  const float lighting_y = (0.18f + 0.08f * 0.75f + 0.04f) * 500.0f;
  Expect(menu.Pointer(lighting_x, lighting_y, true) ==
                 ui::MenuAction::SettingsChanged &&
             !menu.CurrentSettings().lighting_grid,
         "lighting toggle turns grid lighting off");
  const float quality_y =
      (0.18f + 0.08f * 0.75f + 0.08f * 1.08f + 0.04f) * 500.0f;
  const float quality_minus_x = 0.642f * 1000.0f;
  const bool fps_before_hidden = menu.CurrentSettings().show_fps;
  menu.Pointer(quality_minus_x, quality_y, true);
  Expect(menu.CurrentSettings().light_quality == 16,
         "quality stepper is hidden while lighting is off");
  if (menu.CurrentSettings().show_fps != fps_before_hidden) {
    menu.Pointer(lighting_x, quality_y, true);
  }
  menu.Pointer(lighting_x, lighting_y, true);
  Expect(menu.CurrentSettings().lighting_grid, "lighting toggle turns grid on");
  Expect(menu.CurrentSettings().light_quality == 16, "quality starts at 16");
  Expect(menu.Pointer(quality_minus_x, quality_y, true) ==
                 ui::MenuAction::SettingsChanged &&
             menu.CurrentSettings().light_quality == 8,
         "quality stepper moves from 16 to 8");
  menu.Pointer(quality_minus_x, quality_y, true);
  Expect(menu.CurrentSettings().light_quality == 4,
         "quality stepper moves from 8 to 4");
  menu.Pointer(quality_minus_x, quality_y, true);
  Expect(menu.CurrentSettings().light_quality == 4,
         "quality stepper stops at 4");
  const float fps_y =
      (0.18f + 0.08f * 0.75f + 0.08f * 1.08f * 2.0f + 0.04f) * 500.0f;
  Expect(menu.Pointer(lighting_x, fps_y, true) == ui::MenuAction::SettingsChanged &&
             !menu.CurrentSettings().show_fps,
         "FPS toggle hides the play-screen readout");
  menu.Toggle();
  Expect(menu.Screen() == ui::MenuScreen::Pause, "escape on settings returns to pause");
  menu.Toggle();
  Expect(!menu.Open(), "escape on pause closes to play");
  menu.SetOpen(true);
  menu.Pointer(pause_x, settings_y, true);
  const float speed_y =
      (0.18f + 0.08f * 0.75f + 0.08f * 1.08f * 2.0f + 0.08f * 1.08f +
       0.08f * 0.20f + 0.08f * 0.75f + 0.04f) *
      500.0f;
  Expect(static_cast<int>(menu.CurrentSettings().camera_speed_mps + 0.5f) == 3,
         "camera speed starts at 3");
  for (int i = 0; i < 4; ++i) {
    menu.Pointer(quality_minus_x, speed_y, true);
  }
  Expect(static_cast<int>(menu.CurrentSettings().camera_speed_mps + 0.5f) == 1,
         "camera speed stepper stops at 1");
  const float speed_plus_x = 0.768f * 1000.0f;
  for (int i = 0; i < 8; ++i) {
    menu.Pointer(speed_plus_x, speed_y, true);
  }
  Expect(static_cast<int>(menu.CurrentSettings().camera_speed_mps + 0.5f) == 6,
         "camera speed stepper stops at 6");

  sandbox::FpsMeter meter;
  meter.OnDrawnFrame(0.00f);
  meter.OnDrawnFrame(0.50f);
  Expect(meter.Fps() == 4, "FPS meter reports frames over host time");
  const int held = meter.Fps();
  Expect(held == 4, "a skipped frame keeps the last FPS integer");

  domain::World static_push;
  const auto floor = static_push.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {},
                                          domain::VoxelTypeId::Ground);
  const auto crate = static_push.AddVoxel(domain::Vec3i{32, 0, 0}, 1, {},
                                          domain::VoxelTypeId::Crate);
  Expect(floor.has_value() && crate.has_value(),
         "static floor and crate exist");
  Expect(!static_push.Push(*floor, domain::Vec3i{domain::kGridStep, 0, 0}),
         "static ground refuses a direct push");
  Expect(!static_push.Push(*crate, domain::Vec3i{-domain::kGridStep, 0, 0}),
         "push refuses a chain that contains static ground");
  Expect(static_push.Find(*floor)->origin.x == 0 &&
             static_push.Find(*crate)->origin.x == 32,
         "crate into ground moves neither body");

  domain::World density_world;
  const auto light = density_world.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {},
                                            domain::VoxelTypeId::Plain);
  const auto heavy = density_world.AddVoxel(domain::Vec3i{64, 0, 0}, 1, {},
                                            domain::VoxelTypeId::Crate);
  Expect(light.has_value() && heavy.has_value(), "density samples are created");
  density_world.StepPhysics(
      0.01,
      domain::PushIntent{true, *light, domain::Vec3i{domain::kGridStep, 0, 0}});
  const double light_vx = density_world.BodyOf(*light)->vx;
  density_world.StepPhysics(
      0.01,
      domain::PushIntent{true, *heavy, domain::Vec3i{domain::kGridStep, 0, 0}});
  Expect(std::fabs(density_world.BodyOf(*heavy)->vx - light_vx) < 1.0e-9,
         "the same push gives the same true acceleration");
  Expect(density_world.BodyOf(*heavy)->mass < density_world.BodyOf(*light)->mass,
         "crate stays lighter than plain at the same size");
  Expect(std::fabs(density_world.BodyOf(*light)->mass -
                   domain::MassFromDensity(domain::kPlainDensity, 32)) < 1.0e-9,
         "plain mass is density times volume in cubic meters");

  domain::World grounded_friction;
  const auto ground_slider =
      grounded_friction.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  Expect(ground_slider.has_value(), "grounded slider is created");
  grounded_friction.StepPhysics(
      0.05, domain::PushIntent{true, *ground_slider,
                               domain::Vec3i{domain::kGridStep, 0, 0}});
  const double pushed_vx = grounded_friction.BodyOf(*ground_slider)->vx;
  grounded_friction.StepPhysics(0.05);
  Expect(grounded_friction.BodyOf(*ground_slider)->vx < pushed_vx,
         "support friction damps horizontal speed");

  domain::World air_friction;
  const auto flyer = air_friction.AddVoxel(domain::Vec3i{0, 32, 0}, 1, {});
  Expect(flyer.has_value(), "airborne slider is created");
  air_friction.StepPhysics(
      0.01,
      domain::PushIntent{true, *flyer, domain::Vec3i{domain::kGridStep, 0, 0}});
  const double air_vx = air_friction.BodyOf(*flyer)->vx;
  air_friction.StepPhysics(0.01);
  Expect(air_friction.BodyOf(*flyer)->vx == air_vx,
         "airborne body keeps horizontal speed");

  domain::World falling_stack;
  const auto stack_bottom =
      falling_stack.AddVoxel(domain::Vec3i{0, 32, 0}, 1, {});
  const auto stack_top =
      falling_stack.AddVoxel(domain::Vec3i{0, 64, 0}, 1, {});
  domain::World lone_fall;
  const auto lone = lone_fall.AddVoxel(domain::Vec3i{0, 32, 0}, 1, {});
  Expect(stack_bottom.has_value() && stack_top.has_value() && lone.has_value(),
         "falling stack samples are created");
  falling_stack.StepPhysics(0.05);
  lone_fall.StepPhysics(0.05);
  Expect(falling_stack.Find(*stack_bottom)->origin.y ==
             lone_fall.Find(*lone)->origin.y,
         "stacked bottom falls like a lone voxel");
  Expect(falling_stack.Find(*stack_top)->origin.y -
                 falling_stack.Find(*stack_bottom)->origin.y ==
             32,
         "falling stack keeps its gap");

  domain::World chain_speed;
  const auto chain_a = chain_speed.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  const auto chain_b = chain_speed.AddVoxel(domain::Vec3i{32, 0, 0}, 1, {});
  Expect(chain_a.has_value() && chain_b.has_value(), "speed chain is created");
  int guard = 0;
  while (chain_speed.Find(*chain_a)->origin.x == 0 && guard < 40) {
    chain_speed.StepPhysics(
        0.05, domain::PushIntent{true, *chain_a,
                                 domain::Vec3i{domain::kGridStep, 0, 0}});
    ++guard;
  }
  Expect(chain_speed.Find(*chain_a)->origin.x > 0, "held push moves the chain");
  Expect(chain_speed.BodyOf(*chain_b)->vx == chain_speed.BodyOf(*chain_a)->vx,
         "equal masses still share axis speed");
  Expect(chain_speed.Find(*chain_b)->origin.x > 32,
         "equal masses still move together");
  for (int i = 0; i < 80; ++i) {
    chain_speed.StepPhysics(1.0 / 60.0);
  }
  Expect(chain_speed.BodyOf(*chain_a)->vx == 0.0 &&
             chain_speed.BodyOf(*chain_b)->vx == 0.0,
         "two equal voxels stop after the push is released");

  domain::World slow_light_into_heavy;
  const auto slow_heavy =
      slow_light_into_heavy.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  const auto slow_light =
      slow_light_into_heavy.AddVoxel(domain::Vec3i{32, 0, 0}, 6, {});
  Expect(slow_heavy.has_value() && slow_light.has_value(),
         "slow level-6 and level-1 plains exist");
  int slow_guard = 0;
  while (slow_guard < 12) {
    slow_light_into_heavy.StepPhysics(
        1.0 / 60.0,
        domain::PushIntent{true, *slow_light,
                           domain::Vec3i{-domain::kGridStep, 0, 0}});
    ++slow_guard;
  }
  Expect(slow_light_into_heavy.BodyOf(*slow_light)->vx < 0.0,
         "slow calm push still accelerates the aimed light voxel");
  Expect(slow_light_into_heavy.Find(*slow_heavy)->origin.x == 0,
         "a slow light push does not have to move the heavy voxel on the first contact");

  domain::World fast_light_into_heavy;
  const auto fast_heavy =
      fast_light_into_heavy.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  const auto fast_light =
      fast_light_into_heavy.AddVoxel(domain::Vec3i{48, 0, 0}, 6, {});
  Expect(fast_heavy.has_value() && fast_light.has_value(),
         "fast level-6 and level-1 plains exist");
  Expect(fast_light_into_heavy.BodyOf(*fast_light)->mass <
             fast_light_into_heavy.BodyOf(*fast_heavy)->mass,
         "level-6 plain is lighter than level-1 plain");
  double incoming_light_vx = 0.0;
  int fast_guard = 0;
  while (fast_light_into_heavy.Find(*fast_heavy)->origin.x == 0 &&
         fast_guard < 2400) {
    fast_light_into_heavy.StepPhysics(
        1.0 / 60.0,
        domain::PushIntent{true, *fast_light,
                           domain::Vec3i{-domain::kGridStep, 0, 0}});
    if (fast_light_into_heavy.Find(*fast_heavy)->origin.x == 0) {
      incoming_light_vx =
          std::max(incoming_light_vx,
                   std::fabs(fast_light_into_heavy.BodyOf(*fast_light)->vx));
    }
    ++fast_guard;
  }
  Expect(incoming_light_vx > 0.0,
         "held push still accelerates the light voxel before contact");
  Expect(fast_light_into_heavy.Find(*fast_heavy)->origin.x == 0,
         "with ground friction a fast level-6 plain does not move a level-1 plain");
  Expect(std::fabs(fast_light_into_heavy.BodyOf(*fast_heavy)->vx) <
             incoming_light_vx,
         "the heavy voxel speed stays less than the light voxel incoming speed");

  domain::World static_physics_hit;
  const auto static_floor = static_physics_hit.AddVoxel(
      domain::Vec3i{0, 0, 0}, 1, {}, domain::VoxelTypeId::Ground);
  const auto static_crate = static_physics_hit.AddVoxel(
      domain::Vec3i{32, 0, 0}, 1, {}, domain::VoxelTypeId::Crate);
  Expect(static_floor.has_value() && static_crate.has_value(),
         "static physics hit bodies exist");
  int static_guard = 0;
  while (static_guard < 40) {
    static_physics_hit.StepPhysics(
        0.05, domain::PushIntent{true, *static_crate,
                                 domain::Vec3i{-domain::kGridStep, 0, 0}});
    ++static_guard;
  }
  Expect(static_physics_hit.Find(*static_floor)->origin.x == 0 &&
             static_physics_hit.Find(*static_crate)->origin.x == 32,
         "static hit still stops");

  domain::World mass_edit;
  const auto edited = mass_edit.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {},
                                         domain::VoxelTypeId::Crate);
  const auto neighbor = mass_edit.AddVoxel(domain::Vec3i{64, 0, 0}, 1, {},
                                           domain::VoxelTypeId::Crate);
  Expect(edited.has_value() && neighbor.has_value(), "editable crates exist");
  const double neighbor_mass = mass_edit.BodyOf(*neighbor)->mass;
  Expect(mass_edit.SetMass(*edited, 10.0), "instance mass can change");
  Expect(mass_edit.SetFriction(*edited, 0.1), "instance friction can change");
  Expect(mass_edit.BodyOf(*neighbor)->mass == neighbor_mass &&
             mass_edit.BodyOf(*neighbor)->friction == domain::kCrateFriction,
         "neighbor crate keeps its own mass and friction");
  const auto edited_shards = mass_edit.Split(*edited);
  Expect(edited_shards.has_value(), "edited crate still splits");
  bool density_kept = edited_shards.has_value();
  if (edited_shards.has_value()) {
    const double parent_density = 10.0 / domain::MassFromDensity(1.0, 32);
    for (const domain::VoxelId child_id : *edited_shards) {
      const auto body = mass_edit.BodyOf(child_id);
      density_kept =
          density_kept && body.has_value() && body->density == parent_density &&
          body->mass == domain::MassFromDensity(parent_density, 16) &&
          mass_edit.Find(child_id)->type == domain::VoxelTypeId::Crate;
    }
  }
  Expect(density_kept, "split keeps instance density and child mass");

  domain::World typed_merge;
  domain::VoxelId typed_seed = 0;
  int typed_placed = 0;
  for (int z = 0; z < 32; z += 16) {
    for (int y = 0; y < 32; y += 16) {
      for (int x = 0; x < 32; x += 16) {
        const domain::VoxelTypeId type = typed_placed == 0
                                             ? domain::VoxelTypeId::Crate
                                             : domain::VoxelTypeId::Plain;
        const auto child =
            typed_merge.AddVoxel(domain::Vec3i{x, y, z}, 2, {}, type);
        if (child.has_value()) {
          typed_seed = *child;
          ++typed_placed;
        }
      }
    }
  }
  Expect(typed_placed == 8, "mixed octet is complete");
  Expect(!typed_merge.Merge(typed_seed).has_value(),
         "merge refuses mixed voxel types");

  domain::World speed_merge;
  const auto speed_root = speed_merge.AddVoxel(domain::Vec3i{0, 0, 0}, 2, {});
  const auto speed_shards = speed_root
                                ? speed_merge.Split(*speed_root)
                                : std::optional<std::vector<domain::VoxelId>>{};
  Expect(speed_shards.has_value(), "speed octet splits");
  if (speed_shards.has_value()) {
    speed_merge.StepPhysics(
        0.01, domain::PushIntent{true, speed_shards->front(),
                                 domain::Vec3i{domain::kGridStep, 0, 0}});
  }
  Expect(speed_shards.has_value() &&
             !speed_merge.Merge(speed_shards->front()).has_value(),
         "merge refuses different child speeds");

  domain::World ground_hit;
  const auto ground_target = ground_hit.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {},
                                                 domain::VoxelTypeId::Ground);
  Expect(ground_target.has_value() && ground_hit.Impact(*ground_target, 1) == 0,
         "impact on ground returns zero");
  Expect(ground_hit.All().size() == 1, "ground stays whole after impact");

  Expect(domain::kCellsPerMeter == 64, "one meter is 64 grid cells");
  Expect(domain::kOverlapCell == 8, "overlap hash is 0.125 m");
  Expect(adapters::kSectionSize == 256, "presentation section is 4 m");
  Expect(domain::kMaxVoxelCount == 65536, "voxel cap is 65536");
  Expect(domain::LevelExtentMeters(1) == 0.5, "level 1 is half a meter");
  Expect(domain::LevelExtentMeters(2) == 0.25, "level 2 is a quarter meter");
  Expect(domain::LevelExtentMeters(6) == 1.0 / 64.0,
         "finest voxel is one cell");

  domain::World drop_split;
  const auto dropped = drop_split.AddVoxel(domain::Vec3i{0, 128, 0}, 1, {});
  Expect(dropped.has_value(), "dropped level-1 cube is created");
  for (int i = 0; i < 90; ++i) {
    drop_split.StepPhysics(1.0 / 60.0);
  }
  Expect(drop_split.All().size() == 1,
         "a body collision does not split the voxel");
  Expect(dropped.has_value() && drop_split.Find(*dropped) != nullptr,
         "the fallen cube stays whole");

  domain::World si_fall;
  const auto si_body = si_fall.AddVoxel(domain::Vec3i{0, 128, 0}, 1, {});
  Expect(si_body.has_value(), "si fall body is created");
  const int si_start = si_fall.Find(*si_body)->origin.y;
  for (int i = 0; i < 12; ++i) {
    si_fall.StepPhysics(1.0 / 60.0);
  }
  const double fallen_m =
      static_cast<double>(si_start - si_fall.Find(*si_body)->origin.y) /
      domain::kCellsPerMeter;
  const double fall_time = 12.0 / 60.0;
  const double expected_m = 0.5 * domain::kGravityMps2 * fall_time * fall_time;
  Expect(std::fabs(fallen_m - expected_m) < 0.03,
         "free fall matches earth gravity at a session frame step");

  domain::World ride_stack;
  const auto ride_bottom = ride_stack.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  const auto ride_top = ride_stack.AddVoxel(domain::Vec3i{0, 32, 0}, 1, {});
  Expect(ride_bottom.has_value() && ride_top.has_value(),
         "ride stack is created");
  for (int i = 0; i < 20; ++i) {
    ride_stack.StepPhysics(
        0.05, domain::PushIntent{true, *ride_bottom,
                                 domain::Vec3i{domain::kGridStep, 0, 0}});
  }
  Expect(ride_stack.Find(*ride_bottom)->origin.x > 0 &&
             ride_stack.Find(*ride_top)->origin.x > 0,
         "gentle push carries the stacked voxel");
  Expect(std::fabs(ride_stack.BodyOf(*ride_top)->vx -
                   ride_stack.BodyOf(*ride_bottom)->vx) < 1.0,
         "gentle stack keeps matching horizontal speed");
  Expect(ride_stack.Find(*ride_top)->origin.x ==
             ride_stack.Find(*ride_bottom)->origin.x,
         "gentle stack keeps the top above the bottom");

  domain::World push_top;
  const auto top_bottom = push_top.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  const auto top_rider = push_top.AddVoxel(domain::Vec3i{0, 32, 0}, 1, {});
  Expect(top_bottom.has_value() && top_rider.has_value(),
         "top-push stack is created");
  for (int i = 0; i < 20; ++i) {
    push_top.StepPhysics(
        1.0 / 60.0, domain::PushIntent{true, *top_rider,
                                       domain::Vec3i{domain::kGridStep, 0, 0}});
  }
  Expect(push_top.Find(*top_rider)->origin.x > 0 &&
             push_top.Find(*top_bottom)->origin.x > 0,
         "gentle push of the top voxel moves the stack");
  const double calm_two_high_vx = domain::kPushAccel * (20.0 / 60.0);
  Expect(std::fabs(push_top.BodyOf(*top_rider)->vx - calm_two_high_vx) < 1.0e-6 &&
             std::fabs(push_top.BodyOf(*top_bottom)->vx - calm_two_high_vx) <
                 1.0e-6,
         "calm top push of a two-high stack keeps accelerating");
  Expect(domain::MetersFromCells(push_top.BodyOf(*top_rider)->vx) > 0.5,
         "calm top push of a two-high stack does not freeze near 0.10 m/s");

  auto add_plain_stack = [](domain::World& world, int height) {
    std::vector<domain::VoxelId> ids;
    for (int i = 0; i < height; ++i) {
      const auto id = world.AddVoxel(domain::Vec3i{0, i * 32, 0}, 1, {});
      if (!id.has_value()) {
        return std::vector<domain::VoxelId>{};
      }
      ids.push_back(*id);
    }
    return ids;
  };
  auto hold_calm = [](domain::World& world, domain::VoxelId id, int steps) {
    for (int i = 0; i < steps; ++i) {
      world.StepPhysics(
          1.0 / 60.0, domain::PushIntent{true, id,
                                         domain::Vec3i{domain::kGridStep, 0, 0}});
    }
  };
  auto stack_moved_together = [](const domain::World& world,
                                 const std::vector<domain::VoxelId>& ids) {
    if (ids.empty() || world.Find(ids.front()) == nullptr) {
      return false;
    }
    const int x = world.Find(ids.front())->origin.x;
    if (x <= 0) {
      return false;
    }
    for (const domain::VoxelId id : ids) {
      const domain::Voxel* voxel = world.Find(id);
      if (voxel == nullptr || voxel->origin.x != x) {
        return false;
      }
    }
    return true;
  };

  domain::World stack3_top;
  const auto stack3_top_ids = add_plain_stack(stack3_top, 3);
  Expect(stack3_top_ids.size() == 3, "three-high top-push stack is created");
  if (stack3_top_ids.size() == 3) {
    hold_calm(stack3_top, stack3_top_ids[2], 20);
  }
  Expect(stack_moved_together(stack3_top, stack3_top_ids),
         "calm push of the top voxel moves a three-high stack");

  domain::World stack3_middle;
  const auto stack3_middle_ids = add_plain_stack(stack3_middle, 3);
  Expect(stack3_middle_ids.size() == 3,
         "three-high middle-push stack is created");
  if (stack3_middle_ids.size() == 3) {
    hold_calm(stack3_middle, stack3_middle_ids[1], 20);
  }
  Expect(stack_moved_together(stack3_middle, stack3_middle_ids),
         "calm push of the middle voxel moves a three-high stack");

  domain::World stack3_bottom;
  const auto stack3_bottom_ids = add_plain_stack(stack3_bottom, 3);
  Expect(stack3_bottom_ids.size() == 3,
         "three-high bottom-push stack is created");
  if (stack3_bottom_ids.size() == 3) {
    hold_calm(stack3_bottom, stack3_bottom_ids[0], 20);
  }
  Expect(stack_moved_together(stack3_bottom, stack3_bottom_ids),
         "calm push of the bottom voxel moves a three-high stack");

  domain::World stack4_top;
  const auto stack4_top_ids = add_plain_stack(stack4_top, 4);
  Expect(stack4_top_ids.size() == 4, "four-high top-push stack is created");
  if (stack4_top_ids.size() == 4) {
    hold_calm(stack4_top, stack4_top_ids[3], 20);
  }
  Expect(stack_moved_together(stack4_top, stack4_top_ids),
         "calm push of the top voxel moves a four-high stack");
  Expect(domain::kPushAccelMps2 <
             domain::kPlainFriction * domain::kGravityMps2,
         "calm push stays inside plain friction times gravity");

  domain::World slip_stack;
  const auto slip_bottom = slip_stack.AddVoxel(domain::Vec3i{0, 0, 0}, 2, {});
  const auto slip_top = slip_stack.AddVoxel(domain::Vec3i{0, 16, 0}, 2, {});
  Expect(slip_bottom.has_value() && slip_top.has_value(),
         "slip stack is created");
  domain::PushIntent sharp{true, *slip_bottom,
                           domain::Vec3i{domain::kGridStep, 0, 0}};
  sharp.sharp = true;
  slip_stack.StepPhysics(0.005, sharp);
  Expect(slip_stack.BodyOf(*slip_top)->vx < slip_stack.BodyOf(*slip_bottom)->vx,
         "sharp push leaves the top slower than the bottom");
  int slip_guard = 0;
  while (slip_stack.Find(*slip_bottom)->origin.x <
             slip_stack.Find(*slip_top)->origin.x + 16 &&
         slip_guard < 800) {
    slip_stack.StepPhysics(0.005);
    ++slip_guard;
  }
  const int top_y_before_fall = slip_stack.Find(*slip_top)->origin.y;
  for (int i = 0; i < 80; ++i) {
    slip_stack.StepPhysics(0.005);
  }
  Expect(slip_stack.Find(*slip_bottom)->origin.x >=
                 slip_stack.Find(*slip_top)->origin.x + 16 &&
             slip_stack.Find(*slip_top)->origin.y < top_y_before_fall,
         "top falls after the sharp slide removes its support");

  domain::World clamp_lift;
  const auto clamp_a = clamp_lift.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  const auto clamp_b = clamp_lift.AddVoxel(domain::Vec3i{32, 0, 0}, 1, {});
  const auto clamp_c = clamp_lift.AddVoxel(domain::Vec3i{64, 0, 0}, 1, {});
  Expect(clamp_a.has_value() && clamp_b.has_value() && clamp_c.has_value(),
         "clamp trio is created");
  clamp_lift.StepPhysics(
      0.05, domain::PushIntent{true, *clamp_a,
                               domain::Vec3i{domain::kGridStep, 0, 0}});
  clamp_lift.StepPhysics(
      0.05, domain::PushIntent{true, *clamp_c,
                               domain::Vec3i{-domain::kGridStep, 0, 0}});
  domain::PushIntent lift_a{true, *clamp_a, {}};
  lift_a.dir_y = 1.0;
  domain::PushIntent lift_c{true, *clamp_c, {}};
  lift_c.dir_y = 1.0;
  int clamp_peak = 0;
  for (int i = 0; i < 30; ++i) {
    clamp_lift.StepPhysics(0.05, lift_a);
    clamp_lift.StepPhysics(0.05, lift_c);
    clamp_peak = std::max(clamp_peak, clamp_lift.Find(*clamp_b)->origin.y);
  }
  Expect(clamp_peak > 0, "pressed neighbors lift the middle voxel by friction");

  domain::World clamp_slip;
  const auto slip_a = clamp_slip.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  const auto slip_b = clamp_slip.AddVoxel(domain::Vec3i{32, 0, 0}, 1, {},
                                          domain::VoxelTypeId::Crate);
  Expect(slip_a.has_value() && slip_b.has_value(),
         "slip clamp pair is created");
  clamp_slip.StepPhysics(
      0.05, domain::PushIntent{true, *slip_a,
                               domain::Vec3i{domain::kGridStep, 0, 0}});
  domain::PushIntent lift_slip{true, *slip_a, {}};
  lift_slip.dir_y = 1.0;
  const int slip_b_y = clamp_slip.Find(*slip_b)->origin.y;
  for (int i = 0; i < 20; ++i) {
    clamp_slip.StepPhysics(0.05, lift_slip);
  }
  Expect(clamp_slip.Find(*slip_b)->origin.y <= slip_b_y,
         "weak side friction lets the middle voxel slip");

  domain::World loose_side;
  const auto loose_a = loose_side.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  const auto loose_b = loose_side.AddVoxel(domain::Vec3i{64, 0, 0}, 1, {});
  Expect(loose_a.has_value() && loose_b.has_value(),
         "separated side voxels are created");
  domain::PushIntent lift_loose{true, *loose_a, {}};
  lift_loose.dir_y = 1.0;
  for (int i = 0; i < 10; ++i) {
    loose_side.StepPhysics(0.05, lift_loose);
  }
  Expect(loose_side.Find(*loose_b)->origin.y == 0,
         "unpressed neighbor does not rise with the lifted voxel");

  domain::World diagonal;
  const auto diag = diagonal.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  Expect(diag.has_value(), "diagonal push body is created");
  domain::PushIntent diag_push{true, *diag, {}};
  diag_push.dir_x = 0.70710678;
  diag_push.dir_z = 0.70710678;
  diagonal.StepPhysics(0.05, diag_push);
  Expect(diagonal.BodyOf(*diag)->vx > 0.0 && diagonal.BodyOf(*diag)->vz > 0.0,
         "look diagonal creates speed on both horizontal axes");
  int diag_guard = 0;
  while ((diagonal.Find(*diag)->origin.x == 0 ||
          diagonal.Find(*diag)->origin.z == 0) &&
         diag_guard < 80) {
    diagonal.StepPhysics(0.05, diag_push);
    ++diag_guard;
  }
  Expect(
      diagonal.Find(*diag)->origin.x > 0 && diagonal.Find(*diag)->origin.z > 0,
      "diagonal motion still advances by grid steps");
  Expect(diagonal.Find(*diag)->origin.x % domain::kGridStep == 0 &&
             diagonal.Find(*diag)->origin.z % domain::kGridStep == 0,
         "diagonal steps stay on the grid");

  const domain::Vec3i look_neg_z =
      sandbox::HorizontalGridStep(0.0f, -1.0f, domain::kGridStep);
  Expect(look_neg_z.x == 0 && look_neg_z.z == -domain::kGridStep,
         "looking along -Z pushes forward on -Z");
  const domain::Vec3i look_pos_x =
      sandbox::HorizontalGridStep(1.0f, 0.2f, domain::kGridStep);
  Expect(look_pos_x.x == domain::kGridStep && look_pos_x.z == 0,
         "looking mostly along +X pushes forward on +X");

  application::FixedStepAccumulator half_frame;
  Expect(half_frame.Consume(1.0 / 30.0) == 2,
         "a 1/30 s frame runs two 1/60 s physics steps");
  Expect(half_frame.Remainder() < application::kPhysicsStepSeconds,
         "a 1/30 s frame leaves a remainder below one step");

  application::FixedStepAccumulator long_frame;
  Expect(long_frame.Consume(0.1) == 4,
         "a long frame runs at most four physics steps");
  Expect(long_frame.Remainder() < application::kPhysicsStepSeconds,
         "leftover long-frame time is sliced below one step");

  adapters::MemoryWorldStore calm_store;
  const auto calm_id =
      calm_store.GetWorld().AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  Expect(calm_id.has_value(), "calm push body is created");
  domain::World calm_control;
  const auto calm_control_id =
      calm_control.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  domain::PushIntent calm_push{true, *calm_id, {}};
  calm_push.dir_x = 1.0;
  domain::PushIntent calm_control_push = calm_push;
  calm_control_push.id = *calm_control_id;
  application::PushMachine calm_machine;
  application::PhysicsRuntime calm_runtime(calm_store);
  domain::PushIntent calm_held = calm_push;
  calm_machine.Advance(true, calm_held, 0.20f);
  const domain::PushIntent calm_intent =
      calm_machine.Advance(true, calm_held, 0.0f);
  calm_runtime.SetHoldIntent(calm_intent);
  calm_runtime.RunTick(1.0 / 30.0, true);
  calm_control.StepPhysics(application::kPhysicsStepSeconds, calm_control_push);
  calm_control.StepPhysics(application::kPhysicsStepSeconds, calm_control_push);
  Expect(calm_store.GetWorld().BodyOf(*calm_id)->vx ==
             calm_control.BodyOf(*calm_control_id)->vx,
         "calm push on a two-step frame is applied twice");

  adapters::MemoryWorldStore sharp_store;
  const auto sharp_id =
      sharp_store.GetWorld().AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  domain::World sharp_control;
  const auto sharp_control_id =
      sharp_control.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  domain::PushIntent sharp_hold{true, *sharp_id, {}};
  sharp_hold.dir_x = 1.0;
  application::PushMachine sharp_machine;
  application::PhysicsRuntime sharp_runtime(sharp_store);
  sharp_machine.Advance(true, sharp_hold, 0.05f);
  sharp_machine.Advance(false, sharp_hold, 0.0f);
  domain::PushIntent sharp_intent;
  Expect(sharp_machine.TakeSharp(sharp_intent),
         "short tap emits one sharp impulse on release");
  sharp_runtime.QueueSharp(sharp_intent);
  sharp_runtime.SetHoldIntent({});
  sharp_runtime.RunTick(1.0 / 30.0, true);
  domain::PushIntent sharp_control_push = sharp_intent;
  sharp_control_push.id = *sharp_control_id;
  sharp_control.StepPhysics(application::kPhysicsStepSeconds,
                            sharp_control_push);
  sharp_control.StepPhysics(application::kPhysicsStepSeconds, {});
  Expect(sharp_store.GetWorld().BodyOf(*sharp_id)->vx ==
             sharp_control.BodyOf(*sharp_control_id)->vx,
         "sharp impulse on a two-step frame changes velocity once");

  adapters::MemoryWorldStore tap_store;
  const auto tap_id =
      tap_store.GetWorld().AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  domain::PushIntent tap_hold{true, *tap_id, {}};
  tap_hold.dir_x = 1.0;
  application::PushMachine tap_machine;
  application::PhysicsRuntime tap_runtime(tap_store);
  const domain::PushIntent tap_intent =
      tap_machine.Advance(true, tap_hold, 0.05f);
  domain::PushIntent unused_sharp;
  Expect(!tap_intent.active, "short hold does not send a calm push");
  Expect(!tap_machine.TakeSharp(unused_sharp),
         "short hold does not fire a sharp impulse before release");
  tap_runtime.SetHoldIntent(tap_intent);
  tap_runtime.RunTick(1.0 / 60.0, true);
  Expect(tap_store.GetWorld().BodyOf(*tap_id)->vx == 0.0,
         "short hold does not push until release");

  adapters::MemoryWorldStore delayed_store;
  const auto delayed_id =
      delayed_store.GetWorld().AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  domain::PushIntent delayed_hold{true, *delayed_id, {}};
  delayed_hold.dir_x = 1.0;
  application::PushMachine delayed_machine;
  application::PhysicsRuntime delayed_runtime(delayed_store);
  delayed_machine.Advance(true, delayed_hold, 0.05f);
  delayed_machine.Advance(false, delayed_hold, 0.0f);
  domain::PushIntent delayed_sharp;
  Expect(delayed_machine.TakeSharp(delayed_sharp),
         "release on a zero-step frame still records the sharp impulse");
  delayed_runtime.QueueSharp(delayed_sharp);
  delayed_runtime.RunTick(0.0, true);
  Expect(delayed_store.GetWorld().BodyOf(*delayed_id)->vx == 0.0,
         "sharp impulse waits when the release frame has no physics step");
  delayed_runtime.RunTick(1.0 / 60.0, true);
  Expect(delayed_store.GetWorld().BodyOf(*delayed_id)->vx > 0.0,
         "pending sharp impulse applies on the next physics step");
  const double delayed_vx = delayed_store.GetWorld().BodyOf(*delayed_id)->vx;
  delayed_runtime.RunTick(1.0 / 60.0, true);
  Expect(delayed_store.GetWorld().BodyOf(*delayed_id)->vx <= delayed_vx,
         "pending sharp impulse is not applied twice");

  adapters::MemoryWorldStore sync_store;
  application::CreateDemoWorld(sync_store).Execute();
  adapters::SectionIndex sync_sections;
  adapters::NaiveMesher sync_mesher;
  CountingGpu sync_gpu;
  application::PresentationRuntime sync_presentation(sync_sections, sync_mesher,
                                                     sync_gpu);
  const application::WorldSnapshot published =
      application::CaptureWorldSnapshot(sync_store.GetWorld(), 1);
  int bootstrap_pumps = 0;
  const auto bootstrap_started = std::chrono::steady_clock::now();
  sync_presentation.Bootstrap(published, [&] { ++bootstrap_pumps; });
  const auto bootstrap_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() -
                                bootstrap_started)
                                .count();
  std::cout << "demo bootstrap mesh " << bootstrap_ms << " ms, uploads "
            << sync_gpu.uploads << '\n';
  Expect(bootstrap_pumps > 1, "bootstrap pumps the host during the first mesh");
  Expect(sync_gpu.uploads > 0, "bootstrap uploads occupied demo sections");
  Expect(sync_gpu.uploads < 20,
         "bootstrap skips empty halo sections from the first snapshot");
  Expect(bootstrap_ms < 2000,
         "demo first mesh finishes well under the 5 s launch budget");
  Expect(sync_presentation.DirtyCount() == 0,
         "bootstrap clears dirty sections after uploading them");
  domain::FaceProps snapshot_paint;
  snapshot_paint.r = 220;
  snapshot_paint.g = 40;
  snapshot_paint.b = 40;
  Expect(sync_store.GetWorld().SetFace(1, domain::FaceDir::Top, snapshot_paint),
         "live world can still journal a face change after publish");
  const auto leftover = sync_store.DrainChanges();
  Expect(!leftover.empty(),
         "presentation bootstrap does not drain the live store");

  adapters::MemoryWorldStore journal_store;
  journal_store.GetWorld().AddVoxel(domain::Vec3i{0, 64, 0}, 1, {});
  journal_store.GetWorld().AddVoxel(domain::Vec3i{256, 64, 0}, 1, {});
  application::PhysicsRuntime journal_runtime(journal_store);
  journal_runtime.TakePresentationFrame().journal;
  journal_runtime.RunTick(0.1, true);
  journal_runtime.RunTick(0.1, true);
  const auto skipped_journal = journal_runtime.TakePresentationFrame().journal;
  adapters::SectionIndex journal_sections;
  adapters::NaiveMesher journal_mesher;
  CountingGpu journal_gpu;
  application::PresentationRuntime journal_presentation(
      journal_sections, journal_mesher, journal_gpu);
  const auto latest_journal = journal_runtime.LatestSnapshot();
  journal_presentation.Merge(skipped_journal, latest_journal->generation);
  Expect(
      journal_presentation.Dirty(adapters::SectionOf(domain::Vec3i{0, 0, 0})) &&
          journal_presentation.Dirty(
              adapters::SectionOf(domain::Vec3i{256, 0, 0})),
      "skipped snapshot generations still dirty both moved sections");

  domain::World coalesce_world;
  const auto coalesce_id =
      coalesce_world.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  Expect(coalesce_id.has_value() &&
             coalesce_world.Push(*coalesce_id, domain::Vec3i{1, 0, 0}),
         "coalesce voxel can move by one cell");
  const auto first_move = application::CaptureWorldSnapshot(coalesce_world, 1);
  Expect(coalesce_world.Push(*coalesce_id, domain::Vec3i{1, 0, 0}),
         "coalesce voxel can move again");
  const auto second_move = application::CaptureWorldSnapshot(coalesce_world, 2);
  adapters::SectionIndex coalesce_sections;
  adapters::NaiveMesher coalesce_mesher;
  CountingGpu coalesce_gpu;
  application::PresentationRuntime coalesce_presentation(
      coalesce_sections, coalesce_mesher, coalesce_gpu);
  std::vector<domain::WorldChange> coalesced = first_move.changes;
  coalesced.insert(coalesced.end(), second_move.changes.begin(),
                   second_move.changes.end());
  coalesce_presentation.Merge(first_move.changes, 1);
  const std::size_t dirty_after_first = coalesce_presentation.DirtyCount();
  coalesce_presentation.Merge(second_move.changes, 2);
  Expect(dirty_after_first > 0 &&
             coalesce_presentation.DirtyCount() == dirty_after_first,
         "repeated dirt of one section collapses to a single dirty entry");
  Expect(coalesce_presentation.TargetGeneration(
             adapters::SectionOf(domain::Vec3i{0, 0, 0})) == 2,
         "coalesced section targets the latest generation");

  adapters::SectionIndex cap_sections;
  adapters::NaiveMesher cap_mesher;
  CountingGpu cap_gpu;
  application::PresentationRuntime cap_presentation(cap_sections, cap_mesher,
                                                    cap_gpu);
  std::vector<domain::WorldChange> cap_changes;
  for (int i = 0; i < 5; ++i) {
    domain::WorldChange change;
    change.kind = domain::ChangeKind::Moved;
    change.bounds = domain::Aabb{domain::Vec3i{i * 256 + 32, 32, 32},
                                 domain::Vec3i{i * 256 + 48, 48, 48}};
    cap_changes.push_back(change);
  }
  cap_presentation.Merge(cap_changes, 3);
  Expect(cap_presentation.DirtyCount() == 5,
         "five moved sections stay dirty before upload");
  for (int i = 0; i < 5; ++i) {
    cap_presentation.AcceptReady(application::SectionId{i, 0, 0}, 3, {});
  }
  Expect(cap_presentation.UploadReady(application::kMaxUploadsPerFrame) == 4,
         "upload cap applies at most four ready meshes");
  Expect(cap_presentation.DirtyCount() == 1,
         "section stays dirty until the upload cap lets it through");

  adapters::SectionIndex stale_sections;
  adapters::NaiveMesher stale_mesher;
  CountingGpu stale_gpu;
  application::PresentationRuntime stale_presentation(stale_sections,
                                                      stale_mesher, stale_gpu);
  domain::WorldChange stale_change;
  stale_change.kind = domain::ChangeKind::Moved;
  stale_change.bounds =
      domain::Aabb{domain::Vec3i{32, 32, 32}, domain::Vec3i{48, 48, 48}};
  stale_presentation.Merge({stale_change}, 3);
  stale_presentation.AcceptReady(application::SectionId{0, 0, 0}, 2, {});
  Expect(stale_presentation.UploadReady(application::kMaxUploadsPerFrame) == 1,
         "mesh behind the latest generation still uploads");
  Expect(stale_presentation.Dirty(application::SectionId{0, 0, 0}),
         "behind mesh leaves the section dirty until the target generation");
  stale_presentation.AcceptReady(application::SectionId{0, 0, 0}, 3, {});
  Expect(stale_presentation.UploadReady(application::kMaxUploadsPerFrame) == 1,
         "target generation mesh uploads after the behind mesh");
  Expect(!stale_presentation.Dirty(application::SectionId{0, 0, 0}),
         "section clears dirty after the target generation reaches the GPU");

  domain::World removed_world;
  const auto removed_id = removed_world.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  removed_world.DrainChanges();
  Expect(removed_id.has_value() && removed_world.RemoveVoxel(*removed_id),
         "voxel can be removed for empty mesh upload");
  const auto removed_snapshot =
      application::CaptureWorldSnapshot(removed_world, 4);
  adapters::SectionIndex removed_sections;
  adapters::NaiveMesher removed_mesher;
  CountingGpu removed_gpu;
  application::PresentationRuntime removed_presentation(
      removed_sections, removed_mesher, removed_gpu);
  removed_presentation.Merge(removed_snapshot.changes, 4);
  const application::SectionId removed_section{0, 0, 0};
  Expect(removed_presentation.Dirty(removed_section),
         "removed voxel dirties its section");
  const auto empty_mesh = removed_mesher.Build(
      removed_section, application::VoxelsOverlapping(
                           removed_snapshot.voxels,
                           removed_sections.SnapshotBounds(removed_section)));
  removed_presentation.AcceptReady(removed_section, 4, empty_mesh);
  Expect(
      removed_presentation.UploadReady(application::kMaxUploadsPerFrame) == 1,
      "removed section uploads its empty mesh");
  Expect(removed_gpu.last_index_count[removed_section] == 0,
         "removed section upload clears the mesh indices");

  domain::World neighbor_world;
  const auto left = neighbor_world.AddVoxel(domain::Vec3i{224, 0, 0}, 1, {});
  const auto right = neighbor_world.AddVoxel(domain::Vec3i{256, 0, 0}, 1, {});
  Expect(left.has_value() && right.has_value(),
         "section-boundary neighbors are created");
  const application::WorldSnapshot neighbor_snapshot =
      application::CaptureWorldSnapshot(neighbor_world, 1);
  adapters::SectionIndex neighbor_sections;
  const application::SectionId left_section{0, 0, 0};
  const auto section_voxels = application::VoxelsOverlapping(
      neighbor_snapshot.voxels, neighbor_sections.SnapshotBounds(left_section));
  bool saw_left = false;
  bool saw_right = false;
  for (const domain::Voxel& voxel : section_voxels) {
    saw_left = saw_left || voxel.id == *left;
    saw_right = saw_right || voxel.id == *right;
  }
  Expect(saw_left && saw_right,
         "section snapshot keeps the neighbor across the section border");
  adapters::NaiveMesher neighbor_mesher;
  const auto with_neighbor =
      neighbor_mesher.Build(left_section, section_voxels);
  std::vector<domain::Voxel> without_neighbor;
  for (const domain::Voxel& voxel : section_voxels) {
    if (voxel.id == *left) {
      without_neighbor.push_back(voxel);
    }
  }
  const auto missing_neighbor =
      neighbor_mesher.Build(left_section, without_neighbor);
  Expect(with_neighbor.indices.size() < missing_neighbor.indices.size(),
         "missing section neighbor changes the meshed faces");

  application::MeshRuntime mesh_runtime(neighbor_sections, neighbor_mesher);
  mesh_runtime.Start();
  Expect(mesh_runtime.HasLiveThread(), "mesh worker starts");
  auto neighbor_ptr =
      std::make_shared<application::WorldSnapshot>(neighbor_snapshot);
  mesh_runtime.Submit(neighbor_ptr, left_section, neighbor_snapshot.generation);
  std::vector<application::MeshResult> built;
  for (int i = 0; i < 200 && built.empty(); ++i) {
    built = mesh_runtime.DrainReady();
    if (built.empty()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
  }
  Expect(built.size() == 1, "mesh worker returns the requested section");
  Expect(!built.empty() &&
             built.front().mesh.indices.size() == with_neighbor.indices.size(),
         "mesh worker matches the synchronous neighbor mesh");
  mesh_runtime.Stop();
  Expect(!mesh_runtime.HasLiveThread(),
         "stopping the mesh runtime joins the worker");

  adapters::MemoryWorldStore pause_store;
  const auto falling_id =
      pause_store.GetWorld().AddVoxel(domain::Vec3i{0, 64, 0}, 1, {});
  Expect(falling_id.has_value(), "paused fall body is created");
  application::PhysicsRuntime pause_runtime(pause_store);
  pause_runtime.Start();
  Expect(pause_runtime.HasLiveThread(), "physics worker starts");
  pause_runtime.Wake(0.1, false);
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  Expect(pause_runtime.StepsRun() == 0,
         "pause with CanDraw false does not accumulate physics steps");
  pause_runtime.Wake(1.0 / 60.0, true);
  Expect(WaitForSteps(pause_runtime, 1),
         "resume after pause runs the next live frame");
  Expect(pause_runtime.StepsRun() == 1,
         "pause time is not caught up after CanDraw returns");
  pause_runtime.Stop();
  Expect(!pause_runtime.HasLiveThread(),
         "stopping the runtime joins the physics worker");

  domain::World lit;
  const auto lamp =
      lit.AddVoxel(domain::Vec3i{0, 0, 0}, 6, {}, domain::VoxelTypeId::Plain,
                   domain::Emissive{255, 0, 0, 15});
  Expect(lamp.has_value(), "emissive finest lamp is created");
  const domain::LightRgb at_one_meter =
      lit.LightAt(domain::Vec3i{domain::kCellsPerMeter, 0, 0});
  const domain::LightRgb at_cutoff =
      lit.LightAt(domain::Vec3i{domain::kMaxLightReachCells, 0, 0});
  const int half_max = domain::kLightMax / 2;
  Expect(at_one_meter.r > at_one_meter.g && at_one_meter.r >= half_max - 40,
         "full lamp is about half of max at 1 m");
  Expect(at_cutoff.r == at_cutoff.g && at_cutoff.g == at_cutoff.b,
         "lamp contribution is dark at the 4 m cutoff");

  domain::World blocked;
  blocked.AddVoxel(domain::Vec3i{0, 0, 0}, 6, {}, domain::VoxelTypeId::Plain,
                   domain::Emissive{255, 0, 0, 15});
  for (int y = -32; y <= 32; y += 32) {
    for (int z = -32; z <= 32; z += 32) {
      blocked.AddVoxel(domain::Vec3i{32, y, z}, 1, {},
                       domain::VoxelTypeId::Ground);
    }
  }
  const domain::LightRgb behind = blocked.LightAt(domain::Vec3i{64, 0, 0});
  Expect(behind.r == behind.g && behind.g == behind.b,
         "solid wall blocks the lamp behind it");

  domain::World mixed_light;
  mixed_light.AddVoxel(domain::Vec3i{0, 0, 0}, 6, {},
                       domain::VoxelTypeId::Plain,
                       domain::Emissive{255, 0, 0, 15});
  mixed_light.AddVoxel(domain::Vec3i{2, 0, 0}, 6, {},
                       domain::VoxelTypeId::Plain,
                       domain::Emissive{0, 0, 255, 15});
  const domain::LightRgb overlap = mixed_light.LightAt(domain::Vec3i{1, 0, 0});
  Expect(overlap.r > overlap.g && overlap.b > overlap.g,
         "overlapping colored lights add on each channel");

  domain::World moving_lamp;
  const auto lamp_mover = moving_lamp.AddVoxel(
      domain::Vec3i{0, 0, 0}, 6, {}, domain::VoxelTypeId::Plain,
      domain::Emissive{0, 255, 0, 15});
  Expect(lamp_mover.has_value() &&
             moving_lamp.Push(*lamp_mover,
                              domain::Vec3i{domain::kGridStep, 0, 0}),
         "emissive voxel can move by one cell");
  const domain::LightRgb old_spot = moving_lamp.LightAt(domain::Vec3i{-1, 0, 0});
  const domain::LightRgb new_spot = moving_lamp.LightAt(domain::Vec3i{2, 0, 0});
  Expect(new_spot.g >= old_spot.g, "moving a lamp keeps light on the new side");

  domain::World split_lamp;
  const auto split_id = split_lamp.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {},
                                            domain::VoxelTypeId::Plain,
                                            domain::Emissive{255, 180, 40, 8});
  const auto children = split_lamp.Split(*split_id);
  bool children_glow = children.has_value() && children->size() == 8;
  if (children_glow) {
    for (const domain::VoxelId child : *children) {
      children_glow =
          children_glow && split_lamp.Find(child)->emissive.level == 8;
    }
  }
  Expect(children_glow, "split copies emission to every child");

  domain::World merge_lamp;
  domain::Emissive glow{255, 180, 40, 8};
  for (int z = 0; z < 2; ++z) {
    for (int y = 0; y < 2; ++y) {
      for (int x = 0; x < 2; ++x) {
        merge_lamp.AddVoxel(domain::Vec3i{x * 16, y * 16, z * 16}, 2, {},
                            domain::VoxelTypeId::Plain, glow);
      }
    }
  }
  const auto odd = merge_lamp.Find(1);
  Expect(odd != nullptr, "merge emission fixture exists");
  merge_lamp.SetEmissive(1, domain::Emissive{10, 20, 30, 4});
  Expect(!merge_lamp.Merge(1).has_value(),
         "merge refuses children with different emission");

  domain::World mesh_unlit;
  mesh_unlit.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  domain::World mesh_lit;
  mesh_lit.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  mesh_lit.AddVoxel(domain::Vec3i{32, 0, 0}, 6, {},
                    domain::VoxelTypeId::Plain,
                    domain::Emissive{255, 255, 255, 15});
  adapters::NaiveMesher light_mesher;
  const auto unlit_mesh =
      light_mesher.Build(application::SectionId{0, 0, 0}, mesh_unlit.All());
  const auto lit_mesh =
      light_mesher.Build(application::SectionId{0, 0, 0}, mesh_lit.All());
  float unlit_max = 0;
  float lit_max = 0;
  for (const auto& vertex : unlit_mesh.vertices) {
    unlit_max = std::max(unlit_max, vertex.r + vertex.g + vertex.b);
  }
  bool quad_varies = false;
  for (std::size_t i = 0; i + 3 < lit_mesh.vertices.size(); i += 4) {
    const auto& a = lit_mesh.vertices[i];
    for (std::size_t corner = 1; corner < 4; ++corner) {
      const auto& b = lit_mesh.vertices[i + corner];
      quad_varies = quad_varies || a.r != b.r || a.g != b.g || a.b != b.b;
    }
  }
  for (const auto& vertex : lit_mesh.vertices) {
    lit_max = std::max(lit_max, vertex.r + vertex.g + vertex.b);
  }
  Expect(lit_max > unlit_max, "mesher makes a lit face brighter than ambient");
  Expect(quad_varies, "lit face can store different colors at its corners");

  adapters::NaiveMesher default_lit_mesher;
  const auto default_lit_mesh = default_lit_mesher.Build(
      application::SectionId{0, 0, 0}, mesh_lit.All());
  Expect(SameMesh(default_lit_mesh, lit_mesh),
         "default mesher still builds the lit mesh");
  adapters::NaiveMesher lighting_off_mesher;
  lighting_off_mesher.SetLighting(false, 16);
  const auto lighting_off_mesh = lighting_off_mesher.Build(
      application::SectionId{0, 0, 0}, mesh_lit.All());
  Expect(!SameMesh(lighting_off_mesh, lit_mesh),
         "lighting off changes vertex colors");
  bool lighting_off_varies = false;
  for (std::size_t i = 0; i + 3 < lighting_off_mesh.vertices.size(); i += 4) {
    const auto& a = lighting_off_mesh.vertices[i];
    for (std::size_t corner = 1; corner < 4; ++corner) {
      const auto& b = lighting_off_mesh.vertices[i + corner];
      lighting_off_varies =
          lighting_off_varies || a.r != b.r || a.g != b.g || a.b != b.b;
    }
  }
  Expect(!lighting_off_varies,
         "lighting off keeps one albedo and face shade per quad");
  adapters::NaiveMesher quality_fine;
  adapters::NaiveMesher quality_coarse;
  quality_coarse.SetLighting(true, 4);
  const auto quality_fine_mesh =
      quality_fine.Build(application::SectionId{0, 0, 0}, mesh_lit.All());
  const auto quality_coarse_mesh =
      quality_coarse.Build(application::SectionId{0, 0, 0}, mesh_lit.All());
  Expect(quality_coarse_mesh.indices.size() <= quality_fine_mesh.indices.size(),
         "quality 4 emits fewer or equal quads than quality 16");

  adapters::MemoryWorldStore remesh_store;
  application::CreateDemoWorld(remesh_store).Execute();
  adapters::SectionIndex remesh_sections;
  adapters::NaiveMesher remesh_mesher;
  CountingGpu remesh_gpu;
  application::PresentationRuntime remesh_presentation(
      remesh_sections, remesh_mesher, remesh_gpu);
  const application::WorldSnapshot remesh_snapshot =
      application::CaptureWorldSnapshot(remesh_store.GetWorld(), 1);
  remesh_presentation.Bootstrap(remesh_snapshot);
  const int uploads_after_bootstrap = remesh_gpu.uploads;
  remesh_mesher.SetLighting(false, 16);
  remesh_presentation.InvalidateMeshes(remesh_snapshot);
  Expect(remesh_presentation.DirtyCount() > 0,
         "lighting invalidate dirties occupied sections");
  const application::SectionId remesh_id{0, 0, 0};
  remesh_presentation.AcceptReady(
      remesh_id, remesh_snapshot.generation,
      remesh_mesher.Build(remesh_id, remesh_snapshot.voxels,
                          remesh_snapshot.generation),
      0);
  Expect(remesh_presentation.UploadReady(application::kMaxUploadsPerFrame) == 0,
         "same-generation mesh from the old epoch is dropped");
  remesh_presentation.AcceptReady(
      remesh_id, remesh_snapshot.generation,
      remesh_mesher.Build(remesh_id, remesh_snapshot.voxels,
                          remesh_snapshot.generation),
      1);
  Expect(remesh_presentation.UploadReady(application::kMaxUploadsPerFrame) == 1,
         "same world generation uploads after a lighting invalidate");
  Expect(remesh_gpu.uploads == uploads_after_bootstrap + 1,
         "lighting remesh uploads without a physics journal entry");

  domain::World floor_lamp;
  domain::FaceProps ground_fill;
  ground_fill.r = 20;
  ground_fill.g = 180;
  ground_fill.b = 20;
  floor_lamp.AddVoxel(domain::Vec3i{0, 0, 0}, 1, ground_fill,
                      domain::VoxelTypeId::Ground);
  floor_lamp.AddVoxel(domain::Vec3i{8, 32, 8}, 5, {},
                      domain::VoxelTypeId::Plain,
                      domain::Emissive{80, 255, 255, 12});
  const domain::LightRgb under_lamp =
      floor_lamp.LightAt(domain::Vec3i{9, 32, 9});
  const domain::LightRgb beside_lamp =
      floor_lamp.LightAt(domain::Vec3i{12, 32, 9});
  Expect(under_lamp.g >= beside_lamp.g && under_lamp.b >= beside_lamp.b,
         "floor under a visible lamp is not darker than the neighbor cell");

  domain::World border_light;
  border_light.AddVoxel(domain::Vec3i{256 - 1, 0, 0}, 6, {},
                        domain::VoxelTypeId::Plain,
                        domain::Emissive{255, 255, 255, 15});
  const auto light_snapshot =
      application::CaptureWorldSnapshot(border_light, 1);
  bool saw_light_update = false;
  for (const domain::WorldChange& change : light_snapshot.changes) {
    saw_light_update =
        saw_light_update || change.kind == domain::ChangeKind::LightUpdated;
  }
  adapters::SectionIndex light_sections;
  const auto light_dirty = light_sections.DirtySections(light_snapshot.changes);
  bool saw_left_section = false;
  bool saw_right_section = false;
  for (const application::SectionId id : light_dirty) {
    saw_left_section = saw_left_section || id.x == 0;
    saw_right_section = saw_right_section || id.x == 1;
  }
  Expect(saw_light_update && saw_left_section && saw_right_section,
         "light update near a section border dirties both sections");

  domain::World open_sun;
  open_sun.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {}, domain::VoxelTypeId::Ground);
  const domain::LightRgb open_sky = open_sun.LightAt(domain::Vec3i{16, 32, 16});
  domain::World shaded_sun;
  shaded_sun.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {},
                      domain::VoxelTypeId::Ground);
  shaded_sun.AddVoxel(domain::Vec3i{0, 64, 0}, 1, {});
  const domain::LightRgb under_roof =
      shaded_sun.LightAt(domain::Vec3i{16, 32, 16});
  Expect(open_sky.r > under_roof.r && open_sky.g > under_roof.g,
         "a solid voxel toward the sun blocks directional sunlight");

  domain::World sun_shadow;
  const domain::Vec3i shadow_origin{-288, 0, -192};
  Expect(sun_shadow.AddVoxel(shadow_origin, 1, {}, domain::VoxelTypeId::Ground)
             .has_value(),
         "sun-shadow receiver is created");
  sun_shadow.DrainChanges();
  Expect(sun_shadow.AddVoxel(domain::Vec3i{0, 768, 0}, 1, {}).has_value(),
         "sun-shadow caster is created more than 4 m away");
  const auto sun_snapshot = application::CaptureWorldSnapshot(sun_shadow, 1);
  adapters::SectionIndex sun_sections;
  const auto sun_dirty_ids = sun_sections.DirtySections(sun_snapshot.changes);
  const application::SectionId shadow_section =
      adapters::SectionOf(shadow_origin);
  bool saw_shadow_section = false;
  for (const application::SectionId id : sun_dirty_ids) {
    saw_shadow_section = saw_shadow_section || id == shadow_section;
  }
  Expect(saw_shadow_section,
         "a world change dirties sections whose sun occlusion can change");

  adapters::MemoryWorldStore time_store;
  application::CreateDemoWorld(time_store).Execute();
  const auto time_snapshot =
      application::CaptureWorldSnapshot(time_store.GetWorld(), 1);
  adapters::SectionIndex time_sections;
  adapters::NaiveMesher time_mesher;
  const auto sample_started = std::chrono::steady_clock::now();
  domain::LightSampler sampler(time_snapshot.voxels);
  int lit_samples = 0;
  for (int i = 0; i < 16384; ++i) {
    const domain::LightRgb sample =
        sampler.At(domain::Vec3i{i % 128, 32, (i / 128) % 128});
    lit_samples += sample.r + sample.g + sample.b > 0 ? 1 : 0;
  }
  const auto sample_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - sample_started)
                             .count();
  std::cout << "16384 light samples " << sample_ms << " ms\n";
  Expect(lit_samples > 0, "floor light samples receive sun or lamp light");
  Expect(sample_ms < 500, "16384 light samples stay cheap enough to mesh");

  const auto mesh_started = std::chrono::steady_clock::now();
  int meshed = 0;
  for (int z = 0; z <= 1; ++z) {
    for (int x = 0; x <= 1; ++x) {
      const application::SectionId id{x, 0, z};
      const auto mesh = time_mesher.Build(
          id, application::VoxelsForSectionMesh(
                  time_snapshot.voxels, time_sections.SnapshotBounds(id)));
      meshed += mesh.indices.empty() ? 0 : 1;
    }
  }
  const auto mesh_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - mesh_started)
                           .count();
  std::cout << "occupied demo first mesh " << mesh_ms << " ms\n";
  Expect(meshed == 4, "demo occupies four presentation sections");
  Expect(mesh_ms < 2000,
         "occupied demo sections mesh well under the 5 s launch budget");

  adapters::MemoryWorldStore dirty_store;
  application::CreateDemoWorld(dirty_store).Execute();
  const auto dirty_snapshot =
      application::CaptureWorldSnapshot(dirty_store.GetWorld(), 1);
  adapters::SectionIndex dirty_sections;
  adapters::NaiveMesher dirty_mesher;
  CountingGpu dirty_gpu;
  application::PresentationRuntime dirty_presentation(
      dirty_sections, dirty_mesher, dirty_gpu);
  dirty_presentation.Merge(dirty_snapshot.changes, dirty_snapshot.generation,
                           &dirty_snapshot.voxels);
  std::cout << "first snapshot dirty sections " << dirty_presentation.DirtyCount()
            << '\n';
  Expect(dirty_presentation.DirtyCount() > 0 &&
             dirty_presentation.DirtyCount() < 20,
         "first snapshot dirties occupied sections, not the empty halo");
  Expect(dirty_presentation.Dirty(application::SectionId{0, 0, 0}) &&
             dirty_presentation.Dirty(application::SectionId{1, 0, 1}),
         "first snapshot still dirties occupied demo sections");

  adapters::MemoryWorldStore cache_store;
  application::CreateDemoWorld(cache_store).Execute();
  adapters::SectionIndex cache_sections;
  adapters::NaiveMesher warm_mesher;
  const auto cache_first =
      application::CaptureWorldSnapshot(cache_store.GetWorld(), 10);
  std::vector<application::SectionMesh> warm_meshes;
  RemeshOccupied(warm_mesher, cache_sections, cache_first, warm_meshes);
  Expect(warm_mesher.Cache().Size() > 100000,
         "first demo remesh fills the persistent light cache");
  Expect(MeshesMatchCold(cache_first, cache_sections, warm_meshes),
         "warmed first remesh matches a cold remesh of the same snapshot");

  adapters::NaiveMesher reuse_mesher;
  RemeshOccupied(reuse_mesher, cache_sections, cache_first, warm_meshes);
  const std::size_t filled = reuse_mesher.Cache().Size();
  RemeshOccupied(reuse_mesher, cache_sections, cache_first, warm_meshes);
  Expect(reuse_mesher.Cache().Size() == filled,
         "two remeshes on one mesher reuse the cache");
  adapters::NaiveMesher fresh_mesher;
  Expect(fresh_mesher.Cache().Empty(), "a new mesher starts with an empty cache");

  const domain::VoxelId top_crate =
      VoxelAt(cache_store.GetWorld(), domain::Vec3i{192, 64, 160});
  Expect(top_crate == 106, "demo top crate is id 106 at 192,64,160");
  Expect(cache_store.GetWorld().Push(top_crate, domain::Vec3i{1, 0, 0}),
         "top crate can move by one cell");
  const auto top_moved =
      application::CaptureWorldSnapshot(cache_store.GetWorld(), 11);
  warm_mesher.StartSamplePool();
  const auto walk_started = std::chrono::steady_clock::now();
  warm_mesher.PrepareSnapshot(top_moved.voxels, top_moved.generation);
  const double walk_ms = ElapsedMs(walk_started);
  const auto walk_stats = warm_mesher.Cache().LastStats();
  std::cout << "invalidation walk " << walk_ms << " ms, walked "
            << walk_stats.walked << ", dropped " << walk_stats.dropped
            << ", refreshed " << walk_stats.refreshed << ", filled "
            << walk_stats.filled << '\n';
  Expect(walk_stats.dropped + walk_stats.refreshed + walk_stats.kept > 100000,
         "invalidation accounts for every cached sample cell");
  Expect(walk_stats.walked < 50000,
         "invalidation skips blocks that the change can not reach");
  Expect(walk_stats.dropped + walk_stats.refreshed < 50000,
         "occupancy-diff refresh stays far below LightDirtyBounds");

  adapters::NaiveMesher top_e2e_mesher;
  top_e2e_mesher.StartSamplePool();
  RemeshOccupied(top_e2e_mesher, cache_sections, cache_first, warm_meshes);
  const auto top_e2e_started = std::chrono::steady_clock::now();
  RemeshOccupied(top_e2e_mesher, cache_sections, top_moved, warm_meshes);
  const double top_remesh_ms = ElapsedMs(top_e2e_started);
  std::cout << "warmed top-crate remesh " << top_remesh_ms << " ms\n";
  top_e2e_mesher.StopSamplePool();
  warm_meshes.clear();
  RemeshOccupied(warm_mesher, cache_sections, top_moved, warm_meshes);
  Expect(MeshesMatchCold(top_moved, cache_sections, warm_meshes),
         "warmed top-crate remesh matches a cold remesh");

  adapters::MemoryWorldStore stack_store;
  application::CreateDemoWorld(stack_store).Execute();
  adapters::NaiveMesher stack_mesher;
  const auto stack_first =
      application::CaptureWorldSnapshot(stack_store.GetWorld(), 10);
  RemeshOccupied(stack_mesher, cache_sections, stack_first, warm_meshes);
  std::vector<domain::Vec3i> stack_cells;
  stack_mesher.Cache().CollectCells(stack_cells);
  std::unordered_map<std::uint64_t, domain::LightRgb> stack_before;
  for (const domain::Vec3i cell : stack_cells) {
    domain::LightRgb light;
    stack_mesher.Cache().TryGet(cell, light);
    const auto pack = [](int value) {
      return static_cast<std::uint64_t>(static_cast<std::uint32_t>(value) &
                                        0x1fffffu);
    };
    stack_before[pack(cell.x) | (pack(cell.y) << 21) | (pack(cell.z) << 42)] =
        light;
  }
  const domain::VoxelId lower_stack =
      VoxelAt(stack_store.GetWorld(), domain::Vec3i{192, 32, 160});
  Expect(lower_stack != 0 &&
             stack_store.GetWorld().Push(lower_stack, domain::Vec3i{1, 0, 0}),
         "lower stack crate can move by one cell");
  const auto stack_moved =
      application::CaptureWorldSnapshot(stack_store.GetWorld(), 11);
  domain::LightSampler stack_oracle(stack_moved.voxels);
  std::vector<domain::Vec3i> oracle_cells;
  for (const domain::Vec3i cell : stack_cells) {
    const auto pack = [](int value) {
      return static_cast<std::uint64_t>(static_cast<std::uint32_t>(value) &
                                        0x1fffffu);
    };
    const auto key =
        pack(cell.x) | (pack(cell.y) << 21) | (pack(cell.z) << 42);
    const domain::LightRgb now = stack_oracle.At(cell);
    const domain::LightRgb before = stack_before[key];
    if (now.r != before.r || now.g != before.g || now.b != before.b) {
      oracle_cells.push_back(cell);
    }
  }
  const auto oracle_started = std::chrono::steady_clock::now();
  domain::LightSampler oracle_timer(stack_moved.voxels);
  for (const domain::Vec3i cell : oracle_cells) {
    oracle_timer.At(cell);
  }
  const double oracle_ms = ElapsedMs(oracle_started);
  std::cout << "lower-stack oracle Compute " << oracle_cells.size()
            << " cells, " << oracle_ms << " ms\n";
  adapters::NaiveMesher stack_e2e_mesher;
  stack_e2e_mesher.StartSamplePool();
  RemeshOccupied(stack_e2e_mesher, cache_sections, stack_first, warm_meshes);
  const auto stack_remesh_started = std::chrono::steady_clock::now();
  RemeshOccupied(stack_e2e_mesher, cache_sections, stack_moved, warm_meshes);
  const double stack_remesh_ms = ElapsedMs(stack_remesh_started);
  std::cout << "warmed lower-stack remesh " << stack_remesh_ms << " ms\n";
  stack_e2e_mesher.StopSamplePool();
  RemeshOccupied(stack_mesher, cache_sections, stack_moved, warm_meshes);
  Expect(MeshesMatchCold(stack_moved, cache_sections, warm_meshes),
         "warmed lower-stack remesh matches a cold remesh");

  adapters::MemoryWorldStore lamp_store;
  application::CreateDemoWorld(lamp_store).Execute();
  adapters::NaiveMesher lamp_mesher;
  const auto lamp_first =
      application::CaptureWorldSnapshot(lamp_store.GetWorld(), 10);
  RemeshOccupied(lamp_mesher, cache_sections, lamp_first, warm_meshes);
  const domain::VoxelId lamp_crate =
      VoxelAt(lamp_store.GetWorld(), domain::Vec3i{128, 32, 128});
  Expect(lamp_crate != 0 &&
             lamp_store.GetWorld().Push(lamp_crate, domain::Vec3i{1, 0, 0}),
         "lamp crate can move by one cell");
  const auto lamp_moved =
      application::CaptureWorldSnapshot(lamp_store.GetWorld(), 11);
  const auto lamp_refresh_started = std::chrono::steady_clock::now();
  lamp_mesher.PrepareSnapshot(lamp_moved.voxels, lamp_moved.generation);
  const double lamp_refresh_ms = ElapsedMs(lamp_refresh_started);
  const auto lamp_stats = lamp_mesher.Cache().LastStats();
  std::cout << "lamp-crate per-source refresh " << lamp_refresh_ms
            << " ms, dropped " << lamp_stats.dropped << ", refreshed "
            << lamp_stats.refreshed << ", filled " << lamp_stats.filled
            << '\n';
  adapters::NaiveMesher lamp_e2e_mesher;
  lamp_e2e_mesher.StartSamplePool();
  RemeshOccupied(lamp_e2e_mesher, cache_sections, lamp_first, warm_meshes);
  const auto lamp_remesh_started = std::chrono::steady_clock::now();
  RemeshOccupied(lamp_e2e_mesher, cache_sections, lamp_moved, warm_meshes);
  const double lamp_remesh_ms = ElapsedMs(lamp_remesh_started);
  std::cout << "warmed lamp-crate remesh " << lamp_remesh_ms << " ms\n";
  lamp_e2e_mesher.StopSamplePool();
  RemeshOccupied(lamp_mesher, cache_sections, lamp_moved, warm_meshes);
  Expect(MeshesMatchCold(lamp_moved, cache_sections, warm_meshes),
         "warmed lamp-crate remesh matches a cold remesh");

  adapters::MemoryWorldStore skip_store;
  application::CreateDemoWorld(skip_store).Execute();
  adapters::NaiveMesher skip_mesher;
  const auto skip_first =
      application::CaptureWorldSnapshot(skip_store.GetWorld(), 10);
  RemeshOccupied(skip_mesher, cache_sections, skip_first, warm_meshes);
  const domain::VoxelId skip_crate =
      VoxelAt(skip_store.GetWorld(), domain::Vec3i{192, 64, 160});
  Expect(skip_store.GetWorld().Push(skip_crate, domain::Vec3i{1, 0, 0}),
         "coalesced skip first step");
  application::CaptureWorldSnapshot(skip_store.GetWorld(), 11);
  Expect(skip_store.GetWorld().Push(skip_crate, domain::Vec3i{1, 0, 0}),
         "coalesced skip second step");
  const auto skip_twelve =
      application::CaptureWorldSnapshot(skip_store.GetWorld(), 12);
  RemeshOccupied(skip_mesher, cache_sections, skip_twelve, warm_meshes);
  Expect(MeshesMatchCold(skip_twelve, cache_sections, warm_meshes),
         "coalesced skip from generation 10 to 12 matches a cold remesh");

  adapters::MemoryWorldStore gen_store;
  application::CreateDemoWorld(gen_store).Execute();
  adapters::NaiveMesher gen_mesher;
  const auto gen_n = application::CaptureWorldSnapshot(gen_store.GetWorld(), 20);
  RemeshOccupied(gen_mesher, cache_sections, gen_n, warm_meshes);
  const domain::VoxelId gen_crate =
      VoxelAt(gen_store.GetWorld(), domain::Vec3i{192, 64, 160});
  Expect(gen_store.GetWorld().Push(gen_crate, domain::Vec3i{1, 0, 0}),
         "generation-match crate can move");
  const auto gen_next =
      application::CaptureWorldSnapshot(gen_store.GetWorld(), 21);
  gen_mesher.PrepareSnapshot(gen_next.voxels, gen_next.generation);
  Expect(gen_mesher.Cache().Generation() == 21,
         "cache generation follows the prepared snapshot");
  RemeshOccupied(gen_mesher, cache_sections, gen_n, warm_meshes);
  Expect(gen_mesher.Cache().Generation() == 20,
         "a Build of snapshot N restores generation N before reading light");
  Expect(MeshesMatchCold(gen_n, cache_sections, warm_meshes),
         "snapshot N remesh after N+1 still matches a cold remesh of N");

  domain::World wall_world;
  wall_world.AddVoxel(domain::Vec3i{0, 0, 0}, 6, {}, domain::VoxelTypeId::Plain,
                      domain::Emissive{255, 0, 0, 15});
  const auto wall_id =
      wall_world.AddVoxel(domain::Vec3i{8, 0, 0}, 6, {},
                          domain::VoxelTypeId::Plain);
  adapters::NaiveMesher wall_mesher;
  const auto wall_before =
      application::CaptureWorldSnapshot(wall_world, 1);
  wall_mesher.PrepareSnapshot(wall_before.voxels, 1);
  const domain::Vec3i behind_wall{16, 0, 0};
  const domain::LightRgb blocked_before = wall_mesher.Cache().At(behind_wall);
  Expect(wall_id.has_value() &&
             wall_world.Push(*wall_id, domain::Vec3i{0, 1, 0}),
         "wall between lamp and floor cell can move");
  const auto wall_after = application::CaptureWorldSnapshot(wall_world, 2);
  wall_mesher.PrepareSnapshot(wall_after.voxels, 2);
  const domain::LightRgb blocked_after = wall_mesher.Cache().At(behind_wall);
  const domain::LightRgb cold_after =
      domain::SampleLight(wall_after.voxels, behind_wall);
  Expect(blocked_after.r == cold_after.r && blocked_after.g == cold_after.g &&
             blocked_after.b == cold_after.b,
         "moved wall updates cached light for the shadowed cell");
  Expect(blocked_before.r != blocked_after.r ||
             blocked_before.g != blocked_after.g ||
             blocked_before.b != blocked_after.b,
         "reusing the old wall sample is a failure");

  domain::World moved_lamp;
  const auto moved_lamp_id = moved_lamp.AddVoxel(
      domain::Vec3i{0, 0, 0}, 6, {}, domain::VoxelTypeId::Plain,
      domain::Emissive{0, 255, 0, 15});
  adapters::NaiveMesher moved_lamp_mesher;
  const auto lamp_pose = application::CaptureWorldSnapshot(moved_lamp, 1);
  moved_lamp_mesher.PrepareSnapshot(lamp_pose.voxels, 1);
  const domain::Vec3i stay_cutoff{96, 0, 0};
  const domain::LightRgb falloff_before =
      moved_lamp_mesher.Cache().At(stay_cutoff);
  Expect(moved_lamp_id.has_value() &&
             moved_lamp.Push(*moved_lamp_id, domain::Vec3i{1, 0, 0}),
         "lamp can move by one cell");
  const auto lamp_pose_after =
      application::CaptureWorldSnapshot(moved_lamp, 2);
  moved_lamp_mesher.PrepareSnapshot(lamp_pose_after.voxels, 2);
  const domain::LightRgb falloff_after =
      moved_lamp_mesher.Cache().At(stay_cutoff);
  const domain::LightRgb falloff_cold =
      domain::SampleLight(lamp_pose_after.voxels, stay_cutoff);
  Expect(falloff_after.g == falloff_cold.g,
         "moved lamp updates cached falloff under LampFalloff");
  Expect(falloff_before.g != falloff_after.g,
         "one-cell lamp move changes falloff on a cell that stays in cutoff");

  adapters::MemoryWorldStore lamp_split_store;
  application::CreateDemoWorld(lamp_split_store).Execute();
  adapters::NaiveMesher split_mesher;
  const auto split_first =
      application::CaptureWorldSnapshot(lamp_split_store.GetWorld(), 30);
  RemeshOccupied(split_mesher, cache_sections, split_first, warm_meshes);
  const domain::VoxelId split_lamp_id =
      VoxelAt(lamp_split_store.GetWorld(), domain::Vec3i{128, 32, 128});
  const auto split_children = lamp_split_store.GetWorld().Split(split_lamp_id);
  Expect(split_children.has_value(), "demo lamp crate can split");
  const auto split_snap =
      application::CaptureWorldSnapshot(lamp_split_store.GetWorld(), 31);
  const auto split_started = std::chrono::steady_clock::now();
  RemeshOccupied(split_mesher, cache_sections, split_snap, warm_meshes);
  const double split_ms = ElapsedMs(split_started);
  std::cout << "warmed lamp split remesh " << split_ms << " ms\n";
  Expect(MeshesMatchCold(split_snap, cache_sections, warm_meshes),
         "warmed lamp split remesh matches a cold remesh");
  Expect(split_children.has_value() &&
             lamp_split_store.GetWorld()
                 .Merge(split_children->front())
                 .has_value(),
         "split lamp children can merge");
  const auto merge_snap =
      application::CaptureWorldSnapshot(lamp_split_store.GetWorld(), 32);
  const auto merge_started = std::chrono::steady_clock::now();
  RemeshOccupied(split_mesher, cache_sections, merge_snap, warm_meshes);
  const double merge_ms = ElapsedMs(merge_started);
  std::cout << "warmed lamp merge remesh " << merge_ms << " ms\n";
  Expect(MeshesMatchCold(merge_snap, cache_sections, warm_meshes),
         "warmed lamp merge remesh matches a cold remesh");

  domain::World cover_world;
  cover_world.AddVoxel(domain::Vec3i{0, 0, 0}, 1, {});
  const auto cover_neighbor =
      cover_world.AddVoxel(domain::Vec3i{32, 0, 0}, 2, {});
  Expect(cover_neighbor.has_value() &&
             cover_world.Push(*cover_neighbor, domain::Vec3i{0, 1, 0}),
         "cached covering neighbor can slide by one grid unit");
  adapters::NaiveMesher cover_mesher;
  const auto cover_snap = application::CaptureWorldSnapshot(cover_world, 1);
  cover_mesher.PrepareSnapshot(cover_snap.voxels, 1);
  const auto cover_mesh = cover_mesher.Build(
      application::SectionId{0, 0, 0}, cover_snap.voxels, 1);
  bool cover_open = false;
  for (std::size_t i = 0; i + 5 < cover_mesh.indices.size(); i += 6) {
    const auto& a = cover_mesh.vertices[cover_mesh.indices[i]];
    const auto& b = cover_mesh.vertices[cover_mesh.indices[i + 1]];
    const auto& c = cover_mesh.vertices[cover_mesh.indices[i + 2]];
    const auto& d = cover_mesh.vertices[cover_mesh.indices[i + 5]];
    if (a.x != 32.0f || b.x != 32.0f || c.x != 32.0f || d.x != 32.0f) {
      continue;
    }
    const float ymin = std::min(std::min(a.y, b.y), std::min(c.y, d.y));
    const float ymax = std::max(std::max(a.y, b.y), std::max(c.y, d.y));
    const float zmin = std::min(std::min(a.z, b.z), std::min(c.z, d.z));
    const float zmax = std::max(std::max(a.z, b.z), std::max(c.z, d.z));
    cover_open = cover_open ||
                 (24.0f > ymin && 24.0f < ymax && 10.0f > zmin && 10.0f < zmax);
  }
  Expect(cover_open,
         "covering after the cached remesh still shows the uncovered part of a shifted face");

  bool saw_light_updated = false;
  for (const domain::WorldChange& change : top_moved.changes) {
    saw_light_updated =
        saw_light_updated || change.kind == domain::ChangeKind::LightUpdated;
  }
  Expect(saw_light_updated,
         "top-crate move still journals LightUpdated for presentation");
  RemeshOccupied(warm_mesher, cache_sections, top_moved, warm_meshes);
  Expect(MeshesMatchCold(top_moved, cache_sections, warm_meshes),
         "cache invalidation that ignores LightUpdated matches cold remesh");

  adapters::MemoryWorldStore worker_store;
  application::CreateDemoWorld(worker_store).Execute();
  adapters::NaiveMesher worker_mesher;
  adapters::SectionIndex worker_sections;
  const auto worker_first =
      application::CaptureWorldSnapshot(worker_store.GetWorld(), 40);
  std::vector<application::SectionMesh> worker_meshes;
  RemeshOccupied(worker_mesher, worker_sections, worker_first, worker_meshes);
  const domain::VoxelId worker_crate =
      VoxelAt(worker_store.GetWorld(), domain::Vec3i{192, 64, 160});
  Expect(worker_store.GetWorld().Push(worker_crate, domain::Vec3i{1, 0, 0}),
         "mesh worker crate can move");
  const auto worker_moved =
      application::CaptureWorldSnapshot(worker_store.GetWorld(), 41);
  auto worker_ptr =
      std::make_shared<application::WorldSnapshot>(worker_moved);
  application::MeshRuntime worker_runtime(worker_sections, worker_mesher);
  worker_runtime.Start();
  const auto worker_started = std::chrono::steady_clock::now();
  for (const auto id : OccupiedDemoSections()) {
    worker_runtime.Submit(worker_ptr, id, worker_moved.generation);
  }
  std::vector<application::MeshResult> worker_ready;
  for (int i = 0; i < 2000 && worker_ready.size() < 4; ++i) {
    auto batch = worker_runtime.DrainReady();
    worker_ready.insert(worker_ready.end(), batch.begin(), batch.end());
    if (worker_ready.size() < 4) {
      std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
  }
  const double worker_ms = ElapsedMs(worker_started);
  std::cout << "mesh worker top-crate remesh " << worker_ms << " ms\n";
  Expect(worker_ready.size() == 4, "mesh worker returns four occupied sections");
  worker_runtime.Stop();
  Expect(!worker_runtime.HasLiveThread(),
         "stopping the mesh runtime joins the worker and sample pool");
  warm_mesher.StopSamplePool();

  if (failures != 0) {
    std::cerr << failures << " checks failed\n";
    return EXIT_FAILURE;
  }
  std::cout << "all checks passed\n";
  return EXIT_SUCCESS;
}
