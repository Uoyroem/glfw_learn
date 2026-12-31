#include "ui/widgets.h"

#include "glfw_learn/ui/font.h"

namespace glfw_learn::ui {

void DrawButton(std::vector<application::HudRect>& rects, const PixelRect& box,
                const char* label, float pixel, float screen_w,
                float screen_h) {
  AppendRect(rects, box, screen_w, screen_h, 0.22f, 0.46f, 0.72f, 0.95f);
  AppendCenteredLabel(rects, label, box, pixel, screen_w, screen_h, 0.96f, 0.97f,
                      0.98f);
}

void DrawToggle(std::vector<application::HudRect>& rects, const PixelRect& row,
                const char* label, const char* value, float pixel,
                float screen_w, float screen_h) {
  AppendRect(rects, row, screen_w, screen_h, 0.16f, 0.20f, 0.26f, 0.95f);
  const float text_h = pixel * 16.0f;
  AppendLabel(rects, label, row.x + row.w * 0.04f,
              row.y + (row.h - text_h) * 0.5f, pixel, screen_w, screen_h, 0.92f,
              0.94f, 0.96f);
  const float value_w = TextWidth(value, pixel);
  AppendLabel(rects, value, row.x + row.w - value_w - row.w * 0.04f,
              row.y + (row.h - text_h) * 0.5f, pixel, screen_w, screen_h, 0.70f,
              0.86f, 0.98f);
}

void DrawStepper(std::vector<application::HudRect>& rects, const PixelRect& row,
                 const char* label, const char* value, PixelRect& minus,
                 PixelRect& plus, float pixel, float screen_w, float screen_h) {
  AppendRect(rects, row, screen_w, screen_h, 0.16f, 0.20f, 0.26f, 0.95f);
  const float text_h = pixel * 16.0f;
  AppendLabel(rects, label, row.x + row.w * 0.04f,
              row.y + (row.h - text_h) * 0.5f, pixel, screen_w, screen_h, 0.92f,
              0.94f, 0.96f);

  const float btn = row.h * 0.72f;
  plus = PixelRect{row.x + row.w - btn - row.w * 0.03f,
                   row.y + (row.h - btn) * 0.5f, btn, btn};
  minus = PixelRect{plus.x - btn - row.w * 0.16f, plus.y, btn, btn};
  AppendRect(rects, minus, screen_w, screen_h, 0.22f, 0.46f, 0.72f, 0.95f);
  AppendRect(rects, plus, screen_w, screen_h, 0.22f, 0.46f, 0.72f, 0.95f);
  AppendCenteredLabel(rects, "-", minus, pixel, screen_w, screen_h, 0.96f, 0.97f,
                      0.98f);
  AppendCenteredLabel(rects, "+", plus, pixel, screen_w, screen_h, 0.96f, 0.97f,
                      0.98f);
  const float value_w = TextWidth(value, pixel);
  const float value_x = minus.x + minus.w +
                        (plus.x - (minus.x + minus.w) - value_w) * 0.5f;
  AppendLabel(rects, value, value_x, row.y + (row.h - text_h) * 0.5f, pixel,
              screen_w, screen_h, 0.70f, 0.86f, 0.98f);
}

void DrawSection(std::vector<application::HudRect>& rects, const PixelRect& row,
                 const char* title, float pixel, float screen_w,
                 float screen_h) {
  const float text_h = pixel * 16.0f;
  AppendLabel(rects, title, row.x, row.y + (row.h - text_h) * 0.5f, pixel,
              screen_w, screen_h, 0.78f, 0.82f, 0.88f);
}

}  // namespace glfw_learn::ui
