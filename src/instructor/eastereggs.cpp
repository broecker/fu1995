#include "fuinstructor/eastereggs.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace fuinstructor {
namespace {

// The table at 0x138B9B, five bytes each: the month, the day, which of the
// greetings. The first is "Happy Birthday!" (0), for which the game puts in the
// day of birth the pilot wrote in the logbook; there is no logbook here.
struct Day {
  int month, day;
  uint16_t which;
  const char *text;
};
constexpr Day kDays[] = {
    {12, 25, 1, "Merry Christmas!"},
    {1, 1, 2, "Have a Happy New Year!"},
};
constexpr uint16_t kFirstClip = 0x2397, kTable = 0x25D, kFirstLine = 0x13;

} // namespace

std::optional<Greeting> greeting(int month, int day) {
  for (const Day &d : kDays)
    if (d.month == month && d.day == day)
      return Greeting{{{kTable, static_cast<uint16_t>(kFirstLine + d.which)},
                       static_cast<uint16_t>(kFirstClip + d.which)},
                      d.text};
  return std::nullopt;
}

std::optional<Greeting> greetingToday() {
  if (const char *date = std::getenv("FU_DATE")) {
    int month = 0, day = 0;
    if (std::sscanf(date, "%d-%d", &month, &day) == 2)
      return greeting(month, day);
  }
  const std::time_t now = std::time(nullptr);
  const std::tm *t = std::localtime(&now);
  return t ? greeting(t->tm_mon + 1, t->tm_mday) : std::nullopt;
}

} // namespace fuinstructor
