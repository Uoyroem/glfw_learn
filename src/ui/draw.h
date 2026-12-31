#pragma once

#include <vector>

#include "glfw_learn/application/ports.h"

namespace glfw_learn::ui {

struct PixelRect {
  float x = 0;
  float y = 0;
  float w = 0;
  float h = 0;
};

bool Contains(const PixelRect& rect, float x, float y);

void AppendRect(std::vector<application::HudRect>& rects, const PixelRect& box,
                float screen_w, float screen_h, float r, float g, float b,
                float a);

void AppendDim(std::vector<application::HudRect>& rects);
void AppendPanel(std::vector<application::HudRect>& rects, const PixelRect& box,
                 float screen_w, float screen_h);

void AppendLabel(std::vector<application::HudRect>& rects, const char* text,
                 float x, float y, float pixel, float screen_w, float screen_h,
                 float r, float g, float b);

void AppendCenteredLabel(std::vector<application::HudRect>& rects,
                         const char* text, const PixelRect& box, float pixel,
                         float screen_w, float screen_h, float r, float g,
                         float b);

}  // namespace glfw_learn::ui
