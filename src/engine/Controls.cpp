#include "fuengine/Controls.h"

#include <algorithm>
#include <cmath>

namespace fuengine {

namespace {

template <class C> auto &axisOf(C &c, ControlAxis a) {
  switch (a) {
  case ControlAxis::Roll:
    return c.roll;
  case ControlAxis::Pitch:
    return c.pitch;
  case ControlAxis::Rudder:
    return c.rudder;
  case ControlAxis::Throttle:
    return c.throttle;
  case ControlAxis::ViewYaw:
    return c.viewYaw;
  case ControlAxis::Trim:
    return c.trim;
  case ControlAxis::BrakeLeft:
    return c.brakeLeft;
  case ControlAxis::BrakeRight:
    return c.brakeRight;
  case ControlAxis::ViewPitch:
    break;
  }
  return c.viewPitch;
}

} // namespace

float &Controls::axis(ControlAxis a) { return axisOf(*this, a); }
float Controls::axis(ControlAxis a) const { return axisOf(*this, a); }

const char *controlAxisName(ControlAxis a) {
  switch (a) {
  case ControlAxis::Roll:
    return "roll";
  case ControlAxis::Pitch:
    return "pitch";
  case ControlAxis::Rudder:
    return "rudder";
  case ControlAxis::Throttle:
    return "throttle";
  case ControlAxis::ViewYaw:
    return "view yaw";
  case ControlAxis::Trim:
    return "trim";
  case ControlAxis::BrakeLeft:
    return "left brake";
  case ControlAxis::BrakeRight:
    return "right brake";
  case ControlAxis::ViewPitch:
    break;
  }
  return "view pitch";
}

Controls clamped(const Controls &c) {
  Controls out;
  for (int i = 0; i < kControlAxisCount; ++i) {
    const auto a = static_cast<ControlAxis>(i);
    const float v = c.axis(a);
    out.axis(a) = std::isnan(v) ? 0.f : std::clamp(v, controlAxisMin(a), 1.f);
  }
  return out;
}

} // namespace fuengine
