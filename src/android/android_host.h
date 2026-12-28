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
  void SetAiming(bool aiming) override;
  bool ShowTouchHud() const override;
  std::vector<application::HudRect> TouchHud() const override;

 private:
  void SyncSize();

  android_app* app_ = nullptr;
  adapters::TouchControls touch_;
  std::function<void()> on_window_closed_;
  bool stop_ = false;
  bool active_ = false;
  int width_ = 0;
  int height_ = 0;
};

}  // namespace glfw_learn::sandbox
