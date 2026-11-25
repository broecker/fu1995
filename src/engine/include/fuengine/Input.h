#pragma once
// Turns device input into Controls. The mapper knows nothing about windows or
// device APIs: the program feeds it key and axis changes (setKey, setAxis),
// and update() returns the Controls for this frame.
//
//   ControlMapper input = ControlMapper::defaultKeyboard();
//   ...  input.setKey(keys::kLeft, true);        // from the event loop
//   const Controls &c = input.update(frameSeconds);
//
// Keys are digital, so the mapper gives them travel: a held key moves its axis
// at a rate and the axis springs back when it is let go (Deflect), or the axis
// stays where the key left it, as a throttle lever does (Adjust). Joysticks,
// gamepads, pedals and throttle quadrants are analog: an AxisBinding maps a
// device axis onto a control with a scale, offset, dead zone and response
// curve. Both kinds can be bound at once; they add up.
//
// Codes are plain integers that the program chooses. The constants in `keys`
// are USB HID keyboard usage ids, which are also SDL2's SDL_Scancode values,
// so an SDL program passes event.key.keysym.scancode as it is (SdlInput.h).

#include <vector>

#include "fuengine/Controls.h"

namespace fuengine {

namespace keys {
inline constexpr int kA = 4, kD = 7, kE = 8, kI = 12, kJ = 13, kK = 14, kL = 15,
                     kQ = 20, kS = 22, kW = 26, kX = 27, kZ = 29;
inline constexpr int k1 = 30, k0 = 39; // the digit row: 1 ... 9, then 0
inline constexpr int kMinus = 45, kEquals = 46;
inline constexpr int kComma = 54, kPeriod = 55;
inline constexpr int kHome = 74, kPageUp = 75, kEnd = 77, kPageDown = 78;
inline constexpr int kRight = 79, kLeft = 80, kDown = 81, kUp = 82;
// Joystick and gamepad buttons share setKey(): a code past the keyboard's.
inline constexpr int buttonCode(int device, int button) {
  return 0x10000 + device * 0x100 + button;
}
// A hat (the thumb switch on a stick) is four buttons as far as a binding is
// concerned, so its directions get codes of their own past the buttons': up,
// right, down and left as direction 0 to 3. Holding one diagonally presses
// both of its directions, as the hardware reports it.
inline constexpr int kHatUp = 0, kHatRight = 1, kHatDown = 2, kHatLeft = 3;
inline constexpr int hatCode(int device, int hat, int direction) {
  return 0x20000 + device * 0x100 + hat * 4 + direction;
}
} // namespace keys

enum class KeyAction {
  Deflect, // held: move towards `value`; released: spring back to rest
  Adjust,  // held: move by `value` (+1 or -1) per rate; released: stay
  Set,     // pressed: jump to `value`
};

struct KeyBinding {
  int key = 0;
  ControlAxis control = ControlAxis::Roll;
  KeyAction action = KeyAction::Deflect;
  float value = 1;
  float rate = 0; // units per second; 0 = the mapper's KeyFeel
};

struct AxisBinding {
  int device = 0; // which joystick or gamepad, as the program numbers them
  int axis = 0;   // the device's axis
  ControlAxis control = ControlAxis::Roll;
  // control = scale * shaped(value) + offset, with value in -1 ... 1.
  // A throttle on a slider that reads -1 pushed forward: scale -0.5,
  // offset 0.5. A gamepad trigger that reads 0 ... 1: scale 1.
  float scale = 1;
  float offset = 0;
  float deadzone = 0; // fraction of the travel around 0 that reads 0
  float expo = 0;     // response curve: 0 linear ... 1 cubic (soft centre)
};

// How fast keys move an axis, in units per second.
struct KeyFeel {
  float deflect = 3.f; // full stick in a third of a second
  float center = 5.f;  // spring back
  float adjust = 0.5f; // throttle: idle to full in two seconds
  float trim = 0.2f;   // trim: neutral to full in five seconds
};

class ControlMapper {
public:
  // Arrow keys: stick (up pushes it forward). Z / X: rudder left / right.
  // = / -: throttle up / down; 1 ... 9, 0: throttle 10 ... 90 %, 100 %.
  // PageUp / PageDown: trim nose up / down, held. I / K / J / L: look up /
  // down / left / right.
  // A layout of our own, not the game's.
  static ControlMapper defaultKeyboard();

  KeyFeel feel;

  void bind(const KeyBinding &b) { keys_.push_back(b); }
  void bind(const AxisBinding &b) { axes_.push_back({b, 0.f}); }
  void clearBindings();
  const std::vector<KeyBinding> &keyBindings() const { return keys_; }
  std::vector<AxisBinding> axisBindings() const;

  // A key or button went down or up. Auto-repeat is harmless.
  void setKey(int key, bool down);
  // A device axis moved; value in -1 ... 1 (clamped).
  void setAxis(int device, int axis, float value);
  // Lets go of every key, e.g. when the window loses focus. Axes keep their
  // last value and levers (Adjust) stay put.
  void releaseAll();
  // Puts the keys' part of an axis at a value, e.g. the throttle where the
  // flight starts.
  void set(ControlAxis control, float value);

  // Advances the keys' travel by dt seconds and returns the Controls.
  const Controls &update(float dt);
  const Controls &controls() const { return controls_; }

private:
  struct BoundAxis {
    AxisBinding binding;
    float value = 0; // shaped, scaled and offset
  };
  bool held(int key) const;

  std::vector<KeyBinding> keys_;
  std::vector<BoundAxis> axes_;
  std::vector<int> down_;                 // keys held, unsorted
  float digital_[kControlAxisCount] = {}; // the keys' part of each axis
  Controls controls_;
};

} // namespace fuengine
