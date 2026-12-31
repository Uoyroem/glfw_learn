#include "glfw_learn/adapters/platform/glfw_window.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <iostream>
#include <stdexcept>

#if defined(GLFW_LEARN_HAS_OPENGL)
#include <glad/gl.h>
#endif

namespace glfw_learn::adapters {
namespace {

#if defined(GLFW_LEARN_HAS_OPENGL)
void OpenGLDebugCallback(GLenum, GLenum, GLuint, GLenum, GLsizei,
                         const GLchar* message, const void*) {
  std::cerr << message << '\n';
}
#endif

}  // namespace

GlfwWindow::GlfwWindow(const std::string& title, int width, int height,
                       GraphicsApi api)
    : api_(api) {
  if (!glfwInit()) {
    throw std::runtime_error("Failed to initialize GLFW");
  }

  glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
  if (api_ == GraphicsApi::Vulkan) {
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
  } else {
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
  }

  window_ = glfwCreateWindow(width, height, title.c_str(), nullptr, nullptr);
  if (window_ == nullptr) {
    glfwTerminate();
    throw std::runtime_error("Failed to create GLFW window");
  }

  glfwSetInputMode(window_, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
  glfwSetWindowUserPointer(window_, this);
  glfwSetMouseButtonCallback(
      window_, [](GLFWwindow* window, int button, int action, int) {
        auto* self = static_cast<GlfwWindow*>(glfwGetWindowUserPointer(window));
        if (self != nullptr && button == GLFW_MOUSE_BUTTON_LEFT &&
            action == GLFW_PRESS) {
          self->mouse_click_ = true;
        }
      });
  glfwSetKeyCallback(window_, [](GLFWwindow* window, int key, int, int action, int) {
    auto* self = static_cast<GlfwWindow*>(glfwGetWindowUserPointer(window));
    if (self != nullptr && key == GLFW_KEY_ESCAPE && action == GLFW_PRESS) {
      self->escape_press_ = true;
    }
  });

#if defined(GLFW_LEARN_HAS_OPENGL)
  if (api_ == GraphicsApi::OpenGL) {
    glfwMakeContextCurrent(window_);
    if (!gladLoadGL(glfwGetProcAddress)) {
      throw std::runtime_error("Failed to load OpenGL");
    }

    glEnable(GL_DEBUG_OUTPUT);
    glDebugMessageCallback(OpenGLDebugCallback, nullptr);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);

    int framebuffer_width = 0;
    int framebuffer_height = 0;
    glfwGetFramebufferSize(window_, &framebuffer_width, &framebuffer_height);
    glViewport(0, 0, framebuffer_width, framebuffer_height);
    glClearColor(0.08f, 0.09f, 0.11f, 1.0f);
  }
#endif
}

GlfwWindow::~GlfwWindow() {
  if (window_ != nullptr) {
    glfwDestroyWindow(window_);
  }
  glfwTerminate();
}

bool GlfwWindow::ShouldClose() const {
  return glfwWindowShouldClose(window_);
}

void GlfwWindow::RequestClose() { glfwSetWindowShouldClose(window_, GLFW_TRUE); }

void GlfwWindow::PollEvents() const { glfwPollEvents(); }

bool GlfwWindow::KeyPressed(int key) const {
  return glfwGetKey(window_, key) == GLFW_PRESS;
}

bool GlfwWindow::MousePressed(int button) const {
  return glfwGetMouseButton(window_, button) == GLFW_PRESS;
}

bool GlfwWindow::ConsumeMouseClick() {
  const bool clicked = mouse_click_;
  mouse_click_ = false;
  return clicked;
}

bool GlfwWindow::ConsumeEscape() {
  const bool pressed = escape_press_;
  escape_press_ = false;
  return pressed;
}

void GlfwWindow::SetCursorCaptured(bool captured) {
  glfwSetInputMode(window_, GLFW_CURSOR,
                   captured ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
}

void GlfwWindow::CursorPosition(float& x, float& y) const {
  double cursor_x = 0;
  double cursor_y = 0;
  glfwGetCursorPos(window_, &cursor_x, &cursor_y);
  x = static_cast<float>(cursor_x);
  y = static_cast<float>(cursor_y);
}

float GlfwWindow::TimeSeconds() const {
  return static_cast<float>(glfwGetTime());
}

int GlfwWindow::WindowWidth() const {
  int width = 0;
  int height = 0;
  glfwGetWindowSize(window_, &width, &height);
  return width;
}

int GlfwWindow::WindowHeight() const {
  int width = 0;
  int height = 0;
  glfwGetWindowSize(window_, &width, &height);
  return height;
}

int GlfwWindow::FramebufferWidth() const {
  int width = 0;
  int height = 0;
  glfwGetFramebufferSize(window_, &width, &height);
  return width;
}

int GlfwWindow::FramebufferHeight() const {
  int width = 0;
  int height = 0;
  glfwGetFramebufferSize(window_, &width, &height);
  return height;
}

std::filesystem::path ResourcesDirectory(const char* argv0) {
  return std::filesystem::path(argv0).parent_path() / "resources";
}

}  // namespace glfw_learn::adapters
