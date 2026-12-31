#pragma once

#include <vector>

#include "glfw_learn/application/ports.h"

namespace glfw_learn::ui {

// 8x16 pixel font. Advance is 9 pixels. Unknown glyphs are skipped.
void AppendText(std::vector<application::HudRect>& rects, const char* utf8,
                float x, float y, float pixel, float screen_w, float screen_h,
                float r, float g, float b, float a);
float TextWidth(const char* utf8, float pixel);

}  // namespace glfw_learn::ui
