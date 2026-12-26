#include "fuview/FuBriefing.h"

#include <algorithm>
#include <string>
#include <utility>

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

BriefingPlayer::BriefingPlayer(Movie movie, std::vector<int> pageStarts)
    : movie_(std::move(movie)), pageStarts_(std::move(pageStarts)) {
  if (movie_.frames.empty()) throw FormatError("a briefing without a picture");
  std::erase_if(pageStarts_, [this](int s) { return s <= 0 || s >= steps(); });
  std::sort(pageStarts_.begin(), pageStarts_.end());
  time_ = movie_.frames.front().time;
}

int BriefingPlayer::board() const {
  return static_cast<int>(
      std::upper_bound(pageStarts_.begin(), pageStarts_.end(), step_) -
      pageStarts_.begin());
}

int BriefingPlayer::lastOfBoard() const {
  const int b = board();
  return (b + 1 < boards() ? pageStarts_[b] : steps()) - 1;
}

void BriefingPlayer::update(float seconds) {
  if (!playing_) return;
  time_ += seconds;
  const int last = lastOfBoard();
  while (step_ < last && movie_.frames[step_ + 1].time <= time_) ++step_;
}

void BriefingPlayer::next() {
  if (!atEnd()) ++step_;
  time_ = movie_.frames[step_].time;
  playing_ = true;
}

void BriefingPlayer::back() {
  if (step_ > 0) --step_;
  playing_ = false;
}

} // namespace fuview
