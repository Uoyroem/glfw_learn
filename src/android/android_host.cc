#include "android/android_host.h"

#include <android/native_activity.h>
#include <android/native_window.h>

#include "glfw_learn/ui/menu.h"

#include <ctime>

namespace glfw_learn::sandbox {
namespace {

adapters::PointerPhase PhaseOf(int32_t action) {
  switch (action) {
    case AMOTION_EVENT_ACTION_DOWN:
    case AMOTION_EVENT_ACTION_POINTER_DOWN:
      return adapters::PointerPhase::Down;
    case AMOTION_EVENT_ACTION_UP:
    case AMOTION_EVENT_ACTION_POINTER_UP:
      return adapters::PointerPhase::Up;
    case AMOTION_EVENT_ACTION_CANCEL:
      return adapters::PointerPhase::Cancel;
    default:
      return adapters::PointerPhase::Move;
  }
}

}  // namespace

AndroidSessionHost::AndroidSessionHost(android_app* app) : app_(app) {}

void AndroidSessionHost::SetOnWindowClosed(std::function<void()> callback) {
  on_window_closed_ = std::move(callback);
}

void AndroidSessionHost::Rearm() { stop_ = false; }

void AndroidSessionHost::HandleCommand(int32_t command) {
  switch (command) {
    case APP_CMD_RESUME:
    case APP_CMD_GAINED_FOCUS:
    case APP_CMD_INIT_WINDOW:
      active_ = true;
      break;
    case APP_CMD_PAUSE:
    case APP_CMD_LOST_FOCUS:
      active_ = false;
      break;
    case APP_CMD_TERM_WINDOW:
      if (on_window_closed_) {
        on_window_closed_();
      }
      active_ = false;
      stop_ = true;
      break;
    case APP_CMD_DESTROY:
      stop_ = true;
      break;
    default:
      break;
  }
}

int AndroidSessionHost::HandleInput(const AInputEvent* event) {
  if (AInputEvent_getType(event) != AINPUT_EVENT_TYPE_MOTION) {
    return 0;
  }
  SyncSize();

  const int32_t action = AMotionEvent_getAction(event);
  const int32_t masked = action & AMOTION_EVENT_ACTION_MASK;
  const int32_t index =
      (action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >>
      AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
  const adapters::PointerPhase phase = PhaseOf(masked);

  auto emit = [&](int pointer_index, adapters::PointerPhase pointer_phase) {
    adapters::PointerEvent pointer;
    pointer.id = static_cast<int>(AMotionEvent_getPointerId(event, pointer_index));
    pointer.phase = pointer_phase;
    pointer.x = AMotionEvent_getX(event, pointer_index);
    pointer.y = AMotionEvent_getY(event, pointer_index);
    ui_x_ = pointer.x;
    ui_y_ = pointer.y;
    if (pointer_phase == adapters::PointerPhase::Down) {
      ui_down_ = true;
    } else if (pointer_phase == adapters::PointerPhase::Up ||
               pointer_phase == adapters::PointerPhase::Cancel) {
      ui_down_ = false;
    }
    const float nx = width_ > 0 ? pointer.x / static_cast<float>(width_) : 0.0f;
    const float ny = height_ > 0 ? pointer.y / static_cast<float>(height_) : 0.0f;
    if (menu_open_ || ui::MenuButtonContains(nx, ny)) {
      return;
    }
    touch_.Pointer(pointer);
  };

  if (masked == AMOTION_EVENT_ACTION_MOVE) {
    const int count = static_cast<int>(AMotionEvent_getPointerCount(event));
    for (int i = 0; i < count; ++i) {
      emit(i, adapters::PointerPhase::Move);
    }
  } else if (masked == AMOTION_EVENT_ACTION_CANCEL) {
    const int count = static_cast<int>(AMotionEvent_getPointerCount(event));
    for (int i = 0; i < count; ++i) {
      emit(i, adapters::PointerPhase::Cancel);
    }
  } else {
    emit(static_cast<int>(index), phase);
  }
  return 1;
}

bool AndroidSessionHost::ShouldClose() const {
  return stop_ || app_->destroyRequested != 0;
}

bool AndroidSessionHost::CanDraw() const {
  return !ShouldClose() && active_ && app_->window != nullptr;
}

void AndroidSessionHost::PollEvents() {
  SyncSize();
  int events = 0;
  android_poll_source* source = nullptr;
  const int timeout = CanDraw() ? 0 : -1;
  if (ALooper_pollAll(timeout, nullptr, &events, reinterpret_cast<void**>(&source)) >=
      0) {
    if (source != nullptr) {
      source->process(app_, source);
    }
  }
  while (ALooper_pollAll(0, nullptr, &events, reinterpret_cast<void**>(&source)) >=
         0) {
    if (source != nullptr) {
      source->process(app_, source);
    }
  }
}

float AndroidSessionHost::TimeSeconds() const {
  timespec time{};
  clock_gettime(CLOCK_MONOTONIC, &time);
  return static_cast<float>(time.tv_sec) +
         static_cast<float>(time.tv_nsec) * 1.0e-9f;
}

void AndroidSessionHost::SyncSize() {
  if (app_->window == nullptr) {
    return;
  }
  const int width = ANativeWindow_getWidth(app_->window);
  const int height = ANativeWindow_getHeight(app_->window);
  if (width != width_ || height != height_) {
    width_ = width;
    height_ = height;
    touch_.Resize(static_cast<float>(width), static_cast<float>(height));
  }
}

int AndroidSessionHost::Width() const { return width_; }

int AndroidSessionHost::Height() const { return height_; }

UiInput AndroidSessionHost::SampleUi() {
  SyncSize();
  UiInput ui;
  ui.x = ui_x_;
  ui.y = ui_y_;
  ui.pressed = ui_down_ && !ui_was_down_;
  ui_was_down_ = ui_down_;
  return ui;
}

void AndroidSessionHost::RequestClose() {
  exit_requested_ = true;
  stop_ = true;
  if (app_ != nullptr && app_->activity != nullptr) {
    ANativeActivity_finish(app_->activity);
  }
}

void AndroidSessionHost::SetMenuOpen(bool open) {
  if (menu_open_ == open) {
    return;
  }
  menu_open_ = open;
  if (open) {
    touch_.Cancel();
  }
}

FrameInput AndroidSessionHost::SampleInput() {
  SyncSize();
  if (menu_open_) {
    return {};
  }
  const adapters::TouchSample sample = touch_.Consume();
  FrameInput input;
  input.move_x = sample.move_x;
  input.move_y = sample.move_y;
  input.move_z = sample.move_z;
  input.look_dx = sample.look_dx;
  input.look_dy = sample.look_dy;
  input.push_forward = sample.push_forward;
  input.push_strafe = sample.push_strafe;
  input.push_y = sample.push_y;
  input.impact_force = sample.impact_force;
  return input;
}

void AndroidSessionHost::SetAiming(bool aiming) { touch_.SetAiming(aiming); }

bool AndroidSessionHost::ShowTouchHud() const { return !menu_open_; }

std::vector<application::HudRect> AndroidSessionHost::TouchHud() const {
  return touch_.Hud();
}

}  // namespace glfw_learn::sandbox
