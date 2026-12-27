// Tests for head tracking (src/flight/HeadTracker.h): opentrack's packets, and
// a socket that is sent some.

#ifdef _WIN32
#include <winsock2.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <thread>

#include "HeadTracker.h"

namespace fu {
namespace {

int failures = 0;
#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__,    \
                   #cond);                                                     \
      ++failures;                                                              \
    }                                                                          \
  } while (0)

using Packet = std::array<double, 6>;

bool about(float a, float b) { return std::abs(a - b) < 1e-4f; }

std::optional<HeadPose> parse(const Packet &p) {
  return parseOpentrack(std::as_bytes(std::span(p)));
}

void testParse() {
  // 10 cm to the left, 5 up, 20 closer to the panel; 30° right, 15 up, 5 left.
  const auto p = parse({10, 5, -20, 30, 15, 5});
  CHECK(p.has_value());
  if (p) {
    CHECK(about(p->offset.x, -0.10f) && about(p->offset.y, 0.05f) &&
          about(p->offset.z, -0.20f));
    CHECK(about(p->yaw, 30) && about(p->pitch, 15) && about(p->roll, 5));
  }
  const auto outside = parse({-500, 500, 500, 400, -100, 0});
  CHECK(outside && about(outside->offset.x, 0.35f) &&
        about(outside->offset.y, 0.25f) && about(outside->offset.z, 0.2f) &&
        about(outside->yaw, 180) && about(outside->pitch, -90));
  CHECK(!parse({0, 0, 0, std::numeric_limits<double>::quiet_NaN(), 0, 0}));
  CHECK(!parse({0, std::numeric_limits<double>::infinity(), 0, 0, 0, 0}));
  const std::array<double, 7> longer{};
  CHECK(!parseOpentrack(std::as_bytes(std::span(longer))));
  CHECK(!parseOpentrack(std::as_bytes(std::span(longer)).first(47)));
  CHECK(!parseOpentrack({}));
}

// As opentrack: from any port, to one of this machine.
void send(int port, const void *data, int size) {
  const auto s = ::socket(AF_INET, SOCK_DGRAM, 0);
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_port = htons(static_cast<uint16_t>(port));
  to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  CHECK(::sendto(s, static_cast<const char *>(data), size, 0,
                 reinterpret_cast<const sockaddr *>(&to), sizeof to) == size);
#ifdef _WIN32
  closesocket(s);
#else
  ::close(s);
#endif
}

void send(int port, const Packet &p) { send(port, p.data(), sizeof p); }

// Until the packet is there, no time passing for the tracker.
void waitFor(HeadTracker &t, int port, float yaw) {
  for (int i = 0; i < 200; ++i) {
    t.update(port, 0);
    if (t.tracking() && about(t.pose().yaw, yaw)) return;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
}

void testListening() {
  HeadTracker t;
  t.update(0, 1);
  CHECK(!t.tracking() && t.problem().empty());

  // A port nobody has.
  int port = 42420;
  for (; port < 42520; ++port) {
    t.update(port, 0);
    if (t.problem().empty()) break;
  }
  CHECK(t.problem().empty() && !t.tracking());

  HeadTracker other; // it is taken now
  other.update(port, 0);
  CHECK(!other.problem().empty());

  send(port, {0, 0, 0, 10, 0, 0});
  send(port, "junk", 4);
  const std::array<double, 7> longer{1, 1, 1, 1, 1, 1, 1};
  send(port, longer.data(), sizeof longer);
  waitFor(t, port, 0); // no time passes, so it is still in the middle
  CHECK(t.tracking() && t.pose().yaw == 0);
  t.update(port, 0.25f);
  CHECK(about(t.pose().yaw, 5)); // on the way
  t.update(port, 0.25f);
  CHECK(about(t.pose().yaw, 10));

  // The newest of several counts.
  send(port, {0, 0, 0, 20, 0, 0});
  send(port, {0, 0, 0, 30, 0, 0});
  waitFor(t, port, 30);
  CHECK(about(t.pose().yaw, 30));

  // opentrack is closed: held for a moment, then back to the middle.
  t.update(port, 0.9f);
  CHECK(t.tracking() && about(t.pose().yaw, 30));
  t.update(port, 0.25f);
  CHECK(!t.tracking() && about(t.pose().yaw, 15));
  t.update(port, 0.25f);
  CHECK(t.pose().yaw == 0);

  // Switched off, the port is free for the other, which tries again by itself.
  t.update(0, 0);
  other.update(port, 3);
  CHECK(other.problem().empty());
}

} // namespace
} // namespace fu

int main() {
#ifdef _WIN32
  WSADATA data;
  WSAStartup(MAKEWORD(2, 2), &data);
#endif
  using namespace fu;
  testParse();
  testListening();
  if (failures) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("all head tracking tests passed\n");
  return 0;
}
