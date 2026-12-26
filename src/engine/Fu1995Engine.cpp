#include "fuengine/Fu1995Engine.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

#include <glm/gtc/quaternion.hpp>

#include "fuengine/Fu1995SetUp.h"
#include "fuview/GameData.h"

namespace fuengine {
namespace {

using S = fufixed::Fixed16;
constexpr char kMagic[8] = {'F', 'U', '1', '9', '9', '5', 'P', '1'};
constexpr double kRpmPerRadPerSecond = 0x97D70 / 65536.0; // 0x4FCE4

std::string &fileSetting() {
  static std::string path;
  return path;
}

S fixed(double v) { return S::from(v); }

} // namespace

void Fu1995Engine::setParametersFile(std::string path) {
  fileSetting() = std::move(path);
}

std::string Fu1995Engine::parametersFile() {
  if (!fileSetting().empty()) return fileSetting();
  if (const char *env = std::getenv("FU1995_PARAMS")) return env;
  return "fu1995.params";
}

bool Fu1995Engine::createParametersFile(const fuview::GameFiles &game) {
  namespace fs = std::filesystem;
  const std::string path = parametersFile();
  if (fs::exists(path)) return false;
  const auto exe = game.find("FLIGHT.EXE");
  if (!exe) throw std::runtime_error("no FLIGHT.EXE in " + game.source());
  const fuview::Bytes file = fu1995::parametersFile(game.read(*exe));
  // Under another name first, so that a half-written file is never taken for
  // a whole one.
  const std::string unfinished = path + ".new";
  fuview::writeFile(unfinished, file);
  fs::rename(unfinished, path);
  return true;
}

// The file: 8 bytes of magic, a count of aircraft, then for each its index,
// the number of values and the values (raw 16.16, little-endian), in the
// order of fu1995::forEachParameter.
bool Fu1995Engine::loadParameters(const std::string &path, Aircraft aircraft,
                                  fu1995::Parameters<fufixed::Fixed16> &out,
                                  std::string *error) {
  auto fail = [&](const std::string &why) {
    if (error) *error = path + ": " + why;
    return false;
  };
  std::ifstream in(path, std::ios::binary);
  if (!in)
    return fail("cannot open (fu_flight --data DATA makes it from your game)");
  char magic[8];
  int32_t count = 0;
  if (!in.read(magic, 8) || std::memcmp(magic, kMagic, 8) != 0)
    return fail("not a parameters file");
  in.read(reinterpret_cast<char *>(&count), 4);
  for (int32_t k = 0; in && k < count; ++k) {
    int32_t index = 0, n = 0;
    in.read(reinterpret_cast<char *>(&index), 4);
    in.read(reinterpret_cast<char *>(&n), 4);
    if (!in || n < 0 || n > 100000) break;
    std::vector<int32_t> values(size_t(n), 0);
    in.read(reinterpret_cast<char *>(values.data()), std::streamsize(4 * n));
    if (!in) break;
    if (index != aircraftIndex(aircraft)) continue;
    size_t at = 0;
    bool fits = true;
    fu1995::forEachParameter(out, [&](const char *, S *p, int count, uint32_t) {
      for (int i = 0; i < count; ++i) {
        if (at >= values.size()) {
          fits = false;
          return;
        }
        p[i] = S::fromRaw(values[at++]);
      }
    });
    if (!fits || at != values.size())
      return fail("written for another version of the port");
    return true;
  }
  return fail("has no " + std::string(aircraftName(aircraft)));
}

const EngineInfo &Fu1995Engine::info() const {
  static const EngineInfo info{
      kId, "Flight Unlimited (1995)",
      "The game's own flight model, ported from FLIGHT.EXE and checked "
      "against it to the bit. Needs a parameters file made from your own "
      "game (fu_flight --data makes it). No undercarriage yet: start in the "
      "air.",
      float(kStepRaw / 65536.0), true};
  return info;
}

void Fu1995Engine::reset(const AircraftSetup &setup,
                         const AircraftState &start) {
  world_ = worldOf(setup);
  state_ = start;
  auto &m = *model_;
  m = fu1995::Model<S>{};
  ready_ = loadParameters(parametersFile(), setup.aircraft, m.params, &error_);
  if (!ready_) {
    state_.crashed = true;
    return;
  }
  error_.clear();
  m.aircraft = setup.aircraft;

  // The game's body axes: x aft, y right, z up.
  const glm::mat3 &a = start.axes;
  const glm::mat3 body(-a[1], a[0], a[2]);
  glm::quat q = glm::normalize(glm::quat_cast(body));
  const float w[4] = {q.w, q.x, q.y, q.z};
  // Body rates about (aft, right, up) from (right, forward, up).
  const glm::vec3 &av = start.angularVelocity;
  const glm::quat rate = q * glm::quat(0.f, -av.y, av.x, av.z) * 0.5f;
  const float dw[4] = {rate.w, rate.x, rate.y, rate.z};
  auto &b = m.body;
  for (int i = 0; i < 3; ++i) {
    b.s[i].x = fixed(start.position[i]);
    b.s[i].v = fixed(start.velocity[i]);
  }
  for (int i = 0; i < 4; ++i) {
    b.q(i).x = fixed(w[i]);
    b.q(i).v = fixed(dw[i]);
  }
  if (!isGlider(setup.aircraft))
    b.s[11].v = fixed(std::max(0.f, start.rpm) / kRpmPerRadPerSecond);
  m.engineSpeed = b.s[11].v;
  for (int i = 0; i < 3; ++i) m.wind[i] = fixed(world_->wind[i]);
  m.atmosphere(b.s[2].x);
  m.controls(0, 0, 0, 0);
  publish();
}

void Fu1995Engine::step(const Controls &c, float) {
  if (!ready_ || state_.crashed) return;
  auto &m = *model_;
  auto position = [](float v) {
    return int(std::lround(std::clamp(v, -1.f, 1.f) * 127.f));
  };
  const int lever = int(std::lround(std::clamp(c.throttle, 0.f, 1.f) * 127.f));
  m.controls(position(elevatorInput(c)), position(c.roll), position(c.rudder),
             lever);
  m.step(S::fromRaw(kStepRaw));
  state_.time += kStepRaw / 65536.0;
  publish();
  const double ground = world_->ground(state_.position.x, state_.position.y);
  if (state_.position.z <= ground) {
    state_.position.z = ground;
    state_.onGround = true;
    state_.crashed = true;
  }
  if (m.crashed) state_.crashed = true;
}

void Fu1995Engine::stateOf(const fu1995::Model<fufixed::Fixed16> &m,
                           AircraftState &state) {
  const auto &b = m.body;
  for (int i = 0; i < 3; ++i) {
    state.position[i] = b.s[i].x.value();
    state.velocity[i] = float(b.s[i].v.value());
    state.acceleration[i] = float(b.s[i].a.value());
  }
  glm::quat q(float(b.q(0).x.value()), float(b.q(1).x.value()),
              float(b.q(2).x.value()), float(b.q(3).x.value()));
  if (glm::length(q) > 0.f) {
    const glm::mat3 body = glm::mat3_cast(glm::normalize(q));
    state.axes = glm::mat3(body[1], -body[0], body[2]);
  }
  // omega: about (right, aft, up) in the game's order (0x1AC691..699).
  state.angularVelocity =
      glm::vec3(float(m.omega[0].value()), -float(m.omega[1].value()),
                float(m.omega[2].value()));
  state.elevator = float(m.elevator.value());
  state.aileron = float(m.aileron.value());
  state.rudder = float(m.rudder.value());
  state.rpm = isGlider(m.aircraft)
                  ? float(m.throttle.value())
                  : float(b.s[11].v.value() * kRpmPerRadPerSecond);
  state.load = float(m.aero.load.value());
  state.airspeed = float(m.aero.air[0].value());
  // The eye takes half of each spring (0x38144): slot 7 to the right, slot 8
  // up.
  state.head = glm::vec3(float((S::fromRaw(0x8000) * b.s[7].x).value()), 0.f,
                         float((S::fromRaw(0x8000) * b.s[8].x).value()));
}

void Fu1995Engine::publish() {
  stateOf(*model_, state_);
  state_.onGround = false;
}

} // namespace fuengine
