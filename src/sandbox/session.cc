#include "glfw_learn/sandbox/session.h"

#include <algorithm>
#include <cmath>
#include <optional>

#include "glfw_learn/application/usecases.h"
#include "glfw_learn/domain/world.h"
#include "glfw_learn/sandbox/camera.h"
#include "glfw_learn/sandbox/push_direction.h"

namespace glfw_learn::sandbox {
namespace {

constexpr float kPickDistance = 80000.0f;
constexpr float kPickStride = 64.0f;
constexpr float kPushUnitsPerSecond = 2048.0f;
constexpr float kFallUnitsPerSecond = 4096.0f;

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

  for (float t = 0.0f; t <= kPickDistance; t += kPickStride) {
    const domain::Vec3i cell{static_cast<int>(std::floor(px + fx * t)),
                             static_cast<int>(std::floor(py + fy * t)),
                             static_cast<int>(std::floor(pz + fz * t))};
    if (const domain::Voxel* voxel = world.OccupantAt(cell)) {
      return voxel->id;
    }
  }
  return std::nullopt;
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
  application::StepVoxelPhysics physics(store);

  const int initial_height = host.Height() > 0 ? host.Height() : 1;
  const float aspect = static_cast<float>(std::max(host.Width(), 1)) /
                       static_cast<float>(initial_height);
  Camera camera(aspect, 12.0f, 0.12f);

  float last_time = host.TimeSeconds();
  bool painted = false;
  float push_accum = 0.0f;
  float fall_accum = 0.0f;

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
    const FrameInput input = host.SampleInput();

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
    const bool pushing = looked.has_value() &&
                         (input.push_x != 0 || input.push_y != 0 ||
                          input.push_z != 0 || input.push_forward != 0 ||
                          input.push_strafe != 0);
    if (pushing) {
      push_accum += kPushUnitsPerSecond * delta_time;
    } else {
      push_accum = 0.0f;
    }
    while (looked.has_value() && push_accum >= 1.0f) {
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

    fall_accum += kFallUnitsPerSecond * delta_time;
    while (fall_accum >= 1.0f) {
      physics.Execute();
      fall_accum -= 1.0f;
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
    if (host.ShowTouchHud()) {
      renderer.DrawOverlay(host.TouchHud());
    }
    renderer.EndFrame();
    host.PollEvents();
  }
}

}  // namespace glfw_learn::sandbox
