#include "fuview/FuNotepad.h"

#include "fuview/FuScreens.h"

namespace fuview {
namespace {

// The first of an aircraft's four pictures ([0x13ABB8], used at 0x696A8).
constexpr uint16_t kPictures[kAircraftCount] = {0x1D83, 0x1D7F, 0x1D8B, 0x1D8F,
                                                0x1D87};
constexpr int kSizes = 4;

} // namespace

Image notepadPicture(const ResFile &screens, Aircraft aircraft, int size) {
  if (size < 0 || size >= kSizes) throw FormatError("no such size");
  return screenPicture(screens, static_cast<uint16_t>(
                                    kPictures[aircraftIndex(aircraft)] + size));
}

} // namespace fuview
