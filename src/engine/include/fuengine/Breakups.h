#pragma once

namespace fuengine {

// How much an aircraft takes, as the player sets it. The limits are the
// aircraft's own times a margin: the game's Options menu calls it "Plane
// Strength" and has the first two (0x1895F0); never breaking is ours.
struct Breakups {
  enum class Air {
    Strict, // 1.5 times the limits, the Sukhoi 1.3; harder on landings too
    Normal, // 1.8 times, the Sukhoi 1.6: what the game starts with
    Never,
  };
  Air air = Air::Strict;
  bool ground = true; // hitting the ground wrecks it

  bool operator==(const Breakups &) const = default;
};

} // namespace fuengine
