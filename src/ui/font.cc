#include "glfw_learn/ui/font.h"

namespace glfw_learn::ui {
namespace {

// Each glyph is 7 rows, low 5 bits are pixels, bit 4 is the left column.
const std::uint8_t* Glyph(char32_t cp) {
  static const std::uint8_t kSpace[7] = {0, 0, 0, 0, 0, 0, 0};
  static const std::uint8_t kA[7] = {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
  static const std::uint8_t kD[7] = {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E};
  static const std::uint8_t kE[7] = {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F};
  static const std::uint8_t kI[7] = {0x11, 0x13, 0x15, 0x15, 0x19, 0x11, 0x11};
  static const std::uint8_t kL[7] = {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1F};
  static const std::uint8_t kM[7] = {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11};
  static const std::uint8_t kN[7] = {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11};
  static const std::uint8_t kO[7] = {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
  static const std::uint8_t kP[7] = {0x1F, 0x11, 0x11, 0x1F, 0x10, 0x10, 0x10};
  static const std::uint8_t kR[7] = {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11};
  static const std::uint8_t kS[7] = {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E};
  static const std::uint8_t kT[7] = {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04};
  static const std::uint8_t kSoft[7] = {0x10, 0x10, 0x10, 0x1E, 0x11, 0x11, 0x1E};
  static const std::uint8_t kYu[7] = {0x12, 0x15, 0x15, 0x1D, 0x15, 0x15, 0x12};
  static const std::uint8_t kYa[7] = {0x0F, 0x11, 0x11, 0x0F, 0x05, 0x09, 0x11};
  static const std::uint8_t kZhe[7] = {0x15, 0x15, 0x0E, 0x04, 0x0E, 0x15, 0x15};
  static const std::uint8_t kZe[7] = {0x0E, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0E};
  static const std::uint8_t kEl[7] = {0x07, 0x09, 0x09, 0x09, 0x09, 0x09, 0x11};

  switch (cp) {
    case U' ':
      return kSpace;
    case U'А':
      return kA;
    case U'Д':
      return kD;
    case U'Е':
      return kE;
    case U'Ж':
      return kZhe;
    case U'З':
      return kZe;
    case U'И':
      return kI;
    case U'Л':
      return kEl;
    case U'М':
      return kM;
    case U'Н':
      return kN;
    case U'О':
      return kO;
    case U'П':
      return kP;
    case U'Р':
      return kR;
    case U'С':
      return kS;
    case U'Т':
      return kT;
    case U'Ь':
      return kSoft;
    case U'Ю':
      return kYu;
    case U'Я':
      return kYa;
    default:
      return nullptr;
  }
}

char32_t NextCodepoint(const char*& text) {
  const auto lead = static_cast<unsigned char>(*text);
  if (lead < 0x80) {
    ++text;
    return lead;
  }
  if ((lead & 0xE0) == 0xC0 && text[1] != '\0') {
    const char32_t cp = (static_cast<char32_t>(lead & 0x1F) << 6) |
                        (static_cast<unsigned char>(text[1]) & 0x3F);
    text += 2;
    return cp;
  }
  ++text;
  return U'?';
}

}  // namespace

float TextWidth(const char* utf8, float pixel) {
  float width = 0;
  const char* cursor = utf8;
  while (*cursor != '\0') {
    NextCodepoint(cursor);
    width += pixel * 6.0f;
  }
  return width;
}

void AppendText(std::vector<application::HudRect>& rects, const char* utf8,
                float x, float y, float pixel, float screen_w, float screen_h,
                float r, float g, float b, float a) {
  if (screen_w <= 0.0f || screen_h <= 0.0f || pixel <= 0.0f) {
    return;
  }
  const char* cursor = utf8;
  float pen = x;
  while (*cursor != '\0') {
    const std::uint8_t* rows = Glyph(NextCodepoint(cursor));
    if (rows != nullptr) {
      for (int row = 0; row < 7; ++row) {
        for (int col = 0; col < 5; ++col) {
          if ((rows[row] & (1 << (4 - col))) == 0) {
            continue;
          }
          application::HudRect rect;
          rect.x = (pen + static_cast<float>(col) * pixel) / screen_w;
          rect.y = (y + static_cast<float>(row) * pixel) / screen_h;
          rect.w = pixel / screen_w;
          rect.h = pixel / screen_h;
          rect.r = r;
          rect.g = g;
          rect.b = b;
          rect.a = a;
          rects.push_back(rect);
        }
      }
    }
    pen += pixel * 6.0f;
  }
}

}  // namespace glfw_learn::ui
