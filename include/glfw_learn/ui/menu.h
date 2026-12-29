#pragma once

#include <string>
#include <vector>

#include "glfw_learn/application/ports.h"

namespace glfw_learn::ui {

inline constexpr float kMenuButtonX = 0.78f;
inline constexpr float kMenuButtonY = 0.04f;
inline constexpr float kMenuButtonW = 0.18f;
inline constexpr float kMenuButtonH = 0.10f;

enum class MenuAction { None, Close, Split, Merge };

bool MenuButtonContains(float nx, float ny);

class Menu {
 public:
  void Resize(float width, float height);
  void SetOpen(bool open);
  void Toggle();
  bool Open() const { return open_; }

  MenuAction Pointer(float x, float y, bool pressed);
  bool BlocksPointer(float x, float y) const;
  std::vector<application::HudRect> Draw() const;

 private:
  struct Button {
    MenuAction action = MenuAction::None;
    float x = 0;
    float y = 0;
    float w = 0;
    float h = 0;
    const char* label = "";
  };

  void Layout();
  const Button* Hit(float x, float y) const;
  void AddLabel(std::vector<application::HudRect>& rects, const char* text,
                float x, float y, float pixel, float r, float g, float b) const;

  float width_ = 0;
  float height_ = 0;
  bool open_ = false;
  std::vector<Button> buttons_;
};

}  // namespace glfw_learn::ui
