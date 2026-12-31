#include "glfw_learn/sandbox/glfw_host.h"

#include <algorithm>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

namespace glfw_learn::sandbox {

GlfwSessionHost::GlfwSessionHost(adapters::GlfwWindow& window) : window_(window) {
  window_.CursorPosition(last_mouse_x_, last_mouse_y_);
}

bool GlfwSessionHost::ShouldClose() const { return window_.ShouldClose(); }

bool GlfwSessionHost::CanDraw() const { return true; }

void GlfwSessionHost::PollEvents() { window_.PollEvents(); }

float GlfwSessionHost::TimeSeconds() const { return window_.TimeSeconds(); }

int GlfwSessionHost::Width() const { return window_.FramebufferWidth(); }

int GlfwSessionHost::Height() const { return window_.FramebufferHeight(); }

UiInput GlfwSessionHost::SampleUi() {
  UiInput ui;
  float cursor_x = 0;
  float cursor_y = 0;
  window_.CursorPosition(cursor_x, cursor_y);
  const int window_w = std::max(window_.WindowWidth(), 1);
  const int window_h = std::max(window_.WindowHeight(), 1);
  ui.x = cursor_x * static_cast<float>(window_.FramebufferWidth()) /
         static_cast<float>(window_w);
  ui.y = cursor_y * static_cast<float>(window_.FramebufferHeight()) /
         static_cast<float>(window_h);
  ui.pressed = window_.ConsumeMouseClick();
  ui.toggle = window_.ConsumeEscape();
  return ui;
}

void GlfwSessionHost::RequestClose() { window_.RequestClose(); }

void GlfwSessionHost::SetMenuOpen(bool open) {
  if (menu_open_ == open) {
    return;
  }
  menu_open_ = open;
  window_.SetCursorCaptured(!open);
  window_.CursorPosition(last_mouse_x_, last_mouse_y_);
}

bool GlfwSessionHost::ShowTouchHud() const { return false; }

std::vector<application::HudRect> GlfwSessionHost::TouchHud() const { return {}; }

bool GlfwSessionHost::Edge(bool& held, bool down) {
  const bool edge = down && !held;
  held = down;
  return edge;
}

FrameInput GlfwSessionHost::SampleInput() {
  FrameInput input;
  if (menu_open_) {
    window_.CursorPosition(last_mouse_x_, last_mouse_y_);
    return input;
  }
  input.move_x = static_cast<float>(window_.KeyPressed(GLFW_KEY_D) -
                                    window_.KeyPressed(GLFW_KEY_A));
  input.move_y = static_cast<float>(window_.KeyPressed(GLFW_KEY_SPACE) -
                                    window_.KeyPressed(GLFW_KEY_LEFT_SHIFT));
  input.move_z = static_cast<float>(window_.KeyPressed(GLFW_KEY_W) -
                                    window_.KeyPressed(GLFW_KEY_S));

  float mouse_x = 0;
  float mouse_y = 0;
  window_.CursorPosition(mouse_x, mouse_y);
  input.look_dx = mouse_x - last_mouse_x_;
  input.look_dy = last_mouse_y_ - mouse_y;
  last_mouse_x_ = mouse_x;
  last_mouse_y_ = mouse_y;
  input.paint = window_.KeyPressed(GLFW_KEY_R);

  input.push_x = static_cast<int>(window_.KeyPressed(GLFW_KEY_RIGHT)) -
                 static_cast<int>(window_.KeyPressed(GLFW_KEY_LEFT));
  input.push_z = static_cast<int>(window_.KeyPressed(GLFW_KEY_DOWN)) -
                 static_cast<int>(window_.KeyPressed(GLFW_KEY_UP));
  input.push_y = static_cast<int>(window_.KeyPressed(GLFW_KEY_PAGE_UP)) -
                 static_cast<int>(window_.KeyPressed(GLFW_KEY_PAGE_DOWN));
  if (window_.KeyPressed(GLFW_KEY_3)) {
    input.impact_force = 3;
  } else if (window_.KeyPressed(GLFW_KEY_2)) {
    input.impact_force = 2;
  } else if (window_.KeyPressed(GLFW_KEY_1)) {
    input.impact_force = 1;
  }
  return input;
}

}  // namespace glfw_learn::sandbox
