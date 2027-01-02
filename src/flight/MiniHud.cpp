#include "MiniHud.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <iterator>
#include <optional>

#include <glm/trigonometric.hpp>
#include <imgui.h>

#include "Flight.h"
#include "fuengine/Envelope.h"

namespace fu {

namespace {

constexpr float kKnotsPerMs = 3600.f / 1852.f;
constexpr float kMargin = 8.f; // below the bar
// In heights of the bar: its ends, a ring, the widest number of each instrument
// and the space between two instruments.
constexpr float kPad = 0.2f, kRing = 1.02f, kBetween = 0.42f;
constexpr float kHeading = 0.75f, kAltitude = 0.95f, kSpeed = 0.58f,
                kLever = 0.75f, kRpm = 0.75f, kLoad = 0.75f;
constexpr float kGliderWidth = 2 * kPad + 3 * kRing + 4 * kBetween + kHeading +
                               kAltitude + kSpeed + kLever + kLoad;
constexpr float kWidth = kGliderWidth + kRing + kRpm + kBetween;

constexpr ImVec4 kGreen{0.30f, 0.80f, 0.35f, 1.f};
constexpr ImVec4 kYellow{1.f, 0.72f, 0.20f, 1.f};
constexpr ImVec4 kRed{1.f, 0.30f, 0.22f, 1.f};
constexpr ImVec4 kWhite{1.f, 1.f, 1.f, 1.f};
constexpr ImVec4 kDim{1.f, 1.f, 1.f, 0.7f};

ImU32 color(const ImVec4 &c) { return ImGui::ColorConvertFloat4ToU32(c); }

// The bar's height. It leaves the corners to the flight path and the notepad.
float barHeight() {
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  return std::min(std::clamp(display.y * 0.08f, 46.f, 110.f),
                  display.x * 0.62f / kWidth);
}

// Part of a ring's scale, from the end of the one before up to `to`.
struct Zone {
  float to;
  ImVec4 color;
};

// Draws the instruments one after the other: small rings with the numbers
// beside them, each under its unit.
class Bar {
public:
  // `width` in heights.
  explicit Bar(float width)
      : draw_(ImGui::GetBackgroundDrawList()), size_(barHeight()) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float half = width * size_ * 0.5f;
    at_ = ImVec2(display.x * 0.5f - half, miniHudTop());
    draw_->AddRectFilled(at_, ImVec2(display.x * 0.5f + half, at_.y + size_),
                         IM_COL32(0, 0, 0, 120), size_ * 0.1f);
    at_.x += kPad * size_;
  }

  // North up; the needle points where the nose does, and the diamond on the
  // ring to the airfield.
  void compass(float degrees, std::optional<float> airfield) {
    const ImVec2 c = ringCentre();
    const float r = radius(), line = std::max(size_ * 0.03f, 1.5f);
    draw_->AddCircle(c, r, color(kWhite), 0, line);
    for (int quarter = 0; quarter < 4; ++quarter) {
      const float a = glm::radians(90.f * quarter);
      draw_->AddLine(on(c, r * 0.8f, a), on(c, r, a), color(kWhite), line);
    }
    const float a = glm::radians(degrees), tail = glm::radians(145.f);
    const ImVec2 tip = on(c, r * 0.74f, a), notch = on(c, -r * 0.25f, a);
    draw_->AddTriangleFilled(tip, on(c, r * 0.62f, a - tail), notch,
                             color(kWhite));
    draw_->AddTriangleFilled(tip, notch, on(c, r * 0.62f, a + tail),
                             color(kWhite));
    if (airfield) {
      const ImVec2 d = on(c, r, glm::radians(*airfield));
      diamond(d, size_ * 0.12f, IM_COL32(0, 0, 0, 200)); // its edge
      diamond(d, size_ * 0.09f, IM_COL32(255, 230, 40, 255));
    }
    at_.x += kRing * size_;
    char text[16];
    std::snprintf(text, sizeof text, "%03.0f\u00b0", degrees);
    number(text, "HDG", kHeading);
  }

  // A scale from `from` to the last zone's end over three quarters of a turn,
  // and a needle at the value. The telltales are small marks outside it.
  void ring(float from, std::initializer_list<Zone> zones, float value,
            const char *format, const char *unit, float width,
            std::initializer_list<float> telltales = {}) {
    constexpr float kStart = glm::radians(-135.f), kTurn = glm::radians(270.f),
                    kGap = glm::radians(5.f); // on each side of a limit
    const ImVec2 c = ringCentre();
    const float r = radius(), thick = std::max(size_ * 0.07f, 3.f);
    const float to = std::prev(zones.end())->to;
    const auto angle = [&](float v) {
      return kStart + kTurn * std::clamp((v - from) / (to - from), 0.f, 1.f);
    };
    float start = kStart;
    for (const Zone &z : zones) {
      const float end = angle(z.to);
      const float a = start == kStart ? start : start + kGap,
                  b = z.to < to ? end - kGap : end;
      const float right = glm::radians(90.f); // where ImGui's angles start
      draw_->PathArcTo(c, r - thick * 0.5f, a - right, b - right);
      draw_->PathStroke(color(z.color), 0, thick);
      start = end;
    }
    draw_->AddLine(on(c, r * 0.1f, angle(value)),
                   on(c, r * 0.92f, angle(value)), color(kWhite),
                   std::max(size_ * 0.055f, 2.f));
    for (const float v : telltales) {
      const float a = angle(v), side = glm::radians(13.f);
      draw_->AddTriangleFilled(on(c, r * 1.02f, a), on(c, r * 1.3f, a - side),
                               on(c, r * 1.3f, a + side), color(kWhite));
    }
    at_.x += kRing * size_;

    const Zone *in = zones.begin();
    while (in + 1 != zones.end() && value > in->to) ++in;
    char text[16];
    std::snprintf(text, sizeof text, format,
                  std::abs(value) < 0.05f ? 0.f : value); // no "-0.0"
    number(text, unit, width, in->color.y == kGreen.y ? kWhite : in->color);
  }

  void number(const char *text, const char *unit, float width,
              const ImVec4 &ink = kWhite) {
    at_.x += width * size_;
    write(unit, 0.29f, 0.22f, kDim);
    write(text, 0.64f, 0.36f, ink);
    at_.x += kBetween * size_;
  }

private:
  void diamond(ImVec2 c, float half, ImU32 ink) {
    draw_->AddQuadFilled({c.x, c.y - half}, {c.x + half, c.y},
                         {c.x, c.y + half}, {c.x - half, c.y}, ink);
  }
  ImVec2 ringCentre() const {
    return {at_.x + size_ * 0.45f, at_.y + size_ * 0.5f};
  }
  float radius() const { return size_ * 0.37f; }
  // Clockwise from the top.
  static ImVec2 on(ImVec2 c, float r, float angle) {
    return {c.x + r * std::sin(angle), c.y - r * std::cos(angle)};
  }
  // Ends at at_, so that the last digit stays where it is. Its middle is `down` and it is `px` tall, in heights of the bar.
  void write(const char *text, float down, float px, const ImVec4 &ink) {
    ImFont *font = ImGui::GetFont();
    px = std::max(px * size_, 10.f);
    const ImVec2 s = font->CalcTextSizeA(px, FLT_MAX, 0.f, text);
    const ImVec2 p(at_.x - s.x, at_.y + size_ * down - s.y * 0.5f);
    draw_->AddText(font, px, ImVec2(p.x + 1, p.y + 1), IM_COL32(0, 0, 0, 200),
                   text);
    draw_->AddText(font, px, p, color(ink), text);
  }

  ImDrawList *draw_;
  float size_;
  ImVec2 at_; // the next instrument's corner
};

} // namespace

float miniHudTop() {
  return ImGui::GetIO().DisplaySize.y - kMargin - barHeight();
}

void drawMiniHud(const Flight &f) {
  const bool glider = isGlider(f.aircraft);
  const fuengine::Envelope &e = fuengine::envelope(f.aircraft);
  // The scales end about where the stricter of the game's settings breaks the
  // airplane (Breakups).
  constexpr float kBeyondSpeed = 1.3f, kBeyondLoad = 1.5f;
  char text[16];

  Bar bar(glider ? kGliderWidth : kWidth); // without the RPM
  std::optional<float> airfield;
  if (f.airfield) {
    const glm::vec2 to = *f.airfield - glm::vec2(f.now.position);
    airfield = glm::degrees(std::atan2(to.x, to.y));
  }
  bar.compass(f.readout().heading, airfield);
  std::snprintf(text, sizeof text, "%.0f", f.altitudeFeet());
  bar.number(text, "FT", kAltitude);
  const float fastest = e.maxSpeed * kKnotsPerMs;
  bar.ring(0,
           {{e.stallSpeed * kKnotsPerMs, kYellow},
            {fastest, kGreen},
            {fastest * kBeyondSpeed, kRed}},
           std::max(f.now.airspeed, 0.f) * kKnotsPerMs, "%.0f", "KT", kSpeed);
  // The glider's lever works its airbrakes, and is closed at 1.
  const float lever = std::clamp(f.controls.throttle, 0.f, 1.f);
  std::snprintf(text, sizeof text, "%.0f%%",
                100.f * (glider ? 1.f - lever : lever));
  bar.number(text, glider ? "BRAKES" : "THR", kLever);
  if (!glider)
    bar.ring(0, {{e.ratedRpm, kGreen}, {e.fullRpm, kYellow}, {3500, kRed}},
             f.now.rpm, "%.0f", "RPM", kRpm);
  bar.ring(
      e.minLoad * kBeyondLoad,
      {{e.minLoad, kRed}, {e.maxLoad, kGreen}, {e.maxLoad * kBeyondLoad, kRed}},
      f.now.load / kGameGravity, "%.1f", "G", kLoad, {f.loadMin, f.loadMax});
}

} // namespace fu
