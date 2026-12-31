#pragma once

#include <vector>

#include "glfw_learn/application/ports.h"
#include "ui/draw.h"

namespace glfw_learn::ui {

void AppendMenuIcon(std::vector<application::HudRect>& rects,
                    const PixelRect& button, float screen_w, float screen_h);

}  // namespace glfw_learn::ui
