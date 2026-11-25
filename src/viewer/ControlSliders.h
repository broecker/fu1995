#pragma once
// The aircraft controls as Dear ImGui sliders: elevator, aileron and rudder,
// over the ranges the game's recordings use. Shared by the viewer's panel
// (posing a model's control surfaces by hand) and fu_joytest (showing what a
// joystick's axes would set).

#include <array>

#include <imgui.h>

namespace fuview {

// Full deflection of elevator, aileron and rudder: as far as the recordings
// go. Signs as recorded: elevator > 0 is stick back, aileron > 0 rolls left.
inline constexpr std::array<float, 3> kControlRange{0.7f, 0.26f, 0.9f};

// Draws the three sliders for c (elevator, aileron, rudder); true if one was
// changed by hand.
inline bool controlSliders(std::array<float, 3> &c, float width = 220) {
  bool changed = false;
  ImGui::SetNextItemWidth(width);
  changed |= ImGui::SliderFloat("elevator", &c[0], -kControlRange[0],
                                kControlRange[0], "%+.2f");
  ImGui::SetItemTooltip("> 0: stick back, trailing edge up (%.0f deg at "
                        "%.1f)",
                        kControlRange[0] / 6.f * 360.f, kControlRange[0]);
  ImGui::SetNextItemWidth(width);
  changed |= ImGui::SliderFloat("aileron", &c[1], -kControlRange[1],
                                kControlRange[1], "%+.2f");
  ImGui::SetItemTooltip("> 0: roll left, left aileron up (%.0f deg at %.2f)",
                        kControlRange[1] / 4.f * 360.f, kControlRange[1]);
  ImGui::SetNextItemWidth(width);
  changed |= ImGui::SliderFloat("rudder", &c[2], -kControlRange[2],
                                kControlRange[2], "%+.2f");
  ImGui::SetItemTooltip("> 0: yaw left, trailing edge left (%.0f deg at %.1f)",
                        kControlRange[2] / 4.f * 360.f, kControlRange[2]);
  return changed;
}

} // namespace fuview
