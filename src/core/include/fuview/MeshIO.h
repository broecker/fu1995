#pragma once
// Mesh import/export. Exports go to standard formats so extracted Flight Unlimited assets
// open in Blender & co.; imports let the viewer show those files (and any PLY/OBJ).

#include <string>

#include "fuview/Mesh.h"

namespace fu93::fuview {

// Binary little-endian PLY with per-face colours (and per-vertex colours/uvs if present).
void writePly(const Mesh &mesh, const std::string &path);
// Wavefront OBJ plus a .mtl next to it (one material per distinct face colour; the texture,
// if any, is written as a PNG next to the OBJ).
void writeObj(const Mesh &mesh, const std::string &path);

// Reads .ply (ascii or binary little-endian) or .obj by extension. Throws on error.
Mesh readMesh(const std::string &path);

} // namespace fu93::fuview
