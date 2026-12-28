#include "glfw_learn/sandbox/app.h"

#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include "glfw_learn/adapters/memory/memory_world_store.h"
#include "glfw_learn/adapters/mesh/naive_mesher.h"
#include "glfw_learn/adapters/platform/glfw_window.h"
#include "glfw_learn/adapters/platform/resource_loader.h"
#include "glfw_learn/adapters/render/gl_section_cache.h"
#include "glfw_learn/adapters/sections/section_index.h"
#include "glfw_learn/application/usecases.h"
#include "glfw_learn/sandbox/camera.h"

namespace glfw_learn::sandbox {

App::App(std::filesystem::path resources) : resources_(std::move(resources)) {}

void App::Run() {
  adapters::GlfwWindow window("glfw_learn", 1280, 720);
  adapters::ResourceLoader resources(resources_);
  adapters::MemoryWorldStore store;
  adapters::SectionIndex sections;
  adapters::NaiveMesher mesher;
  adapters::GlSectionCache gpu(resources);

  application::CreateDemoWorld(store).Execute();
  application::SyncPresentation sync(store, sections, mesher, gpu);
  application::PaintVoxelFace paint(store);

  const float aspect = static_cast<float>(window.FramebufferWidth()) /
                       static_cast<float>(window.FramebufferHeight());
  Camera camera(aspect, 12.0f, 0.12f);

  float last_time = window.TimeSeconds();
  float last_mouse_x = 0;
  float last_mouse_y = 0;
  window.CursorPosition(last_mouse_x, last_mouse_y);
  bool painted = false;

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

    sync.Execute();

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    gpu.Draw(camera.ViewProjection());
    window.SwapBuffers();
    window.PollEvents();
  }
}

}  // namespace glfw_learn::sandbox
