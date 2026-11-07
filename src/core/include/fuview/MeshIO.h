#pragma once
// Mesh import/export. Exports go to standard formats so extracted Flight
// Unlimited assets open in Blender & co.; imports let the viewer show those
// files (and any PLY/OBJ).

#include <string>

#include "fuview/Mesh.h"

namespace fu93::fuview {

// Binary little-endian PLY with per-face colours (textured faces get their
// material's average colour; PLY has no textures).
void writePly(const Mesh &mesh, const std::string &path);
// Wavefront OBJ plus a .mtl next to it: one material per mesh material
// (textures written as <stem>_<material>.png and referenced with map_Kd) and
// per distinct flat colour; lines as `l` elements.
void writeObj(const Mesh &mesh, const std::string &path);

// Reads .ply (ascii or binary little-endian) or .obj by extension. Throws on
// error.
Mesh readMesh(const std::string &path);

} // namespace fu93::fuview
