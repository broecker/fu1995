#include "Settings.h"

#include "Flight.h"

namespace fuview {

Settings::Settings(const FlightArgs &a)
    : engine(a.engine), view(parseView(a.view)), sound(a.sound),
      briefingFirst(a.briefing), demoFirst(a.demo), human(a.human),
      render(flightRendering()), width(a.resolution_w), height(a.resolution_h) {
  render.lensFlare = a.lensFlare;
}

void Settings::take(const Flight &f) {
  sound = f.sound;
  headMotion = f.headMotion;
  briefingFirst = f.lesson.briefingFirst;
  demoFirst = f.lesson.demoFirst;
  voice = f.lesson.voice;
  captions = f.lesson.captions;
  guide = f.lesson.guide;
  retry = f.lesson.retry;
  human = f.human->info().id;
  render = f.render;
  width = f.renderer.width();
  height = f.renderer.height();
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
  if (f.human->info().id != human) f.setHuman(human);
  f.render = render;
  f.setResolution(width, height);
}

void Settings::apply(FlightArgs &a) const {
  a.engine = engine;
  a.view = viewName(view);
  a.sound = sound;
  a.briefing = briefingFirst;
  a.demo = demoFirst;
  a.human = human;
  a.lensFlare = render.lensFlare;
  a.resolution_w = width;
  a.resolution_h = height;
}

} // namespace fuview
