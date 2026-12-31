#include "glfw_learn/ui/menu.h"

#include <algorithm>
#include <cstdio>

#include "glfw_learn/ui/font.h"
#include "ui/draw.h"
#include "ui/icon.h"
#include "ui/widgets.h"

namespace glfw_learn::ui {
namespace {

float PixelSize(float height) { return height * 0.0045f; }

int QualityIndex(int quality) {
  if (quality <= 4) {
    return 0;
  }
  if (quality <= 8) {
    return 1;
  }
  return 2;
}

}  // namespace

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
  if (open) {
    OpenPause();
  } else {
    CloseToPlay();
  }
}

void Menu::Toggle() {
  if (screen_ == MenuScreen::Closed) {
    OpenPause();
    return;
  }
  if (screen_ == MenuScreen::Settings) {
    OpenPause();
    return;
  }
  CloseToPlay();
}

void Menu::SetFps(int fps) { fps_ = std::max(0, fps); }

void Menu::OpenPause() {
  if (screen_ == MenuScreen::Pause) {
    return;
  }
  screen_ = MenuScreen::Pause;
  Layout();
}

void Menu::CloseToPlay() {
  if (screen_ == MenuScreen::Closed) {
    return;
  }
  screen_ = MenuScreen::Closed;
  Layout();
}

void Menu::StepQuality(int delta) {
  const int next = std::clamp(QualityIndex(settings_.light_quality) + delta, 0, 2);
  settings_.light_quality = kLightQualitySteps[next];
}

void Menu::StepSpeed(int delta) {
  const int current = static_cast<int>(settings_.camera_speed_mps + 0.5f);
  const int next =
      std::clamp(current + delta, kCameraSpeedMinMps, kCameraSpeedMaxMps);
  settings_.camera_speed_mps = static_cast<float>(next);
}

MenuAction Menu::Pointer(float x, float y, bool pressed) {
  if (!pressed || width_ <= 0.0f || height_ <= 0.0f) {
    return MenuAction::None;
  }
  const float nx = x / width_;
  const float ny = y / height_;
  if (screen_ == MenuScreen::Closed) {
    if (MenuButtonContains(nx, ny)) {
      OpenPause();
    }
    return MenuAction::None;
  }
  const Hit* hit = HitAt(x, y);
  if (hit == nullptr) {
    return MenuAction::None;
  }
  switch (hit->kind) {
    case Hit::Kind::Continue:
      CloseToPlay();
      return MenuAction::Close;
    case Hit::Kind::Settings:
      screen_ = MenuScreen::Settings;
      Layout();
      return MenuAction::OpenSettings;
    case Hit::Kind::Exit:
      return MenuAction::Exit;
    case Hit::Kind::Back:
      OpenPause();
      return MenuAction::Back;
    case Hit::Kind::Lighting:
      settings_.lighting_grid = !settings_.lighting_grid;
      Layout();
      return MenuAction::SettingsChanged;
    case Hit::Kind::QualityMinus:
      StepQuality(-1);
      return MenuAction::SettingsChanged;
    case Hit::Kind::QualityPlus:
      StepQuality(1);
      return MenuAction::SettingsChanged;
    case Hit::Kind::Fps:
      settings_.show_fps = !settings_.show_fps;
      return MenuAction::SettingsChanged;
    case Hit::Kind::SpeedMinus:
      StepSpeed(-1);
      return MenuAction::SettingsChanged;
    case Hit::Kind::SpeedPlus:
      StepSpeed(1);
      return MenuAction::SettingsChanged;
  }
  return MenuAction::None;
}

bool Menu::BlocksPointer(float x, float y) const {
  if (width_ <= 0.0f || height_ <= 0.0f) {
    return false;
  }
  if (screen_ != MenuScreen::Closed) {
    return true;
  }
  return MenuButtonContains(x / width_, y / height_);
}

std::vector<application::HudRect> Menu::Draw() const {
  std::vector<application::HudRect> rects;
  if (width_ <= 0.0f || height_ <= 0.0f) {
    return rects;
  }

  const PixelRect button{kMenuButtonX * width_, kMenuButtonY * height_,
                         kMenuButtonW * width_, kMenuButtonH * height_};
  AppendMenuIcon(rects, button, width_, height_);

  const float pixel = PixelSize(height_);
  if (screen_ == MenuScreen::Closed && settings_.show_fps) {
    char label[16];
    std::snprintf(label, sizeof(label), "FPS %d", fps_);
    AppendLabel(rects, label, width_ * 0.02f, height_ * 0.03f, pixel, width_,
                height_, 0.95f, 0.96f, 0.98f);
  }

  if (screen_ == MenuScreen::Closed) {
    return rects;
  }

  AppendDim(rects);
  if (screen_ == MenuScreen::Pause) {
    const PixelRect panel{0.26f * width_, 0.16f * height_, 0.48f * width_,
                          0.68f * height_};
    AppendPanel(rects, panel, width_, height_);
    const float title_w = TextWidth("МЕНЮ", pixel * 1.15f);
    AppendLabel(rects, "МЕНЮ", 0.5f * width_ - title_w * 0.5f, 0.20f * height_,
                pixel * 1.15f, width_, height_, 0.95f, 0.96f, 0.98f);
    for (const Hit& hit : hits_) {
      const char* label = "ПРОДОЛЖИТЬ";
      if (hit.kind == Hit::Kind::Settings) {
        label = "НАСТРОЙКИ";
      } else if (hit.kind == Hit::Kind::Exit) {
        label = "ВЫЙТИ";
      }
      DrawButton(rects, PixelRect{hit.x, hit.y, hit.w, hit.h}, label, pixel,
                 width_, height_);
    }
    return rects;
  }

  const PixelRect panel{0.16f * width_, 0.06f * height_, 0.68f * width_,
                        0.88f * height_};
  AppendPanel(rects, panel, width_, height_);
  const float title_w = TextWidth("НАСТРОЙКИ", pixel * 1.15f);
  AppendLabel(rects, "НАСТРОЙКИ", 0.5f * width_ - title_w * 0.5f,
              0.08f * height_, pixel * 1.15f, width_, height_, 0.95f, 0.96f,
              0.98f);

  PixelRect quality_minus{};
  PixelRect quality_plus{};
  PixelRect speed_minus{};
  PixelRect speed_plus{};
  char quality_value[8];
  char speed_value[8];
  std::snprintf(quality_value, sizeof(quality_value), "%d",
                settings_.light_quality);
  std::snprintf(speed_value, sizeof(speed_value), "%d",
                static_cast<int>(settings_.camera_speed_mps + 0.5f));

  for (const Hit& hit : hits_) {
    const PixelRect row{hit.x, hit.y, hit.w, hit.h};
    switch (hit.kind) {
      case Hit::Kind::Back:
        DrawButton(rects, row, "НАЗАД", pixel, width_, height_);
        break;
      case Hit::Kind::Lighting:
        DrawToggle(rects, row, "ОСВЕЩЕНИЕ",
                   settings_.lighting_grid ? "СЕТКА" : "ВЫКЛ", pixel, width_,
                   height_);
        break;
      case Hit::Kind::QualityMinus:
      case Hit::Kind::QualityPlus:
        break;
      case Hit::Kind::Fps:
        DrawToggle(rects, row, "ПОКАЗАТЬ FPS",
                   settings_.show_fps ? "ВКЛ" : "ВЫКЛ", pixel, width_, height_);
        break;
      case Hit::Kind::SpeedMinus:
      case Hit::Kind::SpeedPlus:
        break;
      default:
        break;
    }
  }

  const float row_x = 0.20f * width_;
  const float row_w = 0.60f * width_;
  const float row_h = std::max(0.08f * height_, pixel * 18.0f);
  float y = 0.18f * height_;
  DrawSection(rects, PixelRect{row_x, y, row_w, row_h * 0.7f}, "ГРАФИКА", pixel,
              width_, height_);
  y += row_h * 0.75f;
  y += row_h * 1.08f;
  if (settings_.lighting_grid) {
    DrawStepper(rects, PixelRect{row_x, y, row_w, row_h}, "КАЧЕСТВО",
                quality_value, quality_minus, quality_plus, pixel, width_,
                height_);
    y += row_h * 1.08f;
  }
  y += row_h * 1.08f;
  y += row_h * 0.20f;
  DrawSection(rects, PixelRect{row_x, y, row_w, row_h * 0.7f}, "УПРАВЛЕНИЕ",
              pixel, width_, height_);
  y += row_h * 0.75f;
  DrawStepper(rects, PixelRect{row_x, y, row_w, row_h}, "СКОРОСТЬ", speed_value,
              speed_minus, speed_plus, pixel, width_, height_);
  return rects;
}

void Menu::Layout() {
  hits_.clear();
  if (width_ <= 0.0f || height_ <= 0.0f || screen_ == MenuScreen::Closed) {
    return;
  }
  if (screen_ == MenuScreen::Pause) {
    const float x = 0.32f * width_;
    const float w = 0.36f * width_;
    const float h = 0.10f * height_;
    hits_.push_back(Hit{Hit::Kind::Continue, x, 0.36f * height_, w, h});
    hits_.push_back(Hit{Hit::Kind::Settings, x, 0.50f * height_, w, h});
    hits_.push_back(Hit{Hit::Kind::Exit, x, 0.64f * height_, w, h});
    return;
  }

  const float pixel = PixelSize(height_);
  const float row_x = 0.20f * width_;
  const float row_w = 0.60f * width_;
  const float row_h = std::max(0.08f * height_, pixel * 18.0f);
  float y = 0.18f * height_;
  y += row_h * 0.75f;
  hits_.push_back(Hit{Hit::Kind::Lighting, row_x, y, row_w, row_h});
  y += row_h * 1.08f;
  if (settings_.lighting_grid) {
    PixelRect minus{};
    PixelRect plus{};
    const PixelRect row{row_x, y, row_w, row_h};
    const float btn = row.h * 0.72f;
    plus = PixelRect{row.x + row.w - btn - row.w * 0.03f,
                     row.y + (row.h - btn) * 0.5f, btn, btn};
    minus = PixelRect{plus.x - btn - row.w * 0.16f, plus.y, btn, btn};
    hits_.push_back(
        Hit{Hit::Kind::QualityMinus, minus.x, minus.y, minus.w, minus.h});
    hits_.push_back(Hit{Hit::Kind::QualityPlus, plus.x, plus.y, plus.w, plus.h});
    y += row_h * 1.08f;
  }
  hits_.push_back(Hit{Hit::Kind::Fps, row_x, y, row_w, row_h});
  y += row_h * 1.08f;
  y += row_h * 0.20f;
  y += row_h * 0.75f;
  {
    PixelRect minus{};
    PixelRect plus{};
    const PixelRect row{row_x, y, row_w, row_h};
    const float btn = row.h * 0.72f;
    plus = PixelRect{row.x + row.w - btn - row.w * 0.03f,
                     row.y + (row.h - btn) * 0.5f, btn, btn};
    minus = PixelRect{plus.x - btn - row.w * 0.16f, plus.y, btn, btn};
    hits_.push_back(
        Hit{Hit::Kind::SpeedMinus, minus.x, minus.y, minus.w, minus.h});
    hits_.push_back(Hit{Hit::Kind::SpeedPlus, plus.x, plus.y, plus.w, plus.h});
  }
  hits_.push_back(Hit{Hit::Kind::Back, 0.32f * width_, 0.82f * height_,
                      0.36f * width_, 0.09f * height_});
}

const Menu::Hit* Menu::HitAt(float x, float y) const {
  for (const Hit& hit : hits_) {
    if (x >= hit.x && x < hit.x + hit.w && y >= hit.y && y < hit.y + hit.h) {
      return &hit;
    }
  }
  return nullptr;
}

}  // namespace glfw_learn::ui
