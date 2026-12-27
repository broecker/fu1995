#include "fuinstructor/LessonBreak.h"

#include <cmath>

namespace fuinstructor {

bool aboutToCrash(double aboveGround, float climb) {
  return aboveGround < 50 && climb < -5;
}

bool LessonBreak::tooLow(double altitude, float highestGround) {
  return std::floor(altitude) < std::floor(highestGround) + kLow;
}

void LessonBreak::welcome() {
  phase_ = Phase::Welcome;
  silent_ = false;
}

void LessonBreak::tell() {
  phase_ = Phase::Tip;
  silent_ = false;
}

bool LessonBreak::silentFor(double seconds, double now, bool voiceBusy) {
  if (voiceBusy) {
    silent_ = false;
    return false;
  }
  if (!silent_) {
    silent_ = true;
    since_ = now;
  }
  return now - since_ >= seconds;
}

void LessonBreak::fail(double now) {
  phase_ = Phase::Failed;
  since_ = now;
}

LessonBreak::Next LessonBreak::update(double now, double altitude,
                                      float highestGround, bool voiceBusy) {
  if (!on()) return Next::Wait;
  // From any other mode, too (0x4e3f1).
  if (phase_ != Phase::Low && tooLow(altitude, highestGround)) sink();
  switch (phase_) {
  case Phase::Welcome:
    if (!silentFor(kAfterWelcome, now, voiceBusy)) break;
    tell();
    return Next::Tip;
  case Phase::Failed:
    if (now - since_ < kFailed) break;
    tell();
    return Next::Tip;
  case Phase::Tip:
    if (!silentFor(kAfterTip, now, voiceBusy)) break;
    clear();
    return Next::Again;
  case Phase::Low:
    if (std::floor(altitude) < std::floor(highestGround) + kHighEnough) break;
    clear();
    return Next::Again;
  case Phase::None:
    break;
  }
  return Next::Wait;
}

} // namespace fuinstructor
