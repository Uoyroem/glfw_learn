#pragma once

#include <vector>

#include "glfw_learn/application/ports.h"
#include "glfw_learn/ui/settings.h"

namespace glfw_learn::ui {

inline constexpr float kMenuButtonX = 0.78f;
inline constexpr float kMenuButtonY = 0.04f;
inline constexpr float kMenuButtonW = 0.18f;
inline constexpr float kMenuButtonH = 0.10f;

enum class MenuAction {
  None,
  Close,
  OpenSettings,
  Back,
  Exit,
  SettingsChanged
};

enum class MenuScreen { Closed, Pause, Settings };

bool MenuButtonContains(float nx, float ny);

class Menu {
 public:
  void Resize(float width, float height);
  void SetOpen(bool open);
  void Toggle();
  bool Open() const { return screen_ != MenuScreen::Closed; }
  MenuScreen Screen() const { return screen_; }

  void SetFps(int fps);
  const Settings& CurrentSettings() const { return settings_; }

  MenuAction Pointer(float x, float y, bool pressed);
  bool BlocksPointer(float x, float y) const;
  std::vector<application::HudRect> Draw() const;

 private:
  struct Hit {
    enum class Kind {
      Continue,
      Settings,
      Exit,
      Back,
      Lighting,
      QualityMinus,
      QualityPlus,
      Fps,
      SpeedMinus,
      SpeedPlus
    };
    Kind kind = Kind::Continue;
    float x = 0;
    float y = 0;
    float w = 0;
    float h = 0;
  };

  void Layout();
  const Hit* HitAt(float x, float y) const;
  void OpenPause();
  void CloseToPlay();
  void StepQuality(int delta);
  void StepSpeed(int delta);

  float width_ = 0;
  float height_ = 0;
  MenuScreen screen_ = MenuScreen::Closed;
  Settings settings_{};
  int fps_ = 0;
  std::vector<Hit> hits_;
};

}  // namespace glfw_learn::ui
