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
  void RequestClose();
  void PollEvents() const;
  bool KeyPressed(int key) const;
  bool MousePressed(int button) const;
  bool ConsumeMouseClick();
  bool ConsumeEscape();
  void SetCursorCaptured(bool captured);
  void CursorPosition(float& x, float& y) const;
  int WindowWidth() const;
  int WindowHeight() const;
  float TimeSeconds() const;
  int FramebufferWidth() const;
  int FramebufferHeight() const;
  GraphicsApi Api() const { return api_; }
  GLFWwindow* Handle() const { return window_; }

 private:
  GLFWwindow* window_ = nullptr;
  GraphicsApi api_ = GraphicsApi::OpenGL;
  bool mouse_click_ = false;
  bool escape_press_ = false;
};

std::filesystem::path ResourcesDirectory(const char* argv0);

}  // namespace glfw_learn::adapters
