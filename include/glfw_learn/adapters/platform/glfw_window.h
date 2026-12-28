#pragma once

#include <filesystem>
#include <string>

struct GLFWwindow;

namespace glfw_learn::adapters {

class GlfwWindow {
 public:
  GlfwWindow(const std::string& title, int width, int height);
  ~GlfwWindow();

  GlfwWindow(const GlfwWindow&) = delete;
  GlfwWindow& operator=(const GlfwWindow&) = delete;

  bool ShouldClose() const;
  void PollEvents() const;
  void SwapBuffers() const;
  bool KeyPressed(int key) const;
  void CursorPosition(float& x, float& y) const;
  float TimeSeconds() const;
  int FramebufferWidth() const;
  int FramebufferHeight() const;
  GLFWwindow* Handle() const { return window_; }

 private:
  GLFWwindow* window_ = nullptr;
};

std::filesystem::path ResourcesDirectory(const char* argv0);

}  // namespace glfw_learn::adapters
