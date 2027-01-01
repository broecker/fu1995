#include "fuengine/Fu1995Engine.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

#include <glm/gtc/quaternion.hpp>

#include "fu/GameData.h"
#include "fuengine/Fu1995SetUp.h"

namespace fuengine {
namespace {

using S = fufixed::Fixed16;
constexpr char kMagic[8] = {'F', 'U', '1', '9', '9', '5', 'P', '1'};
constexpr float kStanding = 0.5f; // m/s: slower is standing still
constexpr double kRpmPerRadPerSecond = 0x97D70 / 65536.0; // 0x4FCE4

std::string &fileSetting() {
  static std::string path;
  return path;
}

// Made from the game's FLIGHT.EXE, as a parameters file holds them.
fu::Bytes &gameParameters() {
  static fu::Bytes parameters;
  return parameters;
}

S fixed(double v) { return S::from(v); }

// How far from its origin the aircraft may get, in metres.
constexpr double kOriginReach = 16384;

} // namespace

void Fu1995Engine::setParametersFile(std::string path) {
  fileSetting() = std::move(path);
}

void Fu1995Engine::setGame(const fu::GameFiles &game) {
  const auto exe = game.find("FLIGHT.EXE");
  if (!exe) throw std::runtime_error("no FLIGHT.EXE in " + game.source());
  try {
    gameParameters() = fu1995::parametersFile(game.read(*exe));
  } catch (const std::exception &e) {
    throw std::runtime_error(std::string(e.what()) + ": " + game.where(*exe));
  }
}

bool Fu1995Engine::findParameters(Aircraft aircraft,
                                  fu1995::Parameters<fufixed::Fixed16> &out,
                                  std::string *error) {
  if (!fileSetting().empty())
    return loadParameters(fileSetting(), aircraft, out, error);
  if (const char *env = std::getenv("FU1995_PARAMS"); env && *env)
    return loadParameters(env, aircraft, out, error);
  if (!gameParameters().empty())
    return parseParameters(gameParameters(), "FLIGHT.EXE", aircraft, out,
                           error);
  if (error)
    *error =
        "they come from the game's data (its CD image next to the program, or "
        "--data)";
  return false;
}

// The file: 8 bytes of magic, a count of aircraft, then for each its index,
// the number of values and the values (raw 16.16, little-endian), in the
// order of fu1995::forEachParameter.
bool Fu1995Engine::parseParameters(fu::ByteView file, const std::string &name,
                                   Aircraft aircraft,
                                   fu1995::Parameters<fufixed::Fixed16> &out,
                                   std::string *error) {
  auto fail = [&](const std::string &why) {
    if (error) *error = name + ": " + why;
    return false;
  };
  if (file.size() < 12 || std::memcmp(file.data(), kMagic, 8) != 0)
    return fail("not a parameters file");
  try {
    const int32_t count = fu::readI32(file, 8);
    size_t at = 12;
    for (int32_t k = 0; k < count; ++k) {
      const int32_t index = fu::readI32(file, at);
      const int32_t n = fu::readI32(file, at + 4);
      if (n < 0 || n > 100000) return fail("damaged");
      const fu::ByteView values = fu::subspan(file, at + 8, 4 * size_t(n));
      at += 8 + values.size();
      if (index != aircraftIndex(aircraft)) continue;
      size_t next = 0;
      fu1995::forEachParameter(
          out, [&](const char *, S *p, int count, uint32_t) {
            for (int i = 0; i < count; ++i, next += 4)
              if (next < values.size())
                p[i] = S::fromRaw(fu::readI32(values, next));
          });
      if (next != values.size())
        return fail("written for another version of the port");
      return true;
    }
  } catch (const fu::FormatError &) {
    return fail("cut short");
  }
  return fail("has no " + std::string(aircraftName(aircraft)));
}

bool Fu1995Engine::loadParameters(const std::string &path, Aircraft aircraft,
                                  fu1995::Parameters<fufixed::Fixed16> &out,
                                  std::string *error) {
  fu::Bytes file;
  try {
    file = fu::readFile(path);
  } catch (const std::exception &e) {
    if (error) *error = e.what();
    return false;
  }
  return parseParameters(file, path, aircraft, out, error);
}

const EngineInfo &Fu1995Engine::info() const {
  static const EngineInfo info{
      kId, "Flight Unlimited (1995)",
      "The game's own flight model, ported from FLIGHT.EXE and checked "
      "against it to the bit. Its parameters come from your own game's "
      "data.",
      float(kStepRaw / 65536.0), true};
  return info;
}

void Fu1995Engine::reset(const AircraftSetup &setup,
                         const AircraftState &start) {
  world_ = worldOf(setup);
  state_ = start;
  auto &m = *model_;
  m = fu1995::Model<S>{};
  ready_ = findParameters(setup.aircraft, m.params, &error_);
  if (!ready_) {
    state_.crashed = true;
    return;
  }
  error_.clear();
  m.aircraft = setup.aircraft;
  setBreakups(breakups_);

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
  origin_ = {0.0, 0.0};
  for (int i = 0; i < 2; ++i)
    if (std::abs(start.position[i]) > kOriginReach)
      origin_[i] = std::round(start.position[i]);
  b.s[0].x = fixed(start.position.x - origin_.x);
  b.s[1].x = fixed(start.position.y - origin_.y);
  b.s[2].x = fixed(start.position.z);
  for (int i = 0; i < 3; ++i) b.s[i].v = fixed(start.velocity[i]);
  for (int i = 0; i < 4; ++i) {
    b.q(i).x = fixed(w[i]);
    b.q(i).v = fixed(dw[i]);
  }
  if (!isGlider(setup.aircraft))
    b.s[11].v = fixed(std::max(0.f, start.rpm) / kRpmPerRadPerSecond);
  m.engineSpeed = b.s[11].v;
  m.atmosphere(b.s[2].x);
  m.controls(0, 0, 0, 0);
  m.limitAlongNose = world_->anyRunwayDirection;
  setOrigin(origin_);
  closedLever_ = -1;
  parked_ = start.onGround && !start.crashed &&
            glm::length(start.velocity) < kStanding;
  if (parked_) settle(); // in still air (0x616F1)
  m.towed = start.towed && !start.crashed && tow(start.time);
  m.weather = [this](fu1995::Model<S> &model) { feelAir(model); };
  publish();
}

void Fu1995Engine::setBreakups(const Breakups &breakups) {
  breakups_ = breakups;
  model_->strict = breakups.air != Breakups::Air::Normal;
}

void Fu1995Engine::setOrigin(glm::dvec2 origin) {
  origin_ = origin;
  model_->ground = [world = world_, origin](S x, S y) {
    return fixed(world->ground(origin.x + x.value(), origin.y + y.value()));
  };
}

void Fu1995Engine::followAircraft() {
  auto &m = *model_;
  glm::dvec2 origin = origin_;
  for (int i = 0; i < 2; ++i) {
    const double at = m.body.s[i].x.value();
    if (std::abs(at) <= kOriginReach) continue;
    const double moved = std::round(at);
    origin[i] += moved;
    m.body.s[i].x -= fixed(moved);
    m.lastGood.s[i].x -= fixed(moved);
  }
  if (origin != origin_) setOrigin(origin);
}

void Fu1995Engine::feelAir(fu1995::Model<S> &m) const {
  const glm::dvec3 at(origin_.x + m.eval.x[0].value(),
                      origin_.y + m.eval.x[1].value(), m.eval.x[2].value());
  const glm::vec3 air = airAt(*world_, at);
  for (int i = 0; i < 3; ++i) m.wind[i] = fixed(air[i]);
  // Looking for thermals, the game works the air's density out again, for this
  // height, where 0x39274 took the height the step began at.
  if (weather() && at.z > weather()->liftFrom()) m.atmosphere(m.eval.x[2]);
}

// The game puts the aircraft just above the ground, its propeller standing,
// and runs a frame of 10 s (0x616F5).
void Fu1995Engine::settle() {
  auto &m = *model_;
  m.body.s[11].v = m.engineSpeed = S{};
  m.brakeLeft = m.brakeRight = true;
  for (int i = 0; i < int(10 * 65536 / kStepRaw) && !m.crashed; ++i)
    m.step(S::fromRaw(kStepRaw));
}

// The tow plane at the step's start, for all of it: the game moves it once a
// frame.
void Fu1995Engine::followTow() {
  auto &m = *model_;
  if (!m.towed) return;
  const fu::Recording *plane = tow(state_.time);
  m.towed = plane != nullptr;
  if (!plane) return;
  const fu::RecordingSample s = plane->at(float(state_.time));
  for (int i = 0; i < 3; ++i) {
    m.towAt[i] = fixed(s.position[i] - (i < 2 ? origin_[i] : 0.0));
    m.towSpeed[i] = fixed(s.velocity[i]);
  }
}

void Fu1995Engine::step(const Controls &c, float) {
  if (!ready_ || state_.crashed) return;
  auto &m = *model_;
  auto position = [](float v) {
    return int(std::lround(std::clamp(v, -1.f, 1.f) * 127.f));
  };
  const int set = int(std::lround(std::clamp(c.throttle, 0.f, 1.f) * 127.f));
  if (set != closedLever_) closedLever_ = -1;
  const int lever = closedLever_ < 0 ? set : 0;
  if (lever > 0) parked_ = false;
  m.brakeLeft = parked_ || c.brakeLeft > 0.5f; // on or off, in the game
  m.brakeRight = parked_ || c.brakeRight > 0.5f;
  m.controls(position(elevatorInput(c)), position(c.roll), position(c.rudder),
             lever);
  followTow();
  m.step(S::fromRaw(kStepRaw));
  followAircraft();
  state_.time += kStepRaw / 65536.0;
  publish();
  if (m.noseStruck) closedLever_ = set;
  CrashCause cause = m.crashed ? CrashCause::Spin : m.failure();
  const bool inAir = breakups_.air != Breakups::Air::Never;
  const bool byGround =
      cause == CrashCause::Ground || (cause == CrashCause::Spin && m.touching);
  if (cause != CrashCause::None && !(byGround ? breakups_.ground : inAir)) {
    // It holds. One that spun too fast flies on from its last sound attitude.
    cause = CrashCause::None;
    m.crashed = 0;
  }
  if (!inAir) state_.loadShare = state_.speedShare = 0.f; // nor does it creak
  if (cause == CrashCause::None) return;
  if (cause != CrashCause::Spin && m.overstressed()) m.tumble();
  m.towed = false;
  publish();
  state_.crashed = true;
  state_.cause = cause;
  // As the game leaves them: no load, no speed through the air, no engine.
  state_.load = state_.airspeed = 0.f;
  state_.loadShare = state_.speedShare = 0.f;
  if (!isGlider(m.aircraft)) state_.rpm = 0.f;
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
  state.loadShare = float(m.loadShare().value());
  state.speedShare = float(m.speedShare().value());
  // The eye takes half of each spring (0x38144): slot 7 to the right, slot 8
  // up.
  state.head = glm::vec3(float((S::fromRaw(0x8000) * b.s[7].x).value()), 0.f,
                         float((S::fromRaw(0x8000) * b.s[8].x).value()));
}

void Fu1995Engine::publish() {
  stateOf(*model_, state_);
  state_.position.x += origin_.x;
  state_.position.y += origin_.y;
  state_.towed = model_->towed;
  state_.onGround = model_->touching != 0;
  state_.wheelsDown = model_->touching & 7u; // points 0 to 2
  state_.wheelsMoving = model_->sliding & 7u;
}

} // namespace fuengine
