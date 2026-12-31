#pragma once

#include <functional>

#include <android_native_app_glue.h>

#include "glfw_learn/adapters/platform/touch_controls.h"
#include "glfw_learn/sandbox/session.h"

namespace glfw_learn::sandbox {

class AndroidSessionHost final : public ISessionHost {
 public:
  explicit AndroidSessionHost(android_app* app);

  void SetOnWindowClosed(std::function<void()> callback);
  void Rearm();
  void HandleCommand(int32_t command);
  int HandleInput(const AInputEvent* event);

  bool ShouldClose() const override;
  bool CanDraw() const override;
  void PollEvents() override;
  float TimeSeconds() const override;
  int Width() const override;
  int Height() const override;
  FrameInput SampleInput() override;
  UiInput SampleUi() override;
  void SetAiming(bool aiming) override;
  void SetMenuOpen(bool open) override;
  void RequestClose() override;
  bool WantsExit() const { return exit_requested_; }
  bool ShowTouchHud() const override;
  std::vector<application::HudRect> TouchHud() const override;

 private:
  void SyncSize();

  android_app* app_ = nullptr;
  adapters::TouchControls touch_;
  std::function<void()> on_window_closed_;
  bool stop_ = false;
  bool exit_requested_ = false;
  bool active_ = false;
  bool menu_open_ = false;
  bool ui_down_ = false;
  bool ui_was_down_ = false;
  float ui_x_ = 0;
  float ui_y_ = 0;
  int width_ = 0;
  int height_ = 0;
};

}  // namespace glfw_learn::sandbox
