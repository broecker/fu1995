#include "fuengine/Input.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace fuengine {
namespace {

float clampAxis(ControlAxis a, float v) {
  return std::clamp(v, controlAxisMin(a), 1.f);
}

float approach(float from, float to, float maxStep) {
  const float d = to - from;
  return std::abs(d) <= maxStep ? to : from + std::copysign(maxStep, d);
}

// The part of the travel in use, the dead zone, the response curve, then scale
// and offset.
float shape(const AxisBinding &b, float v) {
  if (std::isnan(v)) v = b.middle;
  const float side = v < b.middle ? b.middle - b.low : b.high - b.middle;
  v = side > 0 ? std::clamp((v - b.middle) / side, -1.f, 1.f) : 0.f;
  const float dz = std::clamp(b.deadzone, 0.f, 0.95f);
  const float mag = std::abs(v);
  v = mag <= dz ? 0.f : std::copysign((mag - dz) / (1.f - dz), v);
  const float e = std::clamp(b.expo, 0.f, 1.f);
  v = (1.f - e) * v + e * v * v * v;
  return b.scale * v + b.offset;
}

} // namespace

ControlMapper ControlMapper::defaultKeyboard() {
  using enum ControlAxis;
  using enum KeyAction;
  ControlMapper m;
  m.bind(KeyBinding{keys::kLeft, Roll, Deflect, -1.f});
  m.bind(KeyBinding{keys::kA, Roll, Deflect, -1.f});
  m.bind(KeyBinding{keys::kRight, Roll, Deflect, 1.f});
  m.bind(KeyBinding{keys::kD, Roll, Deflect, 1.f});
  m.bind(KeyBinding{keys::kUp, Pitch, Deflect, -1.f}); // stick forward
  m.bind(KeyBinding{keys::kW, Pitch, Deflect, -1.f});
  m.bind(KeyBinding{keys::kDown, Pitch, Deflect, 1.f});
  m.bind(KeyBinding{keys::kS, Pitch, Deflect, 1.f});
  m.bind(KeyBinding{keys::kZ, Rudder, Deflect, -1.f});
  m.bind(KeyBinding{keys::kX, Rudder, Deflect, 1.f});
  m.bind(KeyBinding{keys::kEquals, Throttle, Adjust, 1.f});
  m.bind(KeyBinding{keys::kMinus, Throttle, Adjust, -1.f});
  for (int i = 0; i < 10; ++i) // 1 ... 9 and 0: 10 % ... 100 %
    m.bind(KeyBinding{keys::k1 + i, Throttle, Set, (i + 1) / 10.f});
  m.bind(KeyBinding{keys::kJ, ViewYaw, Deflect, -1.f});
  m.bind(KeyBinding{keys::kL, ViewYaw, Deflect, 1.f});
  m.bind(KeyBinding{keys::kI, ViewPitch, Deflect, 1.f});
  m.bind(KeyBinding{keys::kK, ViewPitch, Deflect, -1.f});
  m.bind(KeyBinding{keys::kPageUp, Trim, Adjust, -1.f});
  m.bind(KeyBinding{keys::kPageDown, Trim, Adjust, 1.f}); // nose up
  for (const auto &[key, brake] :
       {std::pair{keys::kB, BrakeLeft}, std::pair{keys::kB, BrakeRight},
        std::pair{keys::kComma, BrakeLeft},
        std::pair{keys::kPeriod, BrakeRight}})
    m.bind(KeyBinding{key, brake, Deflect, 1.f});
  return m;
}

void ControlMapper::clearBindings() {
  keys_.clear();
  axes_.clear();
  down_.clear();
}

void ControlMapper::unbindDevice(int device) {
  std::erase_if(axes_, [device](const BoundAxis &a) {
    return a.binding.device == device;
  });
  std::erase_if(keys_, [device](const KeyBinding &b) {
    return keys::keySource(b.key).device == device;
  });
  std::erase_if(down_, [device](int key) {
    return keys::keySource(key).device == device;
  });
}

std::vector<AxisBinding> ControlMapper::axisBindings() const {
  std::vector<AxisBinding> out;
  for (const auto &a : axes_) out.push_back(a.binding);
  return out;
}

bool ControlMapper::held(int key) const {
  return std::find(down_.begin(), down_.end(), key) != down_.end();
}

void ControlMapper::setKey(int key, bool down) {
  const bool was = held(key);
  if (down && !was) {
    down_.push_back(key);
    for (const auto &b : keys_)
      if (b.key == key && b.action == KeyAction::Set) set(b.control, b.value);
  } else if (!down && was) {
    std::erase(down_, key);
  }
}

void ControlMapper::setAxis(int device, int axis, float value) {
  for (auto &a : axes_) {
    if (a.binding.device != device || a.binding.axis != axis) continue;
    a.value = shape(a.binding, value);
    // A lever (throttle, trim wheel) is where it is: it replaces what the
    // keys set, and the keys then adjust from there until it moves again.
    if (controlAxisIsLever(a.binding.control)) set(a.binding.control, a.value);
  }
}

void ControlMapper::releaseAll() { down_.clear(); }

void ControlMapper::set(ControlAxis control, float value) {
  if (std::isnan(value)) return;
  digital_[static_cast<int>(control)] = clampAxis(control, value);
}

const Controls &ControlMapper::update(float dt) {
  dt = std::isfinite(dt) ? std::max(dt, 0.f) : 0.f;
  for (int i = 0; i < kControlAxisCount; ++i) {
    const auto control = static_cast<ControlAxis>(i);
    float &d = digital_[i];

    bool springs = false, deflecting = false;
    float target = 0, rate = 0, adjust = 0;
    for (const auto &b : keys_) {
      if (b.control != control) continue;
      if (b.action == KeyAction::Deflect) {
        springs = true;
        if (!held(b.key)) continue;
        deflecting = true;
        target += b.value; // opposite keys cancel
        rate = std::max(rate, b.rate > 0 ? b.rate : feel.deflect);
      } else if (b.action == KeyAction::Adjust && held(b.key)) {
        const float standard =
            control == ControlAxis::Trim ? feel.trim : feel.adjust;
        adjust += b.value * (b.rate > 0 ? b.rate : standard);
      }
    }
    if (deflecting)
      d = approach(d, clampAxis(control, target), rate * dt);
    else if (springs)
      d = approach(d, 0.f, feel.center * dt);
    d = clampAxis(control, d + adjust * dt);

    float v = d;
    if (!controlAxisIsLever(control)) // a lever went into d already
      for (const auto &a : axes_)
        if (a.binding.control == control) v += a.value;
    controls_.axis(control) = clampAxis(control, v);
  }
  return controls_;
}

} // namespace fuengine
