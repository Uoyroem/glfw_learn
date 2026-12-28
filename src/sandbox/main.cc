#include "glfw_learn/adapters/platform/glfw_window.h"
#include "glfw_learn/sandbox/app.h"

int main(int argc, char** argv) {
  const char* argv0 = argc > 0 ? argv[0] : "glfw_learn";
  glfw_learn::sandbox::App app(
      glfw_learn::adapters::ResourcesDirectory(argv0));
  app.Run();
  return 0;
}
