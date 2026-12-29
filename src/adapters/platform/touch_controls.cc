#include "glfw_learn/adapters/platform/touch_controls.h"

#include <algorithm>
#include <cmath>

namespace glfw_learn::adapters {

void TouchControls::Resize(float width, float height) {
  if (width == width_ && height == height_) {
    return;
  }
  width_ = width;
  height_ = height;
  pointers_.clear();
  Layout();
}

void TouchControls::Cancel() { pointers_.clear(); }

void TouchControls::SetAiming(bool aiming) {
  if (aiming_ == aiming) {
    return;
  }
  aiming_ = aiming;
  Layout();
  pointers_.erase(std::remove_if(pointers_.begin(), pointers_.end(),
                                 [this](const ActivePointer& pointer) {
                                   return IsPush(pointer.control) && !aiming_;
                                 }),
                  pointers_.end());
}

void TouchControls::Pointer(const PointerEvent& event) {
  if (width_ <= 0.0f || height_ <= 0.0f) {
    return;
  }

  if (event.phase == PointerPhase::Down) {
    Control control = Hit(event.x, event.y);
    if (control == Control::None) {
      control = event.x < width_ * TouchMetrics::kStickMaxX ? Control::Stick
                                                            : Control::Look;
    }
    if ((control == Control::Stick || control == Control::Look) &&
        Find(control) != nullptr) {
      return;
    }
    (void)IsPush(control);
    ActivePointer pointer;
    pointer.id = event.id;
    pointer.control = control;
    pointer.x = event.x;
    pointer.y = event.y;
    pointer.origin_x = event.x;
    pointer.origin_y = event.y;
    pointer.sent_x = event.x;
    pointer.sent_y = event.y;
    pointers_.push_back(pointer);
    return;
  }

  if (event.phase == PointerPhase::Move) {
    for (ActivePointer& pointer : pointers_) {
      if (pointer.id == event.id) {
        pointer.x = event.x;
        pointer.y = event.y;
        return;
      }
    }
    return;
  }

  pointers_.erase(std::remove_if(pointers_.begin(), pointers_.end(),
                                 [&](const ActivePointer& pointer) {
                                   return pointer.id == event.id;
                                 }),
                  pointers_.end());
}

TouchSample TouchControls::Consume() {
  TouchSample sample;
  if (const ActivePointer* stick = Find(Control::Stick)) {
    float dx = stick->x - stick->origin_x;
    float dy = stick->y - stick->origin_y;
    const float radius = StickRadius();
    const float length = std::sqrt(dx * dx + dy * dy);
    if (length >= radius * 0.15f && radius > 0.0f) {
      if (length > radius) {
        dx *= radius / length;
        dy *= radius / length;
      }
      sample.move_x = dx / radius;
      sample.move_z = -dy / radius;
    }
  }

  if (ActivePointer* look = Find(Control::Look)) {
    sample.look_dx = look->x - look->sent_x;
    sample.look_dy = look->sent_y - look->y;
    look->sent_x = look->x;
    look->sent_y = look->y;
  }

  if (Find(Control::FlyUp) != nullptr) {
    sample.move_y += 1.0f;
  }
  if (Find(Control::FlyDown) != nullptr) {
    sample.move_y -= 1.0f;
  }

  if (Find(Control::PushLeft) != nullptr) {
    sample.push_strafe = -1;
  } else if (Find(Control::PushRight) != nullptr) {
    sample.push_strafe = 1;
  }
  if (Find(Control::PushForward) != nullptr) {
    sample.push_forward = 1;
  } else if (Find(Control::PushBack) != nullptr) {
    sample.push_forward = -1;
  }
  if (Find(Control::PushUp) != nullptr) {
    sample.push_y = 1;
  } else if (Find(Control::PushDown) != nullptr) {
    sample.push_y = -1;
  }
  if (Find(Control::Impact3) != nullptr) {
    sample.impact_force = 3;
  } else if (Find(Control::Impact2) != nullptr) {
    sample.impact_force = 2;
  } else if (Find(Control::Impact1) != nullptr) {
    sample.impact_force = 1;
  }
  return sample;
}

std::vector<application::HudRect> TouchControls::Hud() const {
  std::vector<application::HudRect> rects;
  if (width_ <= 0.0f || height_ <= 0.0f) {
    return rects;
  }

  rects.push_back(ToHud(0.04f * width_, 0.55f * height_, 0.22f * width_,
                        0.30f * height_, 1.0f, 1.0f, 1.0f, 0.16f));

  for (const Button& button : buttons_) {
    const bool fly = button.control == Control::FlyUp ||
                     button.control == Control::FlyDown;
    const bool impact = button.control == Control::Impact1 ||
                        button.control == Control::Impact2 ||
                        button.control == Control::Impact3;
    if (fly) {
      rects.push_back(ToHud(button.x, button.y, button.w, button.h, 0.35f, 0.62f,
                            0.95f, 0.80f));
    } else if (impact) {
      const float heat = button.control == Control::Impact1   ? 0.45f
                         : button.control == Control::Impact2 ? 0.62f
                                                              : 0.82f;
      rects.push_back(ToHud(button.x, button.y, button.w, button.h, heat, 0.22f,
                            0.78f, 0.90f));
    } else {
      rects.push_back(ToHud(button.x, button.y, button.w, button.h, 0.95f, 0.50f,
                            0.22f, 0.88f));
    }
  }

  if (const ActivePointer* stick = Find(Control::Stick)) {
    const float radius = StickRadius();
    float dx = stick->x - stick->origin_x;
    float dy = stick->y - stick->origin_y;
    const float length = std::sqrt(dx * dx + dy * dy);
    if (length > radius && length > 0.0f) {
      dx *= radius / length;
      dy *= radius / length;
    }
    rects.push_back(ToHud(stick->origin_x - radius, stick->origin_y - radius,
                          radius * 2.0f, radius * 2.0f, 1.0f, 1.0f, 1.0f,
                          0.28f));
    const float knob = radius * 0.45f;
    rects.push_back(ToHud(stick->origin_x + dx - knob, stick->origin_y + dy - knob,
                          knob * 2.0f, knob * 2.0f, 0.45f, 0.90f, 0.55f, 0.95f));
  }

  rects.push_back(ToHud(0.492f * width_, 0.498f * height_, 0.016f * width_,
                        0.004f * height_, 1.0f, 1.0f, 1.0f, 0.90f));
  rects.push_back(ToHud(0.498f * width_, 0.480f * height_, 0.004f * width_,
                        0.040f * height_, 1.0f, 1.0f, 1.0f, 0.90f));
  return rects;
}

bool TouchControls::IsPush(Control control) {
  return control == Control::PushLeft || control == Control::PushRight ||
         control == Control::PushForward || control == Control::PushBack ||
         control == Control::PushUp || control == Control::PushDown ||
         control == Control::Impact1 || control == Control::Impact2 ||
         control == Control::Impact3;
}

void TouchControls::Layout() {
  buttons_.clear();
  if (width_ <= 0.0f || height_ <= 0.0f) {
    return;
  }

  auto add = [this](Control control, float fx, float fy, float fw, float fh) {
    buttons_.push_back(Button{control, fx * width_, fy * height_, fw * width_,
                              fh * height_});
  };

  add(Control::FlyUp, TouchMetrics::kFlyUpX, TouchMetrics::kFlyUpY,
      TouchMetrics::kFlyW, TouchMetrics::kFlyH);
  add(Control::FlyDown, TouchMetrics::kFlyUpX, TouchMetrics::kFlyDownY,
      TouchMetrics::kFlyW, TouchMetrics::kFlyH);
  if (!aiming_) {
    return;
  }
  add(Control::PushLeft, TouchMetrics::kPushLeftX, TouchMetrics::kPushRowY,
      TouchMetrics::kPushW, TouchMetrics::kPushH);
  add(Control::PushRight, TouchMetrics::kPushRightX, TouchMetrics::kPushRowY,
      TouchMetrics::kPushW, TouchMetrics::kPushH);
  add(Control::PushForward, TouchMetrics::kPushCenterX,
      TouchMetrics::kPushForwardY, TouchMetrics::kPushW, TouchMetrics::kPushH);
  add(Control::PushBack, TouchMetrics::kPushCenterX, TouchMetrics::kPushBackY,
      TouchMetrics::kPushW, 0.12f);
  add(Control::PushUp, TouchMetrics::kPushUpX, TouchMetrics::kPushUpY,
      TouchMetrics::kPushW, TouchMetrics::kPushH);
  add(Control::PushDown, TouchMetrics::kPushUpX, TouchMetrics::kPushDownY,
      TouchMetrics::kPushW, TouchMetrics::kPushH);
  add(Control::Impact1, TouchMetrics::kImpactX, TouchMetrics::kImpact1Y,
      TouchMetrics::kImpactW, TouchMetrics::kImpactH);
  add(Control::Impact2, TouchMetrics::kImpactX, TouchMetrics::kImpact2Y,
      TouchMetrics::kImpactW, TouchMetrics::kImpactH);
  add(Control::Impact3, TouchMetrics::kImpactX, TouchMetrics::kImpact3Y,
      TouchMetrics::kImpactW, TouchMetrics::kImpactH);
}

TouchControls::Control TouchControls::Hit(float x, float y) const {
  for (const Button& button : buttons_) {
    if (x >= button.x && x < button.x + button.w && y >= button.y &&
        y < button.y + button.h) {
      return button.control;
    }
  }
  return Control::None;
}

TouchControls::ActivePointer* TouchControls::Find(Control control) {
  for (ActivePointer& pointer : pointers_) {
    if (pointer.control == control) {
      return &pointer;
    }
  }
  return nullptr;
}

const TouchControls::ActivePointer* TouchControls::Find(Control control) const {
  for (const ActivePointer& pointer : pointers_) {
    if (pointer.control == control) {
      return &pointer;
    }
  }
  return nullptr;
}

float TouchControls::StickRadius() const {
  return TouchMetrics::kStickRadius * std::min(width_, height_);
}

application::HudRect TouchControls::ToHud(float x, float y, float w, float h,
                                          float r, float g, float b,
                                          float a) const {
  return application::HudRect{x / width_, y / height_, w / width_, h / height_,
                              r, g, b, a};
}

}  // namespace glfw_learn::adapters
