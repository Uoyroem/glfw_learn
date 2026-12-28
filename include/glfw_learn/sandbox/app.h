#pragma once

#include <filesystem>

#include "glfw_learn/adapters/platform/glfw_window.h"

namespace glfw_learn::sandbox {

class App {
 public:
  App(std::filesystem::path resources, adapters::GraphicsApi api);
  void Run();

 private:
  std::filesystem::path resources_;
  adapters::GraphicsApi api_;
};

}  // namespace glfw_learn::sandbox
