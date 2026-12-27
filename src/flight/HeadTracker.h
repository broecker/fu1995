#pragma once
// Head tracking: where the pilot's real head is, from opentrack
// (https://github.com/opentrack/opentrack), a program for Windows and Linux
// that follows it with a webcam or a tracker. Its output "UDP over network"
// sends six doubles at a time to a port of this machine.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>

#include <glm/glm.hpp>

namespace fu {

// The head, from where it is when the pilot sits and looks straight ahead.
struct HeadPose {
  glm::vec3 offset{0.f};              // metres: right, up, back
  float yaw = 0, pitch = 0, roll = 0; // degrees: to the right, up, to the left
};

// One of opentrack's packets; nothing if it isn't one. A head that is out of
// the cockpit is held at its edge.
std::optional<HeadPose> parseOpentrack(std::span<const std::byte> packet);

// Listens for them. Only programs on this machine are heard.
class HeadTracker {
public:
  static constexpr int kDefaultPort = 4242; // opentrack's

  HeadTracker();
  ~HeadTracker();
  HeadTracker(const HeadTracker &) = delete;
  HeadTracker &operator=(const HeadTracker &) = delete;

  // Once a frame, dt seconds after the last: takes what has arrived at this
  // port. 0: stops listening. A port that can't be had is tried again.
  void update(int port, float dt);

  // The newest. It goes back to the middle when opentrack is silent, and moves
  // there and back without a jump.
  HeadPose pose() const;
  bool tracking() const { return tracking_; } // opentrack is sending
  const std::string &problem() const { return problem_; } // empty: none

private:
  struct Socket;
  std::unique_ptr<Socket> socket_; // null: not listening
  int port_ = 0;
  HeadPose newest_;
  bool tracking_ = false;
  float silent_ = 0; // seconds since the last packet
  float retry_ = 0;  // seconds to the next try to listen
  float share_ = 0;  // 0: the middle ... 1: the newest pose
  std::string problem_;
};

} // namespace fu
