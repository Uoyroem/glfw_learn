#pragma once

#include <filesystem>
#include <string>

struct GLFWwindow;

namespace glfw_learn::adapters {

enum class GraphicsApi { OpenGL, Vulkan };

class GlfwWindow {
 public:
  GlfwWindow(const std::string& title, int width, int height, GraphicsApi api);
  ~GlfwWindow();

  GlfwWindow(const GlfwWindow&) = delete;
  GlfwWindow& operator=(const GlfwWindow&) = delete;

  bool ShouldClose() const;
  void PollEvents() const;
  bool KeyPressed(int key) const;
  void CursorPosition(float& x, float& y) const;
  float TimeSeconds() const;
  int FramebufferWidth() const;
  int FramebufferHeight() const;
  GraphicsApi Api() const { return api_; }
  GLFWwindow* Handle() const { return window_; }

 private:
  GLFWwindow* window_ = nullptr;
  GraphicsApi api_ = GraphicsApi::OpenGL;
};

std::filesystem::path ResourcesDirectory(const char* argv0);

}  // namespace glfw_learn::adapters
