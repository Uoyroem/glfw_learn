#pragma once

#include <vector>

#include "glfw_learn/application/ports.h"

namespace glfw_learn::adapters {

enum class PointerPhase { Down, Move, Up, Cancel };

struct PointerEvent {
  int id = 0;
  PointerPhase phase = PointerPhase::Down;
  float x = 0;
  float y = 0;
};

struct TouchSample {
  float move_x = 0;
  float move_y = 0;
  float move_z = 0;
  float look_dx = 0;
  float look_dy = 0;
  int push_forward = 0;
  int push_strafe = 0;
  int push_y = 0;
  int impact_force = 0;
};

struct TouchMetrics {
  static constexpr float kStickMaxX = 0.40f;
  static constexpr float kStickRadius = 0.16f;
  static constexpr float kFlyUpX = 0.84f;
  static constexpr float kFlyUpY = 0.58f;
  static constexpr float kFlyDownY = 0.76f;
  static constexpr float kFlyW = 0.13f;
  static constexpr float kFlyH = 0.14f;
  static constexpr float kPushW = 0.10f;
  static constexpr float kPushH = 0.14f;
  static constexpr float kPushLeftX = 0.56f;
  static constexpr float kPushRightX = 0.72f;
  static constexpr float kPushCenterX = 0.64f;
  static constexpr float kPushRowY = 0.70f;
  static constexpr float kPushForwardY = 0.54f;
  static constexpr float kPushBackY = 0.86f;
  static constexpr float kPushUpX = 0.44f;
  static constexpr float kPushUpY = 0.58f;
  static constexpr float kPushDownY = 0.76f;
  static constexpr float kImpactX = 0.30f;
  static constexpr float kImpactW = 0.08f;
  static constexpr float kImpactH = 0.10f;
  static constexpr float kImpact1Y = 0.58f;
  static constexpr float kImpact2Y = 0.70f;
  static constexpr float kImpact3Y = 0.82f;
};

class TouchControls {
 public:
  void Resize(float width, float height);
  void SetAiming(bool aiming);
  void Cancel();
  void Pointer(const PointerEvent& event);
  TouchSample Consume();
  std::vector<application::HudRect> Hud() const;

 private:
  enum class Control {
    None,
    Stick,
    Look,
    FlyUp,
    FlyDown,
    PushLeft,
    PushRight,
    PushForward,
    PushBack,
    PushUp,
    PushDown,
    Impact1,
    Impact2,
    Impact3
  };

  struct Button {
    Control control = Control::None;
    float x = 0;
    float y = 0;
    float w = 0;
    float h = 0;
  };

  struct ActivePointer {
    int id = 0;
    Control control = Control::None;
    float x = 0;
    float y = 0;
    float origin_x = 0;
    float origin_y = 0;
    float sent_x = 0;
    float sent_y = 0;
  };

  void Layout();
  static bool IsPush(Control control);
  Control Hit(float x, float y) const;
  ActivePointer* Find(Control control);
  const ActivePointer* Find(Control control) const;
  float StickRadius() const;
  application::HudRect ToHud(float x, float y, float w, float h, float r,
                             float g, float b, float a) const;

  float width_ = 0;
  float height_ = 0;
  bool aiming_ = false;
  int push_forward_ = 0;
  int push_strafe_ = 0;
  int push_y_ = 0;
  std::vector<Button> buttons_;
  std::vector<ActivePointer> pointers_;
};

}  // namespace glfw_learn::adapters
