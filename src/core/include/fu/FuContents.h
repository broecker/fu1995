#pragma once
// What is in the game's files, whatever it is: every file on the CD by its
// kind, and every resource of a resource file, told apart by its bytes rather
// than by its id. For browsing (fu_viewer's Files tab) and for checking that a
// CD holds nothing that can't be read (fu_res check). What the game does with a
// picture or a table is in docs/FORMATS.md.

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "fu/Binary.h"
#include "fu/FuMovie.h"
#include "fu/FuSound.h"
#include "fu/LgImage.h"
#include "fu/Mesh.h"
#include "fu/ResFile.h"

namespace fu {

enum class FileKind {
  Resources, // ResourceContents reads it
  Recording,
  HoopCourse,
  Sound, // a Creative Voice file
  Text,
  PilotLog, // the game's logbook
  Numbers,  // the game's, without a reader of their own
  Known,    // not the game's data: programs, drivers, ...
  Unknown,
};
struct FileInfo {
  FileKind kind = FileKind::Unknown;
  std::string what; // "flight recording"
};
// By its name and its bytes, of which the first 512 are enough.
FileInfo fileInfo(const std::string &path, ByteView head);

enum class ContentKind {
  Picture,
  Palette,
  Font,
  Sound,
  Movie, // with a picture
  Strings,
  Rectangles,
  Model,
  Lesson, // a lesson's script
  Room,   // an FBO's scene
  Table,  // known to be numbers, but not a kind of its own
  Unknown,
};
constexpr size_t kContentKinds = 12;
const char *contentKindName(ContentKind kind);

struct Content {
  uint16_t id = 0;
  ContentKind kind = ContentKind::Unknown;
  int items = 1;      // pictures, strings or rectangles in it
  size_t bytes = 0;   // unpacked
  std::string note;   // "640 x 480"
  bool empty = false; // nothing in it to show or play
};

class ResourceContents {
public:
  // `file`'s name tells the scenery's and the models' files from the others.
  explicit ResourceContents(ResFile file);

  const std::string &name() const { return file_.name(); }
  const std::vector<Content> &contents() const { return contents_; } // by id

  // These throw FormatError if it can't be read, or is of another kind.
  // `at` counts in contents().

  // A picture, a palette's colours, or a font's characters.
  Image picture(size_t at, int item = 0) const;
  std::shared_ptr<const Sound> sound(size_t at) const;
  Movie movie(size_t at) const;
  // The strings, the rectangles, and for all else the bytes (the first
  // `limit`).
  std::vector<std::string> text(size_t at, size_t limit = 4096) const;

private:
  enum class Form : uint8_t {
    None,
    Plain,  // a bitmap with its 16-byte header
    Screen, // a compound resource of bitmaps with 28-byte headers (FuScreens.h)
    Split,  // a compound resource: the header, the pixels
    Bare,   // a square of pixels without a header
    Strokes, // letters of lines
  };
  struct Detail {
    Form form = Form::None;
    bool ownPalette = false, gray = false;
    int palette = -1; // the place of the resource with the colours
  };

  Bytes load(size_t at) const;
  void classify(size_t at);
  void matchPalettes();
  Palette paletteOf(size_t at) const;
  Palette paletteOf(ByteView all, size_t at, int item) const;

  ResFile file_;
  std::string base_; // the file's name without its folder, in upper case
  std::vector<Content> contents_;
  std::vector<Detail> details_;
};

// Sixteen bytes a line, with their characters.
std::vector<std::string> hexDump(ByteView data, size_t limit = 4096);
// The lines of a DOS text file, as UTF-8.
std::vector<std::string> textLines(ByteView data);
// A file's own bytes to read: a text's lines, the steps of a recorded walk, or
// a hex dump.
std::vector<std::string> fileText(const std::string &path, ByteView data);

} // namespace fu
