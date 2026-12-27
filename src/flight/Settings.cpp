#include "Settings.h"

#include "Flight.h"

namespace fuview {

Settings::Settings(const FlightArgs &a)
    : engine(a.engine), view(parseView(a.view)), sound(a.sound),
      briefingFirst(a.briefing), demoFirst(a.demo), render(flightRendering()) {}

void Settings::take(const Flight &f) {
  sound = f.sound;
  headMotion = f.headMotion;
  briefingFirst = f.lesson.briefingFirst;
  demoFirst = f.lesson.demoFirst;
  voice = f.lesson.voice;
  captions = f.lesson.captions;
  guide = f.lesson.guide;
  retry = f.lesson.retry;
  render = f.render;
}

void Settings::apply(Flight &f) const {
  f.sound = sound;
  f.headMotion = headMotion;
  f.lesson.briefingFirst = briefingFirst;
  f.lesson.demoFirst = demoFirst;
  f.lesson.voice = voice;
  f.lesson.captions = captions;
  f.lesson.guide = guide;
  f.lesson.retry = retry;
  f.render = render;
}

void Settings::apply(FlightArgs &a) const {
  a.engine = engine;
  a.view = viewName(view);
  a.sound = sound;
  a.briefing = briefingFirst;
  a.demo = demoFirst;
}

} // namespace fuview
