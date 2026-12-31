#pragma once

#include "glfw_learn/adapters/platform/glfw_window.h"
#include "glfw_learn/sandbox/session.h"

namespace glfw_learn::sandbox {

class GlfwSessionHost final : public ISessionHost {
 public:
  explicit GlfwSessionHost(adapters::GlfwWindow& window);

  bool ShouldClose() const override;
  bool CanDraw() const override;
  void PollEvents() override;
  float TimeSeconds() const override;
  int Width() const override;
  int Height() const override;
  FrameInput SampleInput() override;
  UiInput SampleUi() override;
  void SetMenuOpen(bool open) override;
  void RequestClose() override;
  bool ShowTouchHud() const override;
  std::vector<application::HudRect> TouchHud() const override;

 private:
  static bool Edge(bool& held, bool down);

  adapters::GlfwWindow& window_;
  float last_mouse_x_ = 0;
  float last_mouse_y_ = 0;
  bool push_left_ = false;
  bool push_right_ = false;
  bool push_forward_ = false;
  bool push_back_ = false;
  bool push_up_ = false;
  bool push_down_ = false;
  bool menu_open_ = false;
};

}  // namespace glfw_learn::sandbox
