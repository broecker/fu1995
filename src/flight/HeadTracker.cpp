#include "HeadTracker.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <system_error>

namespace fu {
namespace {

constexpr float kSilence = 1.f; // seconds without a packet: opentrack is gone
constexpr float kEase = 0.5f;   // seconds from the middle to the pose
constexpr float kRetry = 2.f;

#ifdef _WIN32
using Handle = SOCKET;
constexpr Handle kNone = INVALID_SOCKET;
int lastError() { return WSAGetLastError(); }
void closeSocket(Handle s) { closesocket(s); }
bool dontWait(Handle s) {
  u_long on = 1;
  return ioctlsocket(s, FIONBIO, &on) == 0;
}
#else
using Handle = int;
constexpr Handle kNone = -1;
int lastError() { return errno; }
void closeSocket(Handle s) { ::close(s); }
bool dontWait(Handle s) {
  const int flags = fcntl(s, F_GETFL, 0);
  return flags >= 0 && fcntl(s, F_SETFL, flags | O_NONBLOCK) == 0;
}
#endif

} // namespace

std::optional<HeadPose> parseOpentrack(std::span<const std::byte> packet) {
  // As the sender has them in memory: x, y, z (cm), yaw, pitch, roll (degrees).
  std::array<double, 6> v;
  if (packet.size() != sizeof v) return std::nullopt;
  std::memcpy(v.data(), packet.data(), sizeof v);
  for (double d : v)
    if (!std::isfinite(d)) return std::nullopt;
  const auto within = [](double d, double least, double most) {
    return static_cast<float>(std::clamp(d, least, most));
  };
  // opentrack's x grows to the left (its own turning of the position with the
  // head, and what it sends to other simulators, have it so).
  HeadPose p;
  p.offset = {within(-v[0] / 100, -0.35, 0.35), within(v[1] / 100, -0.25, 0.25),
              within(v[2] / 100, -0.5, 0.2)};
  p.yaw = within(v[3], -180, 180);
  p.pitch = within(v[4], -90, 90);
  p.roll = within(v[5], -90, 90);
  return p;
}

struct HeadTracker::Socket {
  // Throws, saying why not.
  explicit Socket(int port) {
#ifdef _WIN32
    WSADATA data;
    if (const int e = WSAStartup(MAKEWORD(2, 2), &data))
      throw std::system_error(e, std::system_category());
#endif
    handle = ::socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_port = htons(static_cast<uint16_t>(port));
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (handle == kNone || !dontWait(handle) ||
        ::bind(handle, reinterpret_cast<const sockaddr *>(&at), sizeof at) !=
            0) {
      const int e = lastError();
      close();
      throw std::system_error(e, std::system_category());
    }
  }
  ~Socket() { close(); }
  Socket(const Socket &) = delete;
  Socket &operator=(const Socket &) = delete;

  // The next packet's size, cut to the buffer's; nothing if none is waiting.
  std::optional<size_t> receive(std::span<std::byte> into) {
    const auto n = ::recv(handle, reinterpret_cast<char *>(into.data()),
                          static_cast<int>(into.size()), 0);
    if (n >= 0) return static_cast<size_t>(n);
#ifdef _WIN32
    if (lastError() == WSAEMSGSIZE) return into.size(); // it was longer
#endif
    return std::nullopt;
  }

private:
  void close() {
    if (handle != kNone) closeSocket(handle);
#ifdef _WIN32
    WSACleanup();
#endif
  }
  Handle handle = kNone;
};

HeadTracker::HeadTracker() = default;
HeadTracker::~HeadTracker() = default;

void HeadTracker::update(int port, float dt) {
  if (port != port_) {
    port_ = port;
    socket_.reset();
    problem_.clear();
    tracking_ = false;
    retry_ = 0;
  }
  if (port_ && !socket_ && (retry_ -= dt) <= 0) {
    try {
      socket_ = std::make_unique<Socket>(port_);
      problem_.clear();
    } catch (const std::system_error &e) {
      problem_ = "can't listen on port " + std::to_string(port_) + ": " +
                 e.code().message();
      retry_ = kRetry;
    }
  }
  silent_ += dt;
  if (socket_) {
    // opentrack sends 250 a second; only the newest counts. One byte more than
    // a packet has, to tell a longer one. Not without end, whoever sends.
    std::array<std::byte, 6 * sizeof(double) + 1> buffer;
    for (int i = 0; i < 4096; ++i) {
      const auto size = socket_->receive(buffer);
      if (!size) break;
      if (const auto p = parseOpentrack(std::span(buffer).first(*size))) {
        newest_ = *p;
        silent_ = 0;
        tracking_ = true;
      }
    }
  }
  if (silent_ > kSilence) tracking_ = false;
  share_ = std::clamp(share_ + (tracking_ ? dt : -dt) / kEase, 0.f, 1.f);
}

HeadPose HeadTracker::pose() const {
  HeadPose p = newest_;
  p.offset *= share_;
  p.yaw *= share_;
  p.pitch *= share_;
  p.roll *= share_;
  return p;
}

} // namespace fu
