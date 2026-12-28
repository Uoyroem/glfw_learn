#include <cstring>
#include <stdexcept>

#include "glfw_learn/adapters/platform/glfw_window.h"
#include "glfw_learn/sandbox/app.h"

int main(int argc, char** argv) {
  const char* argv0 = argc > 0 ? argv[0] : "glfw_learn";
  auto api = glfw_learn::adapters::GraphicsApi::OpenGL;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--vulkan") == 0) {
      api = glfw_learn::adapters::GraphicsApi::Vulkan;
    }
  }

  glfw_learn::sandbox::App app(
      glfw_learn::adapters::ResourcesDirectory(argv0), api);
  app.Run();
  return 0;
}
