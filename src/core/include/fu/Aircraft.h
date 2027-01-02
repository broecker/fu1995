#pragma once
// The five aircraft of the game, and the numbers its files and code know them
// by.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace fu {

// The values are the game's own: a recording's header, a hoop course's scores
// and FLIGHT.EXE's current aircraft (0x19D5FC) hold them, and the resource ids
// count up by them. Tables with an entry per aircraft are in this order.
enum class Aircraft : int32_t {
  Extra = 0,     // Extra 300S
  Decathlon = 1, // Bellanca Decathlon
  Pitts = 2,     // Pitts S-2B
  Sukhoi = 3,    // Sukhoi Su-31
  Grob = 4,      // Grob G103 Twin II, the glider
};

inline constexpr std::array kAllAircraft{Aircraft::Extra, Aircraft::Decathlon,
                                         Aircraft::Pitts, Aircraft::Sukhoi,
                                         Aircraft::Grob};
inline constexpr size_t kAircraftCount = kAllAircraft.size();

// The game's number for an aircraft (0..4), also its place in a table.
constexpr int32_t aircraftIndex(Aircraft aircraft) {
  return static_cast<int32_t>(aircraft);
}
// And back; nullopt for a number that is none of them.
constexpr std::optional<Aircraft> aircraftFromIndex(int32_t index) {
  if (index < 0 || index >= static_cast<int32_t>(kAircraftCount))
    return std::nullopt;
  return static_cast<Aircraft>(index);
}

// The Grob has no engine: its throttle is the airbrake lever.
constexpr bool isGlider(Aircraft aircraft) {
  return aircraft == Aircraft::Grob;
}

// "Extra 300S" ... "Grob G103 Twin II".
const char *aircraftName(Aircraft aircraft);
// Its type's designation, as in a pilot's logbook: "EA-300S", "8KCAB", "S-2B",
// "SU-31", "G103".
const char *aircraftType(Aircraft aircraft);

// The aircraft's model in MODELRES.RES, 0x1a90..0x1a94.
constexpr uint16_t aircraftModel(Aircraft aircraft) {
  return static_cast<uint16_t>(0x1a90 + aircraftIndex(aircraft));
}
// Which aircraft that model is; nullopt for the other models.
constexpr std::optional<Aircraft> aircraftOfModel(uint16_t model) {
  return aircraftFromIndex(model - 0x1a90);
}
// The aircraft as seen from its cockpit (0x1a95..0x1a99; FLIGHT.EXE loads it
// with the others at 0x192DB): a simpler model whose origin is the pilot's
// eye. 0x1aa9..0x1aad are lower-detail versions.
constexpr uint16_t cockpitModel(Aircraft aircraft) {
  return static_cast<uint16_t>(0x1a95 + aircraftIndex(aircraft));
}

} // namespace fu
