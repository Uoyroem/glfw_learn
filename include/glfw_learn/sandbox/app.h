#pragma once

#include <filesystem>

namespace glfw_learn::sandbox {

class App {
 public:
  explicit App(std::filesystem::path resources);
  void Run();

 private:
  std::filesystem::path resources_;
};

}  // namespace glfw_learn::sandbox
