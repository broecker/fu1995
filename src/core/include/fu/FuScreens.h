#pragma once
// The game's still screens, from SCRNRES.RES: 640 x 480 pictures in 256
// colours. See docs/FORMATS.md.

#include <cstdint>

#include "fu/Aircraft.h"
#include "fu/LgImage.h"
#include "fu/ResFile.h"

namespace fu {

inline constexpr const char *kScreensFile = "SCRNRES.RES";

// A picture that brings its palette, in a compound resource of its own: a
// bitmap header, a rectangle and the offset of the palette in the resource,
// then the pixels. Colours the palette doesn't have are black. Throws
// FormatError.
Image screenPicture(ByteView resource);
Palette screenPalette(ByteView resource); // its colours alone
// Such colours, which are at `at` in the resource.
Palette colourTable(ByteView resource, size_t at);
// One of several pictures in a resource (PANEL4.RES): the same header, then
// pixels, plain or in runs, in the colours of the screen it is on. Alpha 0
// where that shows through. Throws FormatError.
Image screenBitmap(ByteView item, const Palette &palette);
// The same by its id. Throws if the file doesn't have it.
Image screenPicture(const ResFile &screens, uint16_t id);

// The two screens the game starts with: plain bitmaps, each with its palette in
// the resource before it. The company's logo comes up first (0x102EC), then the
// title while the hangar loads (0x3C3D8).
enum class FirstScreen : uint16_t { Logo = 0x1ce9, Title = 0x123 };
// Throws if the file doesn't have it.
Image firstPicture(const ResFile &screens, FirstScreen which);

// "Greetings from ...": the picture that shows while an area's scenery loads,
// 0 ... 10 as in sceneryLocation(). Throws if the file doesn't have it.
inline constexpr uint16_t kGreetings = 0x5dd;
Image greetingsPicture(const ResFile &screens, int area);
// The notes on a yellow pad that show while lesson 0 ... 34 loads: speeds,
// what to remember, common errors. Throws if the file doesn't have it. Their
// ids are 5 higher in the Windows 95 edition's English file, as the photos'.
inline constexpr uint16_t kLessonNotes = 0x5e5;
Image lessonNotes(const ResFile &screens, int lesson, bool windows95);
// A photo of the whole airplane, without words on it: one of those the game
// shows while a flight loads. Their ids are 5 higher in the Windows 95
// edition's English file, after its five more areas. Throws if the file doesn't have it.
Image airplanePhoto(const ResFile &screens, Aircraft which, bool windows95);

} // namespace fu
