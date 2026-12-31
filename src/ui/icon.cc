#include "ui/icon.h"

namespace glfw_learn::ui {

void AppendMenuIcon(std::vector<application::HudRect>& rects,
                    const PixelRect& button, float screen_w, float screen_h) {
  AppendRect(rects, button, screen_w, screen_h, 0.16f, 0.18f, 0.22f, 0.88f);
  const float bar_w = button.w * 0.46f;
  const float bar_h = button.h * 0.08f;
  const float gap = button.h * 0.12f;
  const float total = bar_h * 3.0f + gap * 2.0f;
  const float x = button.x + (button.w - bar_w) * 0.5f;
  float y = button.y + (button.h - total) * 0.5f;
  for (int i = 0; i < 3; ++i) {
    AppendRect(rects, PixelRect{x, y, bar_w, bar_h}, screen_w, screen_h, 0.95f,
               0.96f, 0.98f, 1.0f);
    y += bar_h + gap;
  }
}

}  // namespace glfw_learn::ui
