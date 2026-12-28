#include "fu/FuArcade.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <stdexcept>
#include <string>
#include <utility>

#include "fu/FuScreens.h"
#include "fu/LgImage.h"
#include "fu/ResFile.h"

namespace fu {
namespace {

constexpr const char *kExe = "FLIGHT.EXE", *kModels = "MODELRES.RES";
constexpr uint16_t kBackground = 0x1bcb, kFighters = 0x2711;
constexpr uint16_t kPaletteOffset = 200; // from a model's texture
constexpr int kFrames = 3;               // of each fighter

constexpr size_t kStepBytes = 6;
constexpr uint8_t kEnd = 0xff; // as the picture
// How the list starts: standing still, then a step to and fro.
constexpr uint8_t kStart[] = {0, 0, 0,    0,    0, 5, //
                              0, 0, kEnd, kEnd, 0, 0, //
                              1, 0, 0,    0,    0, 5};
// The moves lie in this order.
constexpr int kOrder[kArcadeMoves] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 11, 12, 9, 10};

constexpr int kWidth = 27;            // a fighter's
constexpr int kLeft = 4, kRight = 33; // where one can be
constexpr int kTop = 8, kBottom = 25, kFloor = 24;
constexpr int kReach = 13;
constexpr int kHealth = 100;
constexpr int kPause = 25; // the game's 50 frames; it moves in every other one
constexpr int kBarRow = 3;
constexpr int kBars[2][2] = {{3, 26}, {37, 60}}; // first and last column

void put(Image &on, int x, int y, Rgba c) {
  if (x < 0 || y < 0 || x >= on.width || y >= on.height) return;
  uint8_t *p = on.pixel(x, y);
  p[0] = c.r, p[1] = c.g, p[2] = c.b, p[3] = 255;
}

} // namespace

std::vector<ArcadeMove> arcadeMoves(ByteView exe) {
  auto at =
      std::search(exe.begin(), exe.end(), std::begin(kStart), std::end(kStart));
  if (at == exe.end()) throw FormatError("no moves of the arcade's fighters");
  size_t from = static_cast<size_t>(at - exe.begin());
  std::vector<ArcadeMove> moves(kArcadeMoves);
  for (const int which : kOrder) {
    ArcadeMove &move = moves[size_t(which)];
    for (;; from += kStepBytes) {
      const ByteView s = subspan(exe, from, kStepBytes);
      if (s[2] == kEnd) break;
      ArcadeStep step;
      step.dx = static_cast<int8_t>(s[0]);
      step.dy = static_cast<int8_t>(s[1]);
      step.frame = {s[2], s[3]};
      step.strike = s[4];
      step.open = s[5];
      if (s[2] >= kFrames || s[3] >= kFrames)
        throw FormatError("a move of the arcade's fighters without a picture");
      move.push_back(step);
    }
    if (move.empty()) throw FormatError("an empty move in the arcade");
    from += kStepBytes;
  }
  return moves;
}

ArcadePictures arcadePictures(const GameFiles &files) {
  const ResFile models = files.openRes(kModels);
  const auto entry = [&](uint16_t id) -> const ResEntry & {
    const ResEntry *e = models.find(id);
    if (!e)
      throw std::runtime_error(models.name() + ": no resource " +
                               std::to_string(id));
    return *e;
  };
  const Palette palette =
      decodePalette(models.load(entry(kBackground + kPaletteOffset)));
  ArcadePictures out;
  out.background =
      toRgba(decodeLgBitmap(models.load(entry(kBackground))), palette);
  for (const Bytes &item : models.items(entry(kFighters)))
    out.fighters.push_back(screenBitmap(item, palette));
  return out;
}

ArcadeFight::ArcadeFight(std::vector<ArcadeMove> moves, ArcadePictures pictures,
                         std::function<int()> dice)
    : moves_(std::move(moves)), pictures_(std::move(pictures)),
      dice_(std::move(dice)) {
  if (moves_.size() != kArcadeMoves ||
      pictures_.fighters.size() != 2 * kFrames ||
      std::any_of(moves_.begin(), moves_.end(),
                  [](const ArcadeMove &m) { return m.empty(); }))
    throw std::invalid_argument("not an arcade fight");
  begin();
}

// Who lost starts again, the other one goes on.
void ArcadeFight::begin() {
  for (int i = 0; i < 2; ++i) {
    Fighter &f = fighters_[size_t(i)];
    f.thrown = 0;
    if (f.health > 0) continue;
    f = {};
    f.x = i == 0 ? 8 : pictures_.background.width - 8 - kWidth;
    f.y = kFloor;
    f.health = kHealth;
  }
}

void ArcadeFight::advance(int which) {
  Fighter &f = fighters_[size_t(which)];
  const int towards = which == 0 ? 1 : -1;
  if (f.thrown > 0) {
    f.x = std::clamp(f.x - towards, kLeft, kRight);
    f.y = std::min(f.y + 1, kBottom);
    if (--f.thrown == 0) {
      f.move = f.step = 0;
      f.y = kFloor;
    }
    return;
  }
  const ArcadeMove &move = moves_[size_t(f.move)];
  const ArcadeStep &s = move[size_t(f.step)];
  f.x = std::clamp(f.x + towards * s.dx, kLeft, kRight);
  f.y = std::clamp(f.y + s.dy, kTop, kBottom);
  if (++f.step < static_cast<int>(move.size())) return;
  // Any move half of the time, and against one who attacks; else a shuffle.
  f.step = 0;
  if (which == 0 && pause_ > 0)
    f.move = 0; // alone
  else if (dice_() % 2 == 0 || fighters_[size_t(1 - which)].move > 7)
    f.move = dice_() % kArcadeMoves;
  else
    f.move = dice_() % 5;
}

void ArcadeFight::collide() {
  Fighter &a = fighters_[0], &b = fighters_[1];
  if (b.x - kReach >= a.x) return;
  if (a.thrown > 0 || b.thrown > 0) { // apart
    --a.x;
    ++b.x;
    return;
  }
  const ArcadeStep &sa = moves_[size_t(a.move)][size_t(a.step)],
                   &sb = moves_[size_t(b.move)][size_t(b.step)];
  const int onA = sa.open * sb.strike / 4, onB = sb.open * sa.strike / 4;
  if (onA == 0 && onB == 0) return;
  a.health = std::max(0, a.health - onA);
  b.health = std::max(0, b.health - onB);
  a.thrown = onA > 0 ? onA / 4 + 3 : 0;
  b.thrown = onB > 0 ? onB / 4 + 3 : 0;
  constexpr int kWinner = 10;
  if (a.health == 0) b.thrown = kWinner;
  if (b.health == 0) a.thrown = kWinner;
  if (a.health == 0 || b.health == 0) pause_ = kPause;
}

void ArcadeFight::step() {
  if (pause_ > 0 && --pause_ == 0) begin();
  advance(0);
  advance(1);
  collide();
}

void ArcadeFight::draw(Image &into) const {
  into = pictures_.background;
  for (int i = 0; i < 2; ++i) {
    const Fighter &f = fighters_[size_t(i)];
    if (f.health > 0) {
      const int frame = moves_[size_t(f.move)][size_t(f.step)].frame[size_t(i)];
      const Image &picture = pictures_.fighters[size_t(i * kFrames + frame)];
      for (int y = 0; y < picture.height; ++y)
        for (int x = 0; x < picture.width; ++x) {
          const uint8_t *p = picture.pixel(x, y);
          if (p[3] != 0) put(into, f.x + x, f.y + y, {p[0], p[1], p[2]});
        }
    }
    const auto [first, last] = kBars[i];
    const int full = first + (last - first) * f.health / kHealth;
    for (int x = first; x <= last; ++x)
      put(into, x, kBarRow, x <= full ? Rgba{255, 0, 0} : Rgba{255, 255, 255});
  }
}

} // namespace fu
