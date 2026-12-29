#include "glfw_learn/sandbox/session.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

#include "glfw_learn/application/usecases.h"
#include "glfw_learn/domain/world.h"
#include "glfw_learn/sandbox/camera.h"
#include "glfw_learn/sandbox/push_direction.h"
#include "glfw_learn/ui/menu.h"

namespace glfw_learn::sandbox {
namespace {

constexpr float kPickDistance = 80000.0f;
constexpr float kPushExtentsPerSecond = 1.0f;
constexpr float kMinPushUnitsPerSecond = 24.0f;
constexpr float kFallUnitsPerSecond = 1024.0f;
constexpr int kMaxPushStepsPerFrame = 64;
constexpr int kMaxFallStepsPerFrame = 48;
constexpr float kCameraUnitsPerSecond =
    3.0f * static_cast<float>(domain::kGridResolution);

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

std::optional<domain::VoxelId> PickVoxel(const domain::World& world,
                                         const Camera& camera) {
  float px = 0;
  float py = 0;
  float pz = 0;
  float fx = 0;
  float fy = 0;
  float fz = 0;
  camera.Position(px, py, pz);
  camera.Forward(fx, fy, fz);

  std::optional<domain::VoxelId> best;
  float best_hit = kPickDistance;
  for (const domain::Voxel& voxel : world.All()) {
    float hit = 0.0f;
    if (RayHitsAabb(px, py, pz, fx, fy, fz, voxel.Bounds(), kPickDistance, hit) &&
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
  application::SyncPresentation sync(store, sections, mesher, gpu);
  application::PaintVoxelFace paint(store);
  application::PushVoxel push(store);
  application::ImpactVoxel impact(store);
  application::StepVoxelPhysics physics(store);
  application::SplitVoxel split(store);
  application::MergeVoxel merge(store);
  ui::Menu menu;

  const int initial_height = host.Height() > 0 ? host.Height() : 1;
  const float aspect = static_cast<float>(std::max(host.Width(), 1)) /
                       static_cast<float>(initial_height);
  Camera camera(aspect, kCameraUnitsPerSecond, 0.12f);

  float last_time = host.TimeSeconds();
  bool painted = false;
  float push_accum = 0.0f;
  float fall_accum = 0.0f;
  int last_impact_force = 0;

  while (!host.ShouldClose()) {
    if (!host.CanDraw()) {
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
    const UiInput ui = host.SampleUi();
    if (ui.toggle) {
      menu.Toggle();
    }
    const ui::MenuAction action = menu.Pointer(ui.x, ui.y, ui.pressed);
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

    if (!painted && input.paint) {
      domain::FaceProps props;
      props.r = 220;
      props.g = 40;
      props.b = 40;
      paint.Execute(1, domain::FaceDir::Top, props);
      painted = true;
    }

    const std::optional<domain::VoxelId> looked =
        PickVoxel(store.GetWorld(), camera);
    if (looked.has_value() && action == ui::MenuAction::Split) {
      split.Execute(*looked);
    } else if (looked.has_value() && action == ui::MenuAction::Merge) {
      merge.Execute(*looked);
    }
    if (looked.has_value() && input.impact_force > 0 &&
        input.impact_force != last_impact_force) {
      impact.Execute(*looked, input.impact_force);
    }
    last_impact_force = input.impact_force;
    const bool pushing = looked.has_value() &&
                         (input.push_x != 0 || input.push_y != 0 ||
                          input.push_z != 0 || input.push_forward != 0 ||
                          input.push_strafe != 0);
    int push_steps = 0;
    int max_push_steps = 1;
    if (pushing) {
      const domain::Voxel* aimed = store.GetWorld().Find(*looked);
      const int extent = aimed != nullptr ? std::max(1, aimed->Extent()) : 1;
      const float speed = std::max(kMinPushUnitsPerSecond,
                                   static_cast<float>(extent) * kPushExtentsPerSecond);
      max_push_steps = std::max(1, std::min(kMaxPushStepsPerFrame, extent / 16));
      push_accum += speed * delta_time;
    } else {
      push_accum = 0.0f;
    }
    while (looked.has_value() && push_accum >= 1.0f &&
           push_steps < max_push_steps) {
      ++push_steps;
      const int step = domain::kGridStep;
      if (input.push_x != 0) {
        push.Execute(*looked, domain::Vec3i{input.push_x * step, 0, 0});
      } else if (input.push_y != 0) {
        push.Execute(*looked, domain::Vec3i{0, input.push_y * step, 0});
      } else if (input.push_z != 0) {
        push.Execute(*looked, domain::Vec3i{0, 0, input.push_z * step});
      } else if (input.push_forward != 0) {
        float fx = 0;
        float fy = 0;
        float fz = 0;
        camera.Forward(fx, fy, fz);
        domain::Vec3i delta = HorizontalGridStep(fx, fz, step);
        if (input.push_forward < 0) {
          delta = domain::Vec3i{-delta.x, -delta.y, -delta.z};
        }
        push.Execute(*looked, delta);
      } else if (input.push_strafe != 0) {
        float rx = 0;
        float ry = 0;
        float rz = 0;
        camera.Right(rx, ry, rz);
        domain::Vec3i delta = HorizontalGridStep(rx, rz, step);
        if (input.push_strafe < 0) {
          delta = domain::Vec3i{-delta.x, -delta.y, -delta.z};
        }
        push.Execute(*looked, delta);
      }
      push_accum -= 1.0f;
    }
    if (push_steps == max_push_steps) {
      push_accum = 0.0f;
    }

    fall_accum += kFallUnitsPerSecond * delta_time;
    int fall_steps = 0;
    while (fall_accum >= 1.0f && fall_steps < kMaxFallStepsPerFrame) {
      physics.Execute();
      fall_accum -= 1.0f;
      ++fall_steps;
    }
    if (fall_steps == kMaxFallStepsPerFrame) {
      fall_accum = 0.0f;
    }

    sync.Execute();

    const bool aiming = PickVoxel(store.GetWorld(), camera).has_value();
    host.SetAiming(aiming);

    if (!renderer.BeginFrame()) {
      host.PollEvents();
      last_time = host.TimeSeconds();
      continue;
    }
    renderer.Draw(camera.ViewProjection());
    std::vector<application::HudRect> overlay;
    if (host.ShowTouchHud()) {
      overlay = host.TouchHud();
    }
    const std::vector<application::HudRect> menu_rects = menu.Draw();
    overlay.insert(overlay.end(), menu_rects.begin(), menu_rects.end());
    renderer.DrawOverlay(overlay);
    renderer.EndFrame();
    host.PollEvents();
  }
}

}  // namespace glfw_learn::sandbox
