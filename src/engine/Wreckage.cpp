#include "fuengine/Wreckage.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include "fuengine/Fu1995Wreck.h"
#include "fufixed/Fixed16.h"

namespace fuengine {
namespace {

using S = fufixed::Fixed16;

constexpr double kStep = 0.03;
// 16.16 metres end at 32,768: farther out than this, count from nearby.
constexpr double kOriginReach = 16384;

} // namespace

struct Wreckage::Fall {
  fu1995::Wreck<S> wreck;
  glm::dvec2 origin{0.0};
};

Wreckage::Wreckage() = default;
Wreckage::~Wreckage() = default;
Wreckage::Wreckage(Wreckage &&) noexcept = default;
Wreckage &Wreckage::operator=(Wreckage &&) noexcept = default;

void Wreckage::start(const std::vector<Part> &parts,
                     const AircraftState &aircraft,
                     std::shared_ptr<const World> world) {
  clear();
  if (parts.empty()) return;
  fall_ = std::make_unique<Fall>();
  glm::dvec2 &origin = fall_->origin;
  for (int i = 0; i < 2; ++i)
    if (std::abs(aircraft.position[i]) > kOriginReach)
      origin[i] = std::round(aircraft.position[i]);
  if (world)
    fall_->wreck.ground = [world, origin](S x, S y) {
      return S::from(
          double(world->ground(origin.x + x.value(), origin.y + y.value())));
    };

  std::vector<fu1995::WreckPart<S>> boxes;
  for (const Part &p : parts) {
    fu1995::WreckPart<S> box;
    for (int i = 0; i < 3; ++i) {
      box.halfSize[i] = S::from(double(p.halfSize[i]));
      box.center[i] = S::from(double(p.center[i]));
    }
    boxes.push_back(box);
  }
  firstCenter_ = parts.front().center;

  // To the game's body axes (x aft, y right, z up), as Fu1995Engine::reset().
  const glm::mat3 &a = aircraft.axes;
  const glm::vec3 &w = aircraft.angularVelocity;
  const glm::quat q =
      glm::normalize(glm::quat_cast(glm::mat3(-a[1], a[0], a[2])));
  const glm::quat dq = q * glm::quat(0.f, -w.y, w.x, w.z) * 0.5f;
  fall_->wreck.start(boxes,
                     {S::from(aircraft.position.x - origin.x),
                      S::from(aircraft.position.y - origin.y),
                      S::from(aircraft.position.z)},
                     {S::from(double(aircraft.velocity.x)),
                      S::from(double(aircraft.velocity.y)),
                      S::from(double(aircraft.velocity.z))},
                     {S::from(double(q.w)), S::from(double(q.x)),
                      S::from(double(q.y)), S::from(double(q.z))},
                     {S::from(double(dq.w)), S::from(double(dq.x)),
                      S::from(double(dq.y)), S::from(double(dq.z))});
  publish();
}

void Wreckage::clear() {
  fall_.reset();
  pieces_.clear();
  time_ = 0;
}

int Wreckage::advance(double seconds) {
  if (!fall_) return 0;
  int knocks = 0;
  time_ += std::max(seconds, 0.0);
  while (seconds > 0) {
    const S dt = S::from(std::min(seconds, kStep));
    seconds -= kStep;
    if (dt == S{}) break;
    fall_->wreck.step(dt);
    knocks += fall_->wreck.struck;
  }
  publish();
  return knocks;
}

glm::dvec3 Wreckage::middle() const {
  glm::dvec3 sum(0.0);
  for (const Piece &p : pieces_) sum += p.position;
  return pieces_.empty() ? sum : sum / double(pieces_.size());
}

float Wreckage::spread() const {
  const glm::dvec3 m = middle();
  double squares = 0;
  for (const Piece &p : pieces_)
    squares += glm::dot(p.position - m, p.position - m);
  return pieces_.empty() ? 0.f
                         : float(std::sqrt(squares / double(pieces_.size())));
}

Wreckage::Piece Wreckage::pilots() const {
  if (pieces_.empty()) return {};
  Piece p = pieces_.front();
  const glm::vec3 &c = firstCenter_;
  p.position -= glm::dvec3(p.axes * glm::vec3(c.y, -c.x, c.z));
  return p;
}

void Wreckage::publish() {
  pieces_.clear();
  for (const auto &p : fall_->wreck.pieces) {
    Piece out;
    for (int i = 0; i < 3; ++i) out.position[i] = p.x[i].value();
    out.position += glm::dvec3(fall_->origin, 0.0);
    const glm::quat q(float(p.q[0].value()), float(p.q[1].value()),
                      float(p.q[2].value()), float(p.q[3].value()));
    if (glm::length(q) > 0.f) {
      const glm::mat3 body = glm::mat3_cast(glm::normalize(q));
      out.axes = glm::mat3(body[1], -body[0], body[2]);
    }
    pieces_.push_back(out);
  }
}

} // namespace fuengine
