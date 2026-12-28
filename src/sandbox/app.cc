#include "glfw_learn/sandbox/app.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <cmath>
#include <memory>
#include <optional>
#include <stdexcept>

#include "glfw_learn/adapters/memory/memory_world_store.h"
#include "glfw_learn/adapters/mesh/naive_mesher.h"
#include "glfw_learn/adapters/platform/resource_loader.h"
#include "glfw_learn/adapters/render/gl_section_cache.h"
#include "glfw_learn/adapters/sections/section_index.h"
#include "glfw_learn/application/usecases.h"
#include "glfw_learn/domain/world.h"
#include "glfw_learn/sandbox/camera.h"

#if defined(GLFW_LEARN_HAS_VULKAN)
#include "glfw_learn/adapters/render/vulkan_section_cache.h"
#endif

namespace glfw_learn::sandbox {
namespace {

constexpr float kPhysicsStepSeconds = 0.08f;
constexpr float kPickDistance = 80.0f;
constexpr float kPickStride = 0.2f;

struct KeyEdge {
  bool held = false;

  bool Pressed(bool down) {
    const bool edge = down && !held;
    held = down;
    return edge;
  }
};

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

App::App(std::filesystem::path resources, adapters::GraphicsApi api)
    : resources_(std::move(resources)), api_(api) {}

void App::Run() {
  adapters::GlfwWindow window("glfw_learn", 1280, 720, api_);
  adapters::ResourceLoader resources(resources_);
  adapters::MemoryWorldStore store;
  adapters::SectionIndex sections;
  adapters::NaiveMesher mesher;

  std::unique_ptr<application::IGpuCache> gpu_cache;
  application::IRenderer* renderer = nullptr;
  std::unique_ptr<adapters::GlSectionCache> gl_gpu;
#if defined(GLFW_LEARN_HAS_VULKAN)
  std::unique_ptr<adapters::VulkanSectionCache> vk_gpu;
#endif

  if (api_ == adapters::GraphicsApi::Vulkan) {
#if defined(GLFW_LEARN_HAS_VULKAN)
    vk_gpu = std::make_unique<adapters::VulkanSectionCache>(window.Handle(),
                                                            resources);
    renderer = vk_gpu.get();
#else
    throw std::runtime_error("Vulkan adapter was not built");
#endif
  } else {
    gl_gpu = std::make_unique<adapters::GlSectionCache>(window.Handle(),
                                                        resources);
    renderer = gl_gpu.get();
  }

  application::IGpuCache& gpu =
      api_ == adapters::GraphicsApi::Vulkan
#if defined(GLFW_LEARN_HAS_VULKAN)
          ? static_cast<application::IGpuCache&>(*vk_gpu)
#else
          ? static_cast<application::IGpuCache&>(*gl_gpu)
#endif
          : static_cast<application::IGpuCache&>(*gl_gpu);

  application::CreateDemoWorld(store).Execute();
  application::SyncPresentation sync(store, sections, mesher, gpu);
  application::PaintVoxelFace paint(store);
  application::PushVoxel push(store);
  application::StepVoxelPhysics physics(store);

  const float aspect = static_cast<float>(window.FramebufferWidth()) /
                       static_cast<float>(window.FramebufferHeight());
  Camera camera(aspect, 12.0f, 0.12f);

  float last_time = window.TimeSeconds();
  float last_mouse_x = 0;
  float last_mouse_y = 0;
  window.CursorPosition(last_mouse_x, last_mouse_y);
  bool painted = false;
  float physics_accum = 0.0f;
  KeyEdge push_left;
  KeyEdge push_right;
  KeyEdge push_forward;
  KeyEdge push_back;
  KeyEdge push_up;
  KeyEdge push_down;

  while (!window.ShouldClose()) {
    const float now = window.TimeSeconds();
    const float delta_time = now - last_time;
    last_time = now;

    const float move_x = static_cast<float>(window.KeyPressed(GLFW_KEY_D) -
                                            window.KeyPressed(GLFW_KEY_A));
    const float move_y = static_cast<float>(window.KeyPressed(GLFW_KEY_SPACE) -
                                            window.KeyPressed(GLFW_KEY_LEFT_SHIFT));
    const float move_z = static_cast<float>(window.KeyPressed(GLFW_KEY_W) -
                                            window.KeyPressed(GLFW_KEY_S));

    float mouse_x = 0;
    float mouse_y = 0;
    window.CursorPosition(mouse_x, mouse_y);
    const float mouse_dx = mouse_x - last_mouse_x;
    const float mouse_dy = last_mouse_y - mouse_y;
    last_mouse_x = mouse_x;
    last_mouse_y = mouse_y;

    camera.Update(delta_time, move_x, move_y, move_z, mouse_dx, mouse_dy);

    if (!painted && window.KeyPressed(GLFW_KEY_R)) {
      domain::FaceProps props;
      props.r = 220;
      props.g = 40;
      props.b = 40;
      paint.Execute(1, domain::FaceDir::Top, props);
      painted = true;
    }

    const std::optional<domain::VoxelId> looked =
        PickVoxel(store.GetWorld(), camera);
    if (looked.has_value()) {
      if (push_left.Pressed(window.KeyPressed(GLFW_KEY_LEFT))) {
        push.Execute(*looked, domain::Vec3i{-domain::kGridStep, 0, 0});
      }
      if (push_right.Pressed(window.KeyPressed(GLFW_KEY_RIGHT))) {
        push.Execute(*looked, domain::Vec3i{domain::kGridStep, 0, 0});
      }
      if (push_forward.Pressed(window.KeyPressed(GLFW_KEY_UP))) {
        push.Execute(*looked, domain::Vec3i{0, 0, -domain::kGridStep});
      }
      if (push_back.Pressed(window.KeyPressed(GLFW_KEY_DOWN))) {
        push.Execute(*looked, domain::Vec3i{0, 0, domain::kGridStep});
      }
      if (push_up.Pressed(window.KeyPressed(GLFW_KEY_PAGE_UP))) {
        push.Execute(*looked, domain::Vec3i{0, domain::kGridStep, 0});
      }
      if (push_down.Pressed(window.KeyPressed(GLFW_KEY_PAGE_DOWN))) {
        push.Execute(*looked, domain::Vec3i{0, -domain::kGridStep, 0});
      }
    } else {
      push_left.Pressed(window.KeyPressed(GLFW_KEY_LEFT));
      push_right.Pressed(window.KeyPressed(GLFW_KEY_RIGHT));
      push_forward.Pressed(window.KeyPressed(GLFW_KEY_UP));
      push_back.Pressed(window.KeyPressed(GLFW_KEY_DOWN));
      push_up.Pressed(window.KeyPressed(GLFW_KEY_PAGE_UP));
      push_down.Pressed(window.KeyPressed(GLFW_KEY_PAGE_DOWN));
    }

    physics_accum += delta_time;
    while (physics_accum >= kPhysicsStepSeconds) {
      physics.Execute();
      physics_accum -= kPhysicsStepSeconds;
    }

    sync.Execute();

    renderer->BeginFrame();
    renderer->Draw(camera.ViewProjection());
    renderer->EndFrame();
    window.PollEvents();
  }
}

}  // namespace glfw_learn::sandbox
