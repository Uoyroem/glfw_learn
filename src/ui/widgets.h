#pragma once

#include <vector>

#include "glfw_learn/application/ports.h"
#include "ui/draw.h"

namespace glfw_learn::ui {

void DrawButton(std::vector<application::HudRect>& rects, const PixelRect& box,
                const char* label, float pixel, float screen_w, float screen_h);

void DrawToggle(std::vector<application::HudRect>& rects, const PixelRect& row,
                const char* label, const char* value, float pixel,
                float screen_w, float screen_h);

void DrawStepper(std::vector<application::HudRect>& rects, const PixelRect& row,
                 const char* label, const char* value, PixelRect& minus,
                 PixelRect& plus, float pixel, float screen_w, float screen_h);

void DrawSection(std::vector<application::HudRect>& rects, const PixelRect& row,
                 const char* title, float pixel, float screen_w,
                 float screen_h);

}  // namespace glfw_learn::ui
