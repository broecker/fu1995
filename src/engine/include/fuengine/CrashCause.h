#pragma once

namespace fuengine {

// What wrecked an aircraft.
enum class CrashCause {
  None,
  Ground,   // it hit the ground other than on its wheels, or too hard
  Load,     // more g than it can take, in the air
  Airspeed, // too fast
  Spin,     // it turned so fast that it broke up
};

// A few words for the pilot: "broke up under the load".
constexpr const char *crashText(CrashCause cause) {
  switch (cause) {
  case CrashCause::Load:
    return "broke up under the load";
  case CrashCause::Airspeed:
    return "broke up: too fast";
  case CrashCause::Spin:
    return "broke up spinning";
  case CrashCause::None:
  case CrashCause::Ground:
    break;
  }
  return "crashed";
}

} // namespace fuengine
