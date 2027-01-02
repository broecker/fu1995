#pragma once
// The mini-HUD: a see-through bar at the bottom of the window with the heading,
// the altitude, the airspeed, the throttle, the engine's RPM and the load, for
// the views without the cockpit's instruments.

namespace fu {

struct Flight;

// Draws it behind Dear ImGui's windows, in the frame being built.
void drawMiniHud(const Flight &f);
// How far down the window it starts, in pixels.
float miniHudTop();

} // namespace fu
