#include "fuview/FuBriefing.h"

#include <string>

namespace fuview {

BriefingLibrary::BriefingLibrary(ResFile res) : res_(std::move(res)) {}

bool BriefingLibrary::has(int lesson) const {
  return lesson >= 0 && lesson < kLessons &&
         res_.find(static_cast<uint16_t>(kFirst + lesson));
}

Movie BriefingLibrary::briefing(int lesson) const {
  const ResEntry *e = lesson >= 0 && lesson < kLessons
                          ? res_.find(static_cast<uint16_t>(kFirst + lesson))
                          : nullptr;
  if (!e)
    throw FormatError(res_.name() + ": no briefing for lesson " +
                      std::to_string(lesson));
  return decodeMovie(res_.load(*e));
}

// u16s up to a 0x20, which every list ends with.
std::vector<int> BriefingLibrary::pageStarts(int lesson) const {
  std::vector<int> starts;
  const ResEntry *e =
      lesson >= 0 && lesson < kLessons
          ? res_.find(static_cast<uint16_t>(kFirstPages + lesson))
          : nullptr;
  if (!e) return starts;
  const Bytes b = res_.load(*e);
  for (size_t at = 0; at + 2 <= b.size(); at += 2) {
    const int frame = readU16(b, at);
    if (frame == 0x20) break;
    starts.push_back(frame);
  }
  return starts;
}

} // namespace fuview
