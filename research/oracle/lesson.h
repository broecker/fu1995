// Shared by lessontest and checktest: the game's lesson code run frame by
// frame on a dump taken while the student flies a lesson (the manager's
// mode 3), flown by the game's flight model or by the port, and a pilot
// that flies the steps by their types.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>

#include "bind.h"
#include "oracle.h"

namespace lesson {

constexpr uint32_t kManager = 0x1AA158; // [file] -> the lesson's manager
constexpr uint32_t kMode = 0x1B3F, kScript = 0xC1B, kPanel = 0x5A5;
constexpr uint32_t kLessonNumber = 0x190;
constexpr uint32_t kItems = 0x5D0, kReports = 0x1223;
constexpr uint32_t kPenalties[3] = {0x1823, 0x1923, 0x1A23};
constexpr uint32_t kCount = 0x1B23, kTolerance = 0x1B33;
constexpr uint32_t kSlots = kPanel + 0x642; // the panel's error slots
constexpr uint32_t kScore = 0x1B4F, kDebrief = 0x1B53, kItemPenalty = 0x1B57,
                   kAltitude = 0x1B5B, kHeading = 0x1B4B, kExtra = 0xC1F;
// The lesson object: the step (+0), when it started (+0x37), now (+0x3B);
// lesson n's script: types (bytes) at +0x9F + 64 n, options (bytes) at
// +0x95F + 64 n, values (16.16) at +0x121F + 256 n, params at +0x351F +
// 256 n.
constexpr uint32_t kStepStarted = 0x37, kNow = 0x3B, kTypes = 0x9F,
                   kOptions = 0x95F, kValues = 0x121F, kParams = 0x351F;
constexpr uint32_t kScratch = 0x50000000;
// The manager keeps the aircraft's recent samples: a history object at
// +0x1D4, 0x68-byte records (the frame's length, position +0x10, velocity +0x1C, the
// matrix transposed +0x28, the acceleration +0x58; filled by 0x11D80), the
// current one's index at +0x368 of it. Each frame the main loop (0x6037C)
// calls 0x51CE8 (eax the manager, edx the position, ebx the matrix, ecx a
// pointer to the frame's length), which adds one (0x12294) and copies the
// airspeed in mph (+0x58C), the height in feet (+0x590) and the load in g
// (+0x594) from the flight model: all the lesson code knows of the
// aircraft.
constexpr uint32_t kHistory = 0x1D4, kFeedLesson = 0x51CE8;
constexpr uint32_t kGameTime = 0x1AA138, kFrameTime = 0x1AA240;
constexpr int32_t kFrame = 0x0CCD;                  // 0.05 s
constexpr uint32_t kPlaceholder = kScratch + 0x200; // a resource's string
constexpr double kDegrees = 57.29578;

inline int32_t &at(uint32_t linear) {
  return *reinterpret_cast<int32_t *>(uintptr_t(linear));
}
inline double real(int32_t v) { return v / 65536.0; }

// What the lesson code would read from disk is stubbed.
inline void stubDisk() {
  // Sound reads its data from disk (DOS calls): out. The frame starts one
  // at 0x37A74 (0x1D704, with a value from the load).
  oracle::stub(0x1D704);
  // The instructor's speech (a "say" step's 0x17530) loads its clip the
  // same way, through 0x1C0E4: out too; the say routine itself still runs.
  oracle::stub(0x1C0E4);
  // An aborted maneuver (0x54DC0: the step becomes 0x40, the reason 0..8 at
  // +0x4F) calls the manager's method +0x14 (0x4D8DC: a sound, then mode
  // 7, whose message loads resource 0x22B from disk and draws on the
  // panel). Out: the lesson stays in mode 3 with its step at 0x40, which
  // ends the run with the reason.
  oracle::stub(0x4D8DC);
  // The debrief's grading (0x4F2A8) formats coaching lines from string
  // table 0x25C ("rise %d feet", ...) with what the resource loader's thunk
  // 0x407D0 returns: a string from disk. A placeholder instead; the grade's
  // arithmetic doesn't use it.
  std::strcpy(reinterpret_cast<char *>(uintptr_t(kPlaceholder)), "<%d>");
  oracle::stub(0x407D0, kPlaceholder);
}

inline void setInputs(int pitch, int roll, int yaw, int lever) {
  for (uint32_t a = 0x189610; a < 0x189628; a += 4) oracle::i32(a) = 0;
  for (uint32_t a = 0x1396A8; a <= 0x1396B0; a += 4) oracle::i32(a) = 0;
  *oracle::mem(0x19D884) = 0;
  oracle::i32(0x139698) = pitch;
  oracle::i32(0x13969C) = roll;
  oracle::i32(0x1396A0) = yaw;
  *reinterpret_cast<int8_t *>(oracle::mem(0x19DFD3)) = int8_t(-lever);
}

// The lesson being flown: the manager, the lesson object and its script.
struct Lesson {
  uint32_t mgr = 0, object = 0;
  int number = 0, steps = 0;
  Lesson() {
    mgr = uint32_t(oracle::i32(kManager));
    object = uint32_t(at(mgr + kScript));
    number = at(mgr + kLessonNumber);
    while (steps < 64 && type(steps) != 0xFF && type(steps) != 0) ++steps;
    for (int s = 0; s < 64; ++s)
      if (type(s) >= 42 && type(s) <= 45) {
        steps = s + 1;
        break;
      }
  }
  int step() const { return at(object); }
  int type(int s) const {
    return s >= 0 && s < 64 ? *reinterpret_cast<uint8_t *>(
                                  uintptr_t(object + kTypes + 64 * number + s))
                            : -1;
  }
  uint8_t option(int s) const {
    return *reinterpret_cast<uint8_t *>(
        uintptr_t(object + kOptions + 64 * number + s));
  }
  int32_t value(int s) const {
    return at(object + kValues + 256 * number + 4 * s);
  }
  int32_t param(int s) const {
    return at(object + kParams + 256 * number + 4 * s);
  }
  // The altitude to climb to above the area's highest ground (+0x581F).
  int altitude() const { return at(object + 0x581F + 4 * number); }
  // The script's last step (+0x58AB).
  int last() const { return at(object + 0x58AB + 4 * number); }
  int32_t &slot(int k) const { return at(mgr + kSlots + 4 * k); }
  int32_t &penalty(int table, int s) const {
    return at(mgr + kPenalties[table] + 4 * s);
  }
  // Rewinds to step n: its penalties and reports from n on cleared.
  void rewind(int n) const {
    at(object) = n;
    at(object + 4) = -1; // the "say" step that last spoke
    at(object + kStepStarted) = at(object + kNow);
    for (int s = n; s < 64; ++s) {
      for (uint32_t t : kPenalties) at(mgr + t + 4 * s) = 0;
      for (int k = 0; k < 6; ++k) at(mgr + kReports + 0x100 * k + 4 * s) = -1;
    }
  }
  // The current sample record.
  uint32_t sample() const {
    const uint32_t history = mgr + kHistory;
    return history + 0x68 * uint32_t(at(history + 0x368));
  }
};

// The aircraft as the recorder sees it: the matrix at 0x156BA0 (row-major;
// forward is -column 0, right column 1, up column 2) and the velocity at
// 0x156BD4.
struct Attitude {
  double pitch, bank, upZ, speed; // degrees, degrees, -, m/s
  double loop, wings;             // degrees: the pitch round a loop, the
                                  // right wing above the horizon
};
inline Attitude attitude() {
  auto m = [](int r, int c) {
    return real(oracle::i32(0x156BA0 + 4 * (3 * r + c)));
  };
  const double fz = -m(2, 0), rz = m(2, 1), uz = m(2, 2);
  const double vx = real(oracle::i32(0x156BD4)),
               vy = real(oracle::i32(0x156BD8)),
               vz = real(oracle::i32(0x156BDC));
  return {std::asin(std::clamp(fz, -1.0, 1.0)) * kDegrees,
          std::atan2(-rz, uz) * kDegrees,
          uz,
          std::sqrt(vx * vx + vy * vy + vz * vz),
          std::atan2(fz, uz) * kDegrees,
          std::asin(std::clamp(rz, -1.0, 1.0)) * kDegrees};
}

inline int clampStick(double v) {
  return int(std::lround(std::clamp(v, -127.0, 127.0)));
}

// Flies by the step's type: pitch and wings held by proportional-derivative
// control, a steady pull in the loop, the aileron held in a roll (the nose
// held with the elevator, reversed when inverted), the bank held at a
// point or a hold. The stick moves at most `slew` a frame (full deflection
// in about half a second), as a pilot's would: this flight model answers a
// full-stick jump within a frame. The probe settings make it fly worse on
// purpose: aileron and rudder held in the loop, the pull wandering, level
// flight held off level, the roll faster or slower and its nose off, lines
// off their angle, the hammerhead kicked softer. Vertical lines are flown
// by the pitch round a loop and the wings with the rudder; the hammerhead's
// pivot with full rudder; the spin at idle with the stick back and full
// rudder, and stopped with the other one.
struct Pilot {
  double pull = 60, slew = 12;
  double loopRoll = 0, loopYaw = 0, pullWander = 0; // probes
  double levelPitch = 0, levelBank = 0;             // probes
  double aileron = 70, rollPitch = 0, rollYaw = 0;  // probes
  double line = 0, wings = 0, kick = 127;           // probes
  double snap = 127, turnYaw = 90;                  // probes
  double rollOut = 0; // out of a turn: the aileron the other way
  double lastPitch = 0, lastBank = 0, lastLoop = 0, lastWings = 0;
  double pitchStick = 0, rollStick = 0;
  double wander = 0;
  uint64_t seed = 1;
  bool started = false;
  double random() { // -1..1
    seed = seed * 6364136223846793005ull + 1442695040888963407ull;
    return double(seed >> 11) / double(1ull << 52) - 1.0;
  }
  void fly(const Lesson &ls, const Attitude &a, double vz, double dt,
           int &pitch, int &roll, int &yaw, int &lever) {
    const int step = ls.step(), type = ls.type(step);
    const bool inverse = step >= 0 && step < 64 && ls.option(step) == 1;
    lever = 127;
    if (!started) {
      lastPitch = a.pitch, lastBank = a.bank;
      lastLoop = a.loop, lastWings = a.wings;
      started = true;
    }
    const double loopRate = std::remainder(a.loop - lastLoop, 360.0) / dt;
    const double wingsRate = (a.wings - lastWings) / dt;
    lastLoop = a.loop, lastWings = a.wings;
    const double pitchRate = (a.pitch - lastPitch) / dt;
    const double bankRate = std::remainder(a.bank - lastBank, 360.0) / dt;
    lastPitch = a.pitch, lastBank = a.bank;
    double wantPitch, wantRoll;
    yaw = 0;
    const double inverted = std::cos(a.bank / kDegrees);
    auto holdNose = [&](double target) {
      return inverted * (2.0 * (target - a.pitch) - 0.15 * pitchRate);
    };
    // On a vertical line (up, 90; down, -90): the stick for the pitch round
    // the loop, the rudder for the wings.
    auto vertical = [&](double target) {
      wantPitch =
          3.0 * std::remainder(target + line - a.loop, 360.0) - 0.3 * loopRate;
      wantRoll = 0;
      yaw = clampStick((target > 0 ? 1 : -1) *
                       (4.0 * (a.wings - wings) + 0.4 * wingsRate));
    };
    if (type == 5) { // the level game: its heading, airspeed and altitude
      const double turn =
          std::remainder(at(ls.object + 0x16) - at(ls.object + 0x22), 360.0);
      const double bank = std::clamp(1.5 * turn, -40.0, 40.0) + levelBank / 3;
      const double feet =
          real(oracle::i32(0x189640)) * 3.28 - real(oracle::i32(0x19E04C));
      const double climb =
          std::clamp((at(ls.object + 0x2F) - feet) / 15, -12.0, 8.0);
      const double fast = a.speed * 2.232 - at(ls.object + 0x33);
      wantPitch = 2.0 * (std::clamp(climb - vz, -10.0, 10.0) + 3 - a.pitch) -
                  0.15 * pitchRate + std::abs(bank) / 2;
      wantRoll = -2.0 * (a.bank - bank) - 0.3 * bankRate;
      lever = int(std::clamp(70 - 6 * fast, 0.0, 127.0));
    } else if (type == 8) { // level, slowly
      wantPitch = 2.0 * (3 + levelPitch - std::clamp(vz, -8.0, 8.0) - a.pitch) -
                  0.15 * pitchRate;
      wantRoll = -2.0 * (a.bank - levelBank) - 0.3 * bankRate;
      lever = a.speed * 2.232 > 125 ? 0 : 70;
    } else if (type == 20) { // sliding back off a vertical line, at idle
      vertical(a.loop > 0 ? 90 : -90);
      lever = 0;
    } else if (type == 37 || type == 38) { // rolling on a vertical line
      vertical(90);
      wantRoll = aileron;
    } else if (type == 39 ||
               type == 40) { // a rolling turn, rolling the way it turns
      const double side = kick > 0 ? 1 : -1;
      const double bank = -4.0 * at(ls.object + 0x16) + levelBank;
      const double sine = std::sin(a.bank / kDegrees);
      wantPitch = holdNose(4 + rollPitch) + side * pull * sine;
      wantRoll = -2.0 * std::remainder(a.bank - bank, 360.0) - 0.3 * bankRate;
      yaw = clampStick(side * turnYaw * inverted -
                       3.0 * sine * (4 + rollPitch - a.pitch));
    } else if (type == 16 || type == 22) {
      vertical(90);
    } else if (type == 17 || type == 23) {
      vertical(-90);
    } else if (type == 21) { // the pivot: the rudder until nearly down
      if (a.pitch > -60) {
        wantPitch = wantRoll = 0;
        yaw = clampStick(-kick);
      } else {
        vertical(-90);
      }
    } else if (type == 24) { // a line at an angle
      const double angle = ls.param(step) + line;
      wantPitch = holdNose(angle);
      wantRoll =
          -2.0 * std::remainder(a.bank - (inverse ? 180 : levelBank), 360.0) -
          0.3 * bankRate;
    } else if (type == 25 || type == 26) { // rolling on it
      const double angle = type == 25 ? ls.param(step) : real(ls.value(step));
      wantPitch = holdNose(angle + rollPitch);
      wantRoll = aileron;
      yaw = clampStick(rollYaw);
    } else if (type == 30 || type == 31) { // a snap: stick and rudder
      wantPitch = inverse ? -snap : snap;
      wantRoll = 0;
      yaw = clampStick(kick);
    } else if (type == 27) { // rolling into a turn, on from the roll
      const double bank = std::copysign(std::abs(ls.param(step)), a.bank);
      wantPitch = holdNose(4 + rollPitch);
      wantRoll = -2.0 * (a.bank - bank - levelBank) - 0.3 * bankRate;
    } else if (type == 28 || type == 29) { // turning, flat by the rudder
      const double angle = type == 28 ? ls.param(step) : real(ls.value(step));
      const double bank = std::copysign(angle, a.bank);
      rollOut = angle > 20 ? -std::copysign(aileron, a.bank) : 0;
      wantPitch = 2.0 * (4 + levelPitch - a.pitch) - 0.15 * pitchRate +
                  (angle > 20 ? 25 : 0);
      wantRoll = -2.0 * (a.bank - bank - levelBank) - 0.3 * bankRate;
      yaw = angle > 20 ? 0 : clampStick(turnYaw);
    } else if (type == 32) { // slowing to the stall
      lever = 0;
      if (a.speed > 38)
        wantPitch = inverted * (8.0 * (10 - a.pitch) - 0.5 * pitchRate);
      else // the stick held back (inverted, forward)
        wantPitch = inverse ? -127 : 127;
      wantRoll =
          -2.0 * std::remainder(a.bank - (inverse ? 180 : levelBank), 360.0) -
          0.3 * bankRate;
    } else if (type == 34 || type == 35) { // spinning
      lever = 0;
      wantPitch = inverse ? -127 : 127;
      wantRoll = 0;
      yaw = clampStick(kick);
    } else if (type == 36) { // out of it
      lever = 0;
      wantPitch = inverse ? 40 : -40;
      wantRoll = 0;
      yaw = clampStick(-kick);
    } else if (type == 9 || type == 10) { // the loop: a steady pull
      wander = std::clamp(wander + pullWander * random(), -60.0, 60.0);
      wantPitch = pull + wander;
      wantRoll = loopRoll;
      yaw = clampStick(loopYaw);
    } else if (type == 11 || type == 13 || type == 12) { // rolling
      wantPitch = holdNose(4 + rollPitch);
      wantRoll = rollOut != 0 ? rollOut : aileron;
      yaw = clampStick(rollYaw);
    } else if (type == 15) { // holding inverted
      wantPitch = holdNose(4 + rollPitch);
      wantRoll = -2.0 * std::remainder(a.bank - 180, 360.0) - 0.3 * bankRate;
    } else if (type == 14) { // on a knife edge, top rudder
      const double side = a.bank >= 0 ? 90 : -90;
      wantPitch = 0;
      wantRoll = -2.0 * (a.bank - side) - 0.3 * bankRate;
      yaw = clampStick((side > 0 ? -1 : 1) *
                       (3.0 * (4 + rollPitch - a.pitch) - 0.3 * pitchRate));
    } else {
      // About level at speed, nudged by the climb rate; climb and dive.
      double target = 3 + levelPitch - std::clamp(0.5 * vz, -6.0, 6.0);
      if (type == 4)
        target = 12;
      else if (type == 41)
        target = -25;
      wantPitch = 2.0 * (target - a.pitch) - 0.15 * pitchRate;
      wantRoll = -2.0 * (a.bank - levelBank) - 0.3 * bankRate;
    }
    auto toward = [&](double &stick, double want) {
      stick += std::clamp(std::clamp(want, -127.0, 127.0) - stick, -slew, slew);
    };
    toward(pitchStick, wantPitch);
    toward(rollStick, wantRoll);
    pitch = clampStick(pitchStick);
    roll = clampStick(rollStick);
  }
};

// One frame of the main loop, as the game runs it: the aircraft step
// (0x60724: the flight model's frame, then position, velocity and attitude
// out), the sample the lesson code reads (0x11FE8), the manager's frame
// (0x4DA98). With a model (the port, from bind.h), the port flies instead:
// its state goes into the game's memory, and the game's flight model frame
// (0x36BB4) is stubbed so that the rest of the step runs on it.
struct Flight {
  Lesson lesson;
  std::unique_ptr<M> model;
  int32_t clock = 0;    // the lesson's (its +0x3B)
  int32_t gameTime = 0; // the game's (0x3AB138)
  explicit Flight(bool engine) {
    clock = at(lesson.object + kNow);
    gameTime = oracle::i32(kGameTime);
    if (engine) {
      model = std::make_unique<M>();
      fromMemory(*model);
      oracle::stub(0x36BB4);
    }
  }
  void aircraft() {
    if (model) {
      model->controls(oracle::i32(0x139698), oracle::i32(0x13969C),
                      oracle::i32(0x1396A0),
                      -int(*reinterpret_cast<int8_t *>(oracle::mem(0x19DFD3))));
      model->frame(S::fromRaw(kFrame));
      writeState(*model);
    }
    at(kScratch) = kFrame;
    oracle::Regs r;
    r.eax = oracle::live(0x156BC8);
    r.edx = oracle::live(0x156BD4);
    r.ebx = kScratch;
    oracle::call(0x60724, r);
    // Then the lesson's view of it, as the main loop feeds it (0x6037C).
    gameTime += kFrame;
    oracle::i32(kGameTime) = gameTime;
    oracle::i32(kFrameTime) = kFrame;
    at(kScratch + 0x14) = kFrame;
    oracle::Regs h;
    h.eax = lesson.mgr;
    h.edx = oracle::live(0x156BC8);
    h.ebx = oracle::live(0x156BA0);
    h.ecx = kScratch + 0x14;
    oracle::call(kFeedLesson, h);
  }
  void manager() {
    clock += kFrame;
    at(kScratch + 4) = clock;
    oracle::Regs r;
    r.eax = lesson.mgr;
    r.edx = kScratch + 4;
    r.ebx = 3;
    oracle::call(0x4DA98, r);
  }
};

} // namespace lesson
