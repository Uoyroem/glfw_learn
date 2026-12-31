#include "ui/draw.h"

#include "glfw_learn/ui/font.h"

namespace glfw_learn::ui {

bool Contains(const PixelRect& rect, float x, float y) {
  return x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h;
}

void AppendRect(std::vector<application::HudRect>& rects, const PixelRect& box,
                float screen_w, float screen_h, float r, float g, float b,
                float a) {
  if (screen_w <= 0.0f || screen_h <= 0.0f) {
    return;
  }
  application::HudRect rect;
  rect.x = box.x / screen_w;
  rect.y = box.y / screen_h;
  rect.w = box.w / screen_w;
  rect.h = box.h / screen_h;
  rect.r = r;
  rect.g = g;
  rect.b = b;
  rect.a = a;
  rects.push_back(rect);
}

void AppendDim(std::vector<application::HudRect>& rects) {
  rects.push_back(application::HudRect{0, 0, 1, 1, 0.02f, 0.03f, 0.04f, 0.55f});
}

void AppendPanel(std::vector<application::HudRect>& rects, const PixelRect& box,
                 float screen_w, float screen_h) {
  AppendRect(rects, box, screen_w, screen_h, 0.10f, 0.12f, 0.16f, 0.94f);
}

void AppendLabel(std::vector<application::HudRect>& rects, const char* text,
                 float x, float y, float pixel, float screen_w, float screen_h,
                 float r, float g, float b) {
  AppendText(rects, text, x, y, pixel, screen_w, screen_h, r, g, b, 1.0f);
}

void AppendCenteredLabel(std::vector<application::HudRect>& rects,
                         const char* text, const PixelRect& box, float pixel,
                         float screen_w, float screen_h, float r, float g,
                         float b) {
  const float text_w = TextWidth(text, pixel);
  const float text_h = pixel * 16.0f;
  AppendLabel(rects, text, box.x + (box.w - text_w) * 0.5f,
              box.y + (box.h - text_h) * 0.5f, pixel, screen_w, screen_h, r, g,
              b);
}

}  // namespace glfw_learn::ui
