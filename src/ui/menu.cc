#include "glfw_learn/ui/menu.h"

#include "glfw_learn/ui/font.h"

namespace glfw_learn::ui {

bool MenuButtonContains(float nx, float ny) {
  return nx >= kMenuButtonX && nx < kMenuButtonX + kMenuButtonW &&
         ny >= kMenuButtonY && ny < kMenuButtonY + kMenuButtonH;
}

void Menu::Resize(float width, float height) {
  if (width == width_ && height == height_) {
    return;
  }
  width_ = width;
  height_ = height;
  Layout();
}

void Menu::SetOpen(bool open) {
  if (open_ == open) {
    return;
  }
  open_ = open;
  Layout();
}

void Menu::Toggle() { SetOpen(!open_); }

MenuAction Menu::Pointer(float x, float y, bool pressed) {
  if (!pressed || width_ <= 0.0f || height_ <= 0.0f) {
    return MenuAction::None;
  }
  const float nx = x / width_;
  const float ny = y / height_;
  if (!open_) {
    if (MenuButtonContains(nx, ny)) {
      SetOpen(true);
    }
    return MenuAction::None;
  }
  const Button* button = Hit(x, y);
  if (button == nullptr) {
    return MenuAction::None;
  }
  if (button->action == MenuAction::Close) {
    SetOpen(false);
  }
  return button->action;
}

bool Menu::BlocksPointer(float x, float y) const {
  if (width_ <= 0.0f || height_ <= 0.0f) {
    return false;
  }
  if (open_) {
    return true;
  }
  return MenuButtonContains(x / width_, y / height_);
}

std::vector<application::HudRect> Menu::Draw() const {
  std::vector<application::HudRect> rects;
  if (width_ <= 0.0f || height_ <= 0.0f) {
    return rects;
  }

  rects.push_back(application::HudRect{kMenuButtonX, kMenuButtonY, kMenuButtonW,
                                       kMenuButtonH, 0.16f, 0.18f, 0.22f, 0.88f});
  const float pixel = height_ * 0.0065f;
  const float label_w = TextWidth("МЕНЮ", pixel);
  AddLabel(rects, "МЕНЮ", kMenuButtonX * width_ + (kMenuButtonW * width_ - label_w) * 0.5f,
           kMenuButtonY * height_ + kMenuButtonH * height_ * 0.28f, pixel, 0.95f,
           0.96f, 0.98f);

  if (!open_) {
    return rects;
  }

  rects.push_back(
      application::HudRect{0, 0, 1, 1, 0.02f, 0.03f, 0.04f, 0.55f});
  rects.push_back(application::HudRect{0.28f, 0.22f, 0.44f, 0.56f, 0.10f, 0.12f,
                                       0.16f, 0.94f});
  const float title_w = TextWidth("МЕНЮ", pixel * 1.3f);
  AddLabel(rects, "МЕНЮ", 0.5f * width_ - title_w * 0.5f, 0.26f * height_,
           pixel * 1.3f, 0.95f, 0.96f, 0.98f);

  for (const Button& button : buttons_) {
    rects.push_back(application::HudRect{button.x / width_, button.y / height_,
                                         button.w / width_, button.h / height_,
                                         0.22f, 0.46f, 0.72f, 0.95f});
    const float text_w = TextWidth(button.label, pixel);
    AddLabel(rects, button.label,
             button.x + (button.w - text_w) * 0.5f,
             button.y + button.h * 0.28f, pixel, 0.96f, 0.97f, 0.98f);
  }
  return rects;
}

void Menu::Layout() {
  buttons_.clear();
  if (!open_ || width_ <= 0.0f || height_ <= 0.0f) {
    return;
  }
  const float x = 0.34f * width_;
  const float w = 0.32f * width_;
  const float h = 0.09f * height_;
  buttons_.push_back(Button{MenuAction::Split, x, 0.36f * height_, w, h, "РАЗДЕЛИТЬ"});
  buttons_.push_back(Button{MenuAction::Merge, x, 0.48f * height_, w, h, "СЛИТЬ"});
  buttons_.push_back(Button{MenuAction::Close, x, 0.60f * height_, w, h, "ПРОДОЛЖИТЬ"});
}

const Menu::Button* Menu::Hit(float x, float y) const {
  for (const Button& button : buttons_) {
    if (x >= button.x && x < button.x + button.w && y >= button.y &&
        y < button.y + button.h) {
      return &button;
    }
  }
  return nullptr;
}

void Menu::AddLabel(std::vector<application::HudRect>& rects, const char* text,
                    float x, float y, float pixel, float r, float g,
                    float b) const {
  AppendText(rects, text, x, y, pixel, width_, height_, r, g, b, 1.0f);
}

}  // namespace glfw_learn::ui
