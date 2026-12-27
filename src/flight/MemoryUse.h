#pragma once
// What this process's memory is used for: the whole of it as the system counts
// it, and the large things in it added up from their own sizes.
//
//   const MemorySample s = sampleMemory(flight); // about once a second
//
// The parts are the arrays' sizes, without what the allocator adds. Whatever
// they don't explain (the program itself, SDL, the menu's pictures, memory
// freed but not given back) is the total less their sum: other().

#include <array>
#include <cstddef>

namespace fu {

struct Flight;

// The whole process. Linux and Windows; elsewhere not valid.
struct ProcessMemory {
  bool valid = false;
  size_t resident = 0; // bytes in RAM now
  size_t peak = 0;     // the most there ever were
};
ProcessMemory processMemory();

enum class MemoryPart {
  TerrainHeights, // the area's heights, which its meshes are made from
  TerrainPhotos,  // its photos, 4 bytes a pixel, which are drawn as they are
  DrawnTerrain,   // the renderer's meshes, of the tiles in view
  Airplane,       // models, cockpit and textures, the renderer's copy too
  Sound,          // the game's sound files and what was decoded of them
  Picture,        // the picture, its depth buffer, the shadow maps
};
constexpr size_t kMemoryParts = 6;
const char *memoryPartName(MemoryPart p);

struct MemorySample {
  ProcessMemory process;
  std::array<size_t, kMemoryParts> parts{}; // bytes, by MemoryPart

  size_t known() const; // the parts' sum
  // What the parts don't explain; 0 where the process's total isn't known.
  size_t other() const;
  // The process's, or the parts' sum where that isn't known.
  size_t total() const;
};
MemorySample sampleMemory(const Flight &f);

} // namespace fu
