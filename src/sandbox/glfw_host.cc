#include "glfw_learn/sandbox/glfw_host.h"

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

bool GlfwSessionHost::ShowTouchHud() const { return false; }

std::vector<application::HudRect> GlfwSessionHost::TouchHud() const { return {}; }

bool GlfwSessionHost::Edge(bool& held, bool down) {
  const bool edge = down && !held;
  held = down;
  return edge;
}

FrameInput GlfwSessionHost::SampleInput() {
  FrameInput input;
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

  if (Edge(push_left_, window_.KeyPressed(GLFW_KEY_LEFT))) {
    input.push_x = -1;
  }
  if (Edge(push_right_, window_.KeyPressed(GLFW_KEY_RIGHT))) {
    input.push_x = 1;
  }
  if (Edge(push_forward_, window_.KeyPressed(GLFW_KEY_UP))) {
    input.push_z = -1;
  }
  if (Edge(push_back_, window_.KeyPressed(GLFW_KEY_DOWN))) {
    input.push_z = 1;
  }
  if (Edge(push_up_, window_.KeyPressed(GLFW_KEY_PAGE_UP))) {
    input.push_y = 1;
  }
  if (Edge(push_down_, window_.KeyPressed(GLFW_KEY_PAGE_DOWN))) {
    input.push_y = -1;
  }
  return input;
}

}  // namespace glfw_learn::sandbox
