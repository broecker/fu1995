#pragma once
// The notepad at the right of the game's screen, on which the instructor's
// last words stay in writing: a picture for each aircraft (yellow paper in the
// Decathlon, white in the Pitts), from SCRNRES.RES.

#include "fuview/Aircraft.h"
#include "fuview/GameData.h"
#include "fuview/Mesh.h"

namespace fuview {

// The size for a 640 x 480 screen; the game has four, 0..3.
constexpr int kNotepadSize = 2;

// The picture in one of its resources. Throws FormatError.
Image notepadPicture(ByteView resource);
// The aircraft's, from the game's files. Throws if they don't have it.
Image notepadPicture(const ResFile &screens, Aircraft aircraft,
                     int size = kNotepadSize);

// Where the paper is free to write on, in parts of the picture's width and
// height.
struct NotepadPaper {
  float left = 0.05f, top = 0.165f, right = 0.95f, bottom = 0.96f;
};

} // namespace fuview
