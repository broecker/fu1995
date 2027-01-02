#pragma once
// The logbook's pages as the game shows them (SCRNRES.RES, 0x1838): ten lines
// each, in its handwriting, and the corners that turn them. A selection screen
// like the others (FuLayout.h). See docs/FORMATS.md, "The logbook".

#include <array>
#include <vector>

#include "fu/FuLayout.h"
#include "fu/GameData.h"
#include "fu/LgFont.h"
#include "fu/Logbook.h"

namespace fu {

class LogbookPages {
public:
  static constexpr int kLines = 10;

  // Reads the pictures and the font. Throws if the disc doesn't have them.
  explicit LogbookPages(const GameFiles &files);

  // One at least, also without entries. The last has the latest flights.
  static int count(size_t entries) {
    return entries == 0 ? 1 : int((entries + kLines - 1) / kLines);
  }
  // A page, 0 and up, written. Its buttons: the corners where there is another
  // page (Turn, 1 or -1), and "exit logbook" (Leave).
  Layout page(const std::vector<LogEntry> &entries, int page) const;
  // The same as a picture with the buttons in it.
  Image picture(const std::vector<LogEntry> &entries, int page) const;

private:
  struct Box {
    int left = 0, top = 0, right = 0, bottom = 0;
  };
  enum class Align { Left, Middle };
  // Within the box, as many lines as it has room for; what is too long ends
  // in dots.
  void write(Image &on, const Box &box, const std::string &text,
             Align align) const;
  void writeLine(Image &on, int x, int y, const std::string &cp437,
                 bool closer) const;
  int width(const std::string &cp437, bool closer) const;
  static Box box(const ResFile &screens, uint16_t id, int item);

  Image paper_;
  Palette palette_{};
  LgFont font_;
  std::array<Box, 6> columns_; // date, type, ident, airport, remarks, time
  std::array<Box, kLines + 3> rows_; // and the three totals
  Box year_;
  LayoutButton exit_, next_, previous_;
  Image noPrevious_; // instead of the corner that is in the picture
};

} // namespace fu
