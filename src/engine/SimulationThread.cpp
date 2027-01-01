#include "fuengine/SimulationThread.h"

#include <algorithm>
#include <cmath>

#if defined(__linux__)
#include <pthread.h>
#endif

namespace fuengine {
namespace {
// How often the thread looks at the clock: several times per engine step.
constexpr std::chrono::milliseconds kTick(2);

// Gives the thread a name of its own, so that it can be told from the
// program's others in a debugger, in top, or on flight_unlimited's CPU graphs.
// Linux caps the name at 15 characters and ignores a longer one.
void nameThisThread([[maybe_unused]] const char *name) {
#if defined(__linux__)
  pthread_setname_np(pthread_self(), name);
#endif
}
} // namespace

SimulationThread::SimulationThread(const EngineRegistry &registry,
                                   AircraftSetup setup)
    : sim_(registry, std::move(setup)), last_(std::chrono::steady_clock::now()),
      thread_([this] { loop(); }) {}

SimulationThread::~SimulationThread() {
  {
    const std::lock_guard lock(mutex_);
    quit_ = true;
  }
  wake_.notify_all();
  thread_.join();
}

void SimulationThread::loop() {
  nameThisThread("fu-sim");
  std::unique_lock lock(mutex_);
  while (!quit_) {
    wake_.wait_for(lock, kTick);
    const auto now = std::chrono::steady_clock::now();
    const double elapsed = std::chrono::duration<double>(now - last_).count();
    last_ = now;
    if (!quit_ && !paused_ && sim_.running())
      sim_.advance(controls_, elapsed * timeScale_);
  }
}

void SimulationThread::start(const std::string &engineId,
                             const AircraftState &state) {
  const std::lock_guard lock(mutex_);
  sim_.start(engineId, state);
  last_ = std::chrono::steady_clock::now();
}

void SimulationThread::switchEngine(const std::string &engineId) {
  const std::lock_guard lock(mutex_);
  sim_.switchEngine(engineId);
}

void SimulationThread::setSetup(AircraftSetup setup) {
  const std::lock_guard lock(mutex_);
  sim_.setSetup(std::move(setup));
}

void SimulationThread::setBreakups(const Breakups &breakups) {
  const std::lock_guard lock(mutex_);
  sim_.setBreakups(breakups);
}

void SimulationThread::setWeather(
    std::shared_ptr<const fuweather::Weather> weather) {
  const std::lock_guard lock(mutex_);
  sim_.setWeather(std::move(weather));
}

void SimulationThread::setTow(std::shared_ptr<const fu::Recording> plane) {
  const std::lock_guard lock(mutex_);
  sim_.setTow(std::move(plane));
}

bool SimulationThread::running() const {
  const std::lock_guard lock(mutex_);
  return sim_.running();
}

EngineInfo SimulationThread::engine() const {
  const std::lock_guard lock(mutex_);
  return sim_.engine();
}

AircraftState SimulationThread::state() const {
  const std::lock_guard lock(mutex_);
  return sim_.state();
}

void SimulationThread::keepSteps(bool on) {
  const std::lock_guard lock(mutex_);
  sim_.keepSteps(on);
}

std::vector<FlownStep> SimulationThread::takeSteps() {
  const std::lock_guard lock(mutex_);
  return sim_.takeSteps();
}

void SimulationThread::setControls(const Controls &controls) {
  const std::lock_guard lock(mutex_);
  controls_ = clamped(controls);
}

void SimulationThread::setPaused(bool paused) {
  const std::lock_guard lock(mutex_);
  paused_ = paused;
}

bool SimulationThread::paused() const {
  const std::lock_guard lock(mutex_);
  return paused_;
}

void SimulationThread::setTimeScale(double scale) {
  const std::lock_guard lock(mutex_);
  timeScale_ = std::isfinite(scale) ? std::clamp(scale, 0.0, 8.0) : 1.0;
}

} // namespace fuengine
