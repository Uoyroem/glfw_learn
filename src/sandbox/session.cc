#include "glfw_learn/sandbox/session.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "glfw_learn/application/mesh_runtime.h"
#include "glfw_learn/application/physics_runtime.h"
#include "glfw_learn/application/presentation_runtime.h"
#include "glfw_learn/application/push_machine.h"
#include "glfw_learn/application/usecases.h"
#include "glfw_learn/application/world_snapshot.h"
#include "glfw_learn/domain/world.h"
#include "glfw_learn/sandbox/camera.h"
#include "glfw_learn/sandbox/fps_meter.h"
#include "glfw_learn/sandbox/push_direction.h"
#include "glfw_learn/ui/menu.h"

namespace glfw_learn::sandbox {
namespace {

constexpr float kPickDistance =
    static_cast<float>(domain::CellsFromMeters(domain::kAimMeters));
bool RayHitsAabb(float ox, float oy, float oz, float dx, float dy, float dz,
                 const domain::Aabb& box, float max_distance, float& hit) {
  float tmin = 0.0f;
  float tmax = max_distance;
  const float origin[3] = {ox, oy, oz};
  const float direction[3] = {dx, dy, dz};
  const float bounds_min[3] = {static_cast<float>(box.min.x),
                               static_cast<float>(box.min.y),
                               static_cast<float>(box.min.z)};
  const float bounds_max[3] = {static_cast<float>(box.max.x),
                               static_cast<float>(box.max.y),
                               static_cast<float>(box.max.z)};
  for (int axis = 0; axis < 3; ++axis) {
    if (std::fabs(direction[axis]) < 1.0e-8f) {
      if (origin[axis] < bounds_min[axis] || origin[axis] >= bounds_max[axis]) {
        return false;
      }
      continue;
    }
    float t0 = (bounds_min[axis] - origin[axis]) / direction[axis];
    float t1 = (bounds_max[axis] - origin[axis]) / direction[axis];
    if (t0 > t1) {
      std::swap(t0, t1);
    }
    tmin = std::max(tmin, t0);
    tmax = std::min(tmax, t1);
    if (tmin > tmax) {
      return false;
    }
  }
  hit = tmin;
  return true;
}

std::optional<domain::VoxelId> PickVoxel(
    const std::vector<domain::Voxel>& voxels, const Camera& camera) {
  float px = 0;
  float py = 0;
  float pz = 0;
  float fx = 0;
  float fy = 0;
  float fz = 0;
  camera.Position(px, py, pz);
  camera.Forward(fx, fy, fz);
  const float cells = static_cast<float>(domain::kCellsPerMeter);
  px *= cells;
  py *= cells;
  pz *= cells;

  std::optional<domain::VoxelId> best;
  float best_hit = kPickDistance;
  for (const domain::Voxel& voxel : voxels) {
    float hit = 0.0f;
    if (RayHitsAabb(px, py, pz, fx, fy, fz, voxel.Bounds(), kPickDistance,
                    hit) &&
        hit < best_hit) {
      best_hit = hit;
      best = voxel.id;
    }
  }
  return best;
}

}  // namespace

void RunSession(application::IWorldStore& store,
                application::ISectionIndex& sections,
                application::IMesher& mesher, application::IGpuCache& gpu,
                application::IRenderer& renderer, ISessionHost& host) {
  application::CreateDemoWorld(store).Execute();
  application::PhysicsRuntime runtime(store);
  application::MeshRuntime mesh_runtime(sections, mesher);
  application::PresentationRuntime presentation(sections, mesher, gpu);
  application::PushMachine push_machine;
  ui::Menu menu;
  FpsMeter fps_meter;
  bool applied_lighting_grid = menu.CurrentSettings().lighting_grid;
  int applied_light_quality = menu.CurrentSettings().light_quality;
  mesher.SetLighting(applied_lighting_grid, applied_light_quality);

  const int initial_height = host.Height() > 0 ? host.Height() : 1;
  const float aspect = static_cast<float>(std::max(host.Width(), 1)) /
                       static_cast<float>(initial_height);
  Camera camera(aspect, menu.CurrentSettings().camera_speed_mps, 0.12f);

  float last_time = host.TimeSeconds();
  bool painted = false;
  int last_impact_force = 0;

  auto latest_snapshot = [&]() { return runtime.LatestSnapshot(); };

  host.PollEvents();
  if (const auto first = runtime.TakePresentationFrame().snapshot) {
    presentation.Bootstrap(*first, [&] { host.PollEvents(); });
  }
  mesh_runtime.Start();
  runtime.Start();

  auto stop_workers = [&]() {
    mesh_runtime.Stop();
    runtime.Stop();
  };

  try {
    while (!host.ShouldClose()) {
      if (!host.CanDraw()) {
        runtime.SetHoldIntent({});
        runtime.Wake(0.0, false);
        host.PollEvents();
        last_time = host.TimeSeconds();
        if (host.ShouldClose()) {
          break;
        }
        continue;
      }

      const int width = host.Width();
      const int height = host.Height();
      if (width <= 0 || height <= 0) {
        runtime.SetHoldIntent({});
        runtime.Wake(0.0, false);
        host.PollEvents();
        last_time = host.TimeSeconds();
        continue;
      }

      const float now = host.TimeSeconds();
      float delta_time = now - last_time;
      if (delta_time < 0.0f) {
        delta_time = 0.0f;
      } else if (delta_time > 0.1f) {
        delta_time = 0.1f;
      }
      last_time = now;
      menu.Resize(static_cast<float>(width), static_cast<float>(height));
      menu.SetFps(fps_meter.Fps());
      const UiInput ui = host.SampleUi();
      if (ui.toggle) {
        menu.Toggle();
      }
      const ui::MenuAction action = menu.Pointer(ui.x, ui.y, ui.pressed);
      if (action == ui::MenuAction::Exit) {
        host.RequestClose();
      }
      camera.SetSpeed(menu.CurrentSettings().camera_speed_mps);
      if (menu.CurrentSettings().lighting_grid != applied_lighting_grid ||
          menu.CurrentSettings().light_quality != applied_light_quality) {
        applied_lighting_grid = menu.CurrentSettings().lighting_grid;
        applied_light_quality = menu.CurrentSettings().light_quality;
        mesher.SetLighting(applied_lighting_grid, applied_light_quality);
        if (const auto lighting_snapshot = latest_snapshot()) {
          presentation.InvalidateMeshes(*lighting_snapshot);
        }
      }
      host.SetMenuOpen(menu.Open());

      FrameInput input = host.SampleInput();
      if (menu.Open() || menu.BlocksPointer(ui.x, ui.y)) {
        input.move_x = 0;
        input.move_y = 0;
        input.move_z = 0;
        input.look_dx = 0;
        input.look_dy = 0;
        input.paint = false;
        input.push_x = 0;
        input.push_y = 0;
        input.push_z = 0;
        input.push_forward = 0;
        input.push_strafe = 0;
        input.impact_force = 0;
      }

      camera.SetAspect(static_cast<float>(width) / static_cast<float>(height));
      camera.Update(delta_time, input.move_x, input.move_y, input.move_z,
                    input.look_dx, input.look_dy);

      const auto snapshot = latest_snapshot();
      const std::optional<domain::VoxelId> looked =
          snapshot ? PickVoxel(snapshot->voxels, camera) : std::nullopt;

      if (!painted && input.paint) {
        domain::FaceProps props;
        props.r = 220;
        props.g = 40;
        props.b = 40;
        runtime.QueuePaint(1, domain::FaceDir::Top, props);
        painted = true;
      }

      if (looked.has_value() && input.impact_force > 0 &&
          input.impact_force != last_impact_force) {
        runtime.QueueImpact(*looked, input.impact_force);
      }
      last_impact_force = input.impact_force;

      domain::PushIntent held;
      const bool pushing =
          looked.has_value() &&
          (input.push_x != 0 || input.push_y != 0 || input.push_z != 0 ||
           input.push_forward != 0 || input.push_strafe != 0);
      if (looked.has_value()) {
        held.id = *looked;
        float fx = 0;
        float fy = 0;
        float fz = 0;
        float rx = 0;
        float ry = 0;
        float rz = 0;
        camera.Forward(fx, fy, fz);
        camera.Right(rx, ry, rz);
        float look_x = 0;
        float look_z = 0;
        float right_x = 0;
        float right_z = 0;
        HorizontalLookDir(fx, fz, look_x, look_z);
        HorizontalLookDir(rx, rz, right_x, right_z);
        const float forward =
            static_cast<float>(-input.push_z + input.push_forward);
        const float strafe =
            static_cast<float>(input.push_x + input.push_strafe);
        held.dir_x = look_x * forward + right_x * strafe;
        held.dir_z = look_z * forward + right_z * strafe;
        held.dir_y = static_cast<double>(input.push_y);
      }
      const domain::PushIntent calm =
          push_machine.Advance(pushing, held, delta_time);
      domain::PushIntent sharp;
      if (push_machine.TakeSharp(sharp)) {
        runtime.QueueSharp(sharp);
      }
      runtime.SetHoldIntent(calm);
      runtime.Wake(static_cast<double>(delta_time), true);

      const application::PresentationFrame frame =
          runtime.TakePresentationFrame();
      const auto& drawn = frame.snapshot;
      if (drawn) {
        presentation.Collect(mesh_runtime);
        presentation.Merge(frame.journal, drawn->generation, &drawn->voxels);
        presentation.Dispatch(mesh_runtime, drawn);
        host.SetAiming(PickVoxel(drawn->voxels, camera).has_value());
      }

      if (!renderer.BeginFrame()) {
        host.PollEvents();
        last_time = host.TimeSeconds();
        continue;
      }
      presentation.Collect(mesh_runtime);
      presentation.UploadReady(application::kMaxUploadsPerFrame);
      renderer.Draw(camera.ViewProjection());
      std::vector<application::HudRect> overlay;
      if (host.ShowTouchHud()) {
        overlay = host.TouchHud();
      }
      const std::vector<application::HudRect> menu_rects = menu.Draw();
      overlay.insert(overlay.end(), menu_rects.begin(), menu_rects.end());
      renderer.DrawOverlay(overlay);
      renderer.EndFrame();
      fps_meter.OnDrawnFrame(host.TimeSeconds());
      host.PollEvents();
    }
  } catch (...) {
    stop_workers();
    throw;
  }
  stop_workers();
}

}  // namespace glfw_learn::sandbox
