#pragma once
// What the instructor hides.

#include <optional>

#include "fuview/FuInstructor.h"

namespace fuinstructor {

struct Greeting {
  fuview::InstructorScript::Spoken spoken; // the clip and its line
  const char *text = "";                   // without the game's text
};

// The greeting for a day (month 1..12), before the first lesson; the game's
// own (0x17C48): Christmas and New Year's Day.
std::optional<Greeting> greeting(int month, int day);
// Today's. FU_DATE=MM-DD is taken for today, for testing.
std::optional<Greeting> greetingToday();

} // namespace fuinstructor
