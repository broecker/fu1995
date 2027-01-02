#include "fu/LogbookPage.h"

#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <utility>

#include "fu/FuScreens.h"
#include "fu/FuStrings.h"

namespace fu {
namespace {

// Resources of SCRNRES.RES (0x33078, 0x33C9C).
constexpr uint16_t kPaper = 0x1838, kPlaces = 0x1839, kButtonsUp = 0x183a,
                   kButtonPlaces = 0x183b, kButtonsDown = 0x183c,
                   kNextUp = 0x183d, kNextPlace = 0x183e, kNextDown = 0x183f;
// Of the buttons: the others edit and delete entries and fly recordings.
constexpr int kExit = 2, kPrevious = 6;
constexpr uint16_t kHand = 0x39a; // the font, of BMFONT.RES
constexpr const char *kFontFile = "BMFONT.RES";

const ResEntry &entry(const ResFile &file, uint16_t id) {
  const ResEntry *e = file.find(id);
  if (!e)
    throw std::runtime_error(file.name() + ": no resource " +
                             std::to_string(id));
  return *e;
}

Bytes item(const ResFile &file, uint16_t id, int index) {
  std::vector<Bytes> all = file.items(entry(file, id));
  if (index >= int(all.size())) throw FormatError("the logbook's parts");
  return std::move(all[size_t(index)]);
}

// "1:05"
std::string hours(int minutes) {
  char text[24];
  std::snprintf(text, sizeof text, "%d:%02d", minutes / 60, minutes % 60);
  return text;
}

void paste(Image &on, const Image &what, int left, int top) {
  for (int y = 0; y < what.height; ++y)
    for (int x = 0; x < what.width; ++x) {
      const uint8_t *from = what.pixel(x, y);
      if (from[3] && left + x < on.width && top + y < on.height)
        std::copy_n(from, 4, on.pixel(left + x, top + y));
    }
}

int total(std::vector<LogEntry>::const_iterator from,
          std::vector<LogEntry>::const_iterator to) {
  int minutes = 0;
  for (; from != to; ++from) minutes += from->minutes;
  return minutes;
}

} // namespace

LogbookPages::Box LogbookPages::box(const ResFile &screens, uint16_t id,
                                    int index) {
  const Bytes b = item(screens, id, index);
  return {readI16(b, 0), readI16(b, 2), readI16(b, 4), readI16(b, 6)};
}

LogbookPages::LogbookPages(const GameFiles &files) {
  // The words on it are English, as ours.
  const auto path = files.find("ENGPILE", kScreensFile);
  const ResFile screens = path ? ResFile::fromBytes(files.read(*path), *path)
                               : files.openRes(kScreensFile);
  const Bytes paper = screens.load(entry(screens, kPaper));
  paper_ = screenPicture(paper);
  palette_ = screenPalette(paper);
  const ResFile fonts = files.openRes(kFontFile);
  font_ = decodeFont(fonts.load(entry(fonts, kHand)));

  for (size_t i = 0; i < columns_.size(); ++i)
    columns_[i] = box(screens, kPlaces, int(i));
  year_ = box(screens, kPlaces, int(columns_.size()));
  for (size_t i = 0; i < rows_.size(); ++i)
    rows_[i] = box(screens, kPlaces, int(columns_.size() + 1 + i));

  const auto picture = [&](uint16_t id, int index) {
    return screenBitmap(item(screens, id, index), palette_);
  };
  const auto button = [&](const Box &at, LayoutAction action) {
    LayoutButton b;
    b.left = at.left, b.top = at.top, b.right = at.right, b.bottom = at.bottom;
    b.action = action;
    return b;
  };
  exit_ =
      button(box(screens, kButtonPlaces, kExit), {LayoutAction::Kind::Leave});
  exit_.up = picture(kButtonsUp, kExit);
  exit_.down = picture(kButtonsDown, kExit);
  previous_ = button(box(screens, kButtonPlaces, kPrevious),
                     {LayoutAction::Kind::Turn, -1});
  previous_.up = picture(kButtonsUp, kPrevious);
  noPrevious_ = previous_.down = picture(kButtonsDown, kPrevious);
  next_ = button(box(screens, kNextPlace, 0), {LayoutAction::Kind::Turn, 1});
  next_.up = picture(kNextUp, 0);
  next_.down = picture(kNextDown, 0);
}

int LogbookPages::width(const std::string &s, bool closer) const {
  int w = closer ? -int(s.size()) : 0;
  for (const char c : s) w += font_.width(static_cast<unsigned char>(c));
  return w;
}

void LogbookPages::writeLine(Image &on, int x, int y, const std::string &s,
                             bool closer) const {
  for (const char letter : s) {
    const int c = static_cast<unsigned char>(letter), w = font_.width(c);
    if (w == 0) continue;
    const size_t from = size_t(font_.starts[size_t(c - font_.first)]);
    for (int dy = 0; dy < font_.height; ++dy)
      for (int dx = 0; dx < w; ++dx) {
        const uint8_t v =
            font_.strip.pixels[size_t(dy) * font_.strip.width + from + dx];
        if (!v || x + dx < 0 || x + dx >= on.width || y + dy < 0 ||
            y + dy >= on.height)
          continue;
        const Rgba ink = palette_[v];
        uint8_t *p = on.pixel(x + dx, y + dy);
        p[0] = ink.r, p[1] = ink.g, p[2] = ink.b, p[3] = 255;
      }
    x += closer ? w - 1 : w;
  }
}

void LogbookPages::write(Image &on, const Box &box, const std::string &text,
                         Align align) const {
  const int room = box.right - box.left, high = box.bottom - box.top;
  const int most = std::max(high / font_.height, 1);
  std::vector<std::string> lines;
  std::string left = cp437FromUtf8(text);
  // A word too long for its column gets a little closer letters.
  const bool closer = align == Align::Middle && width(left, false) > room &&
                      left.find(' ') == std::string::npos;
  while (!left.empty()) {
    size_t fits = left.size();
    while (fits > 0 && width(left.substr(0, fits), closer) > room) --fits;
    if (fits == left.size()) {
      lines.push_back(std::exchange(left, {}));
    } else if (int(lines.size()) + 1 < most) {
      // At a space, or where it has to.
      const size_t space = left.rfind(' ', fits);
      const size_t cut = space != std::string::npos && space > 0
                             ? space
                             : std::max<size_t>(fits, 1);
      lines.push_back(left.substr(0, cut));
      left.erase(0, cut == space ? cut + 1 : cut);
    } else {
      while (fits > 0 && width(left.substr(0, fits) + "...", closer) > room)
        --fits;
      lines.push_back(left.substr(0, fits) + "...");
      left.clear();
    }
  }
  int y = box.top + (high - int(lines.size()) * font_.height) / 2;
  for (const std::string &line : lines) {
    const int spare = room - width(line, closer);
    writeLine(on, box.left + (align == Align::Left ? 0 : spare / 2), y, line,
              closer);
    y += font_.height;
  }
}

Layout LogbookPages::page(const std::vector<LogEntry> &entries,
                          int page) const {
  const int pages = count(entries.size());
  page = std::clamp(page, 0, pages - 1);
  const auto first = entries.begin() + page * kLines;
  const auto last = entries.begin() +
                    std::min(entries.size(), size_t(page + 1) * size_t(kLines));
  Layout out;
  out.picture = paper_;
  const auto in = [&](int column, int row) {
    const Box &c = columns_[size_t(column)], &r = rows_[size_t(row)];
    return Box{c.left, r.top, c.right, r.bottom};
  };
  int row = 0;
  for (auto e = first; e != last; ++e, ++row) {
    int year = 0, month = 0, day = 0;
    std::string date = e->date; // as it is, if it isn't ours
    if (std::sscanf(e->date.c_str(), "%4d-%2d-%2d", &year, &month, &day) == 3) {
      // The day first, as in the game (0x342E0).
      date = std::to_string(day) + "/" + std::to_string(month);
      // The year of the first, all of it, over the "19__" that is printed there.
      if (e == first) {
        const Box over{year_.left - 20, year_.top + 6, year_.right + 7,
                       rows_[0].top - 4};
        const uint8_t *paper = paper_.pixel(over.left, over.top - 2);
        for (int y = over.top; y < over.bottom; ++y)
          for (int x = over.left; x < over.right; ++x)
            std::copy_n(paper, 4, out.picture.pixel(x, y));
        write(out.picture,
              {columns_[0].left, over.top, columns_[0].right, over.bottom},
              std::to_string(year), Align::Middle);
      }
    }
    write(out.picture, in(0, row), date, Align::Middle);
    write(out.picture, in(1, row), e->aircraft, Align::Middle);
    write(out.picture, in(2, row), e->ident, Align::Middle);
    write(out.picture, in(3, row), e->airport, Align::Middle);
    write(out.picture, in(4, row), e->remarks, Align::Left);
    write(out.picture, in(5, row), hours(e->minutes), Align::Middle);
  }
  const int here = total(first, last), before = total(entries.begin(), first);
  write(out.picture, in(5, kLines), hours(here), Align::Middle);
  write(out.picture, in(5, kLines + 1), hours(before), Align::Middle);
  write(out.picture, in(5, kLines + 2), hours(before + here), Align::Middle);

  if (page > 0)
    out.buttons.push_back(previous_);
  else
    paste(out.picture, noPrevious_, previous_.left, previous_.top);
  if (page + 1 < pages) out.buttons.push_back(next_);
  out.buttons.push_back(exit_);
  return out;
}

Image LogbookPages::picture(const std::vector<LogEntry> &entries,
                            int page) const {
  Layout l = this->page(entries, page);
  for (const LayoutButton &b : l.buttons) paste(l.picture, b.up, b.left, b.top);
  return std::move(l.picture);
}

} // namespace fu
