#pragma once
// A lesson analyzer following a live flight: takes the states as the flight
// engine makes them, at whatever step it flies, hands them to the analyzer at
// the interval it wants, and keeps what it had to say. analyzeRecording() does
// the same for a recording.
//
//   LessonFollower lesson;
//   lesson.start(analyzers.create("fu1995"), setup);
//   sim.keepSteps(true);
//   every frame:
//     for (const auto &s : sim.takeSteps()) lesson.add(s.state, s.controls);
//     show(lesson.progress(), lesson.events());
//   at the end: lesson.grade()

#include <memory>
#include <optional>
#include <vector>

#include "fuinstructor/LessonAnalyzer.h"

namespace fuinstructor {

class LessonFollower {
public:
  // Follows this lesson from its first step with the next state added.
  // Throws what the analyzer's reset() does; the lesson before then goes on.
  void start(std::unique_ptr<LessonAnalyzer> analyzer,
             const LessonSetup &setup);
  // The same lesson from its first step again (another try, another flight),
  // over this ground (LessonSetup::highestGround).
  void restart(float highestGround);
  void stop();
  bool active() const { return analyzer_ != nullptr; }
  // Active, and neither ended nor aborted.
  bool following() const;

  // The next state of the flight. States must come in the order of their
  // times; one that isn't later than the last is ignored.
  void add(const fuengine::AircraftState &state,
           const fuengine::Controls &controls);

  // LessonAnalyzer::setVoiceBusy(), for the states added next.
  void setVoiceBusy(bool busy) {
    if (analyzer_) analyzer_->setVoiceBusy(busy);
  }

  // Everything but the panel's changes, in time order, from the lesson's
  // start.
  const std::vector<LessonEvent> &events() const { return events_; }
  // Of the analyzer; the lesson must be active.
  const LessonProgress &progress() const { return analyzer_->progress(); }
  std::optional<fu::LessonGrade> grade() const { return analyzer_->grade(); }
  const AnalyzerInfo &analyzer() const { return analyzer_->info(); }
  const LessonSetup &setup() const { return setup_; }

private:
  void update(const fuengine::AircraftState &state,
              const fuengine::Controls &controls);

  std::unique_ptr<LessonAnalyzer> analyzer_;
  LessonSetup setup_;
  std::vector<LessonEvent> events_;
  std::optional<fuengine::AircraftState> last_; // the last state added
  double first_ = 0;                            // the first update's time
  long updates_ = 0;
};

// The state between two, u from 0 (a) to 1 (b).
fuengine::AircraftState between(const fuengine::AircraftState &a,
                                const fuengine::AircraftState &b, double u);

} // namespace fuinstructor
