#include "MemoryUse.h"

#include <algorithm>
#include <numeric>
#include <set>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// After windows.h, whose types it needs.
#include <psapi.h>
#else
#include <fstream>
#include <sstream>
#include <string>
#endif

#include "Flight.h"

namespace fu {

#ifdef _WIN32

ProcessMemory processMemory() {
  ProcessMemory out;
  PROCESS_MEMORY_COUNTERS c{};
  // The K32 name is in kernel32, so nothing more has to be linked.
  if (K32GetProcessMemoryInfo(GetCurrentProcess(), &c, sizeof c)) {
    out.valid = true;
    out.resident = c.WorkingSetSize;
    out.peak = c.PeakWorkingSetSize;
  }
  return out;
}

#else

// Linux's /proc; the file isn't there on other systems.
ProcessMemory processMemory() {
  ProcessMemory out;
  std::ifstream in("/proc/self/status");
  for (std::string line; std::getline(in, line);) {
    // "VmRSS:	  123456 kB"
    std::istringstream fields(line);
    std::string name;
    size_t kilobytes = 0;
    if (!(fields >> name >> kilobytes)) continue;
    if (name == "VmHWM:") out.peak = kilobytes * 1024;
    if (name == "VmRSS:") {
      out.resident = kilobytes * 1024;
      out.valid = true;
    }
  }
  return out;
}

#endif

const char *memoryPartName(MemoryPart p) {
  switch (p) {
  case MemoryPart::TerrainMeshes:
    return "terrain meshes";
  case MemoryPart::TerrainPhotos:
    return "terrain photos";
  case MemoryPart::DrawnTerrain:
    return "meshes, to draw";
  case MemoryPart::DrawnPhotos:
    return "photos, to draw";
  case MemoryPart::Airplane:
    return "airplane";
  case MemoryPart::Sound:
    return "sound";
  case MemoryPart::Picture:
    return "picture, shadows";
  }
  return "?";
}

size_t MemorySample::known() const {
  return std::accumulate(parts.begin(), parts.end(), size_t{0});
}

size_t MemorySample::other() const {
  const size_t sum = known();
  return process.valid && process.resident > sum ? process.resident - sum : 0;
}

size_t MemorySample::total() const {
  return process.valid ? process.resident : known();
}

MemorySample sampleMemory(const Flight &f) {
  MemorySample s;
  s.process = processMemory();
  const auto part = [&](MemoryPart p) -> size_t & {
    return s.parts[static_cast<size_t>(p)];
  };
  std::set<const Image *> images; // shared ones count once
  const auto addMesh = [&](const Mesh &m, size_t &meshes, size_t &textures) {
    meshes += m.memoryBytes();
    for (const Material &material : m.materials)
      if (material.texture && images.insert(material.texture.get()).second)
        textures += material.texture->rgba.capacity();
  };

  if (f.area)
    for (const TerrainTile &tile : f.area->tiles)
      for (const Mesh &m : tile.lods)
        addMesh(m, part(MemoryPart::TerrainMeshes),
                part(MemoryPart::TerrainPhotos));

  size_t &airplane = part(MemoryPart::Airplane);
  addMesh(f.exterior, airplane, airplane);
  addMesh(f.cockpit, airplane, airplane);
  airplane += (f.exteriorRest.capacity() + f.cockpitRest.capacity()) *
                  sizeof(glm::vec3) +
              f.panelClean.rgba.capacity();

  for (const SoundLibrary *library : {f.sounds.get(), f.instructor.get()})
    if (library) part(MemoryPart::Sound) += library->memoryBytes();

  const RenderMemory r = f.renderer.memory();
  part(MemoryPart::DrawnTerrain) = r.terrain;
  part(MemoryPart::DrawnPhotos) = r.photos;
  part(MemoryPart::Picture) = r.picture;
  airplane += r.models;
  s.photosDrawn = r.photosUnpacked;
  s.photos = r.photosTotal;
  return s;
}

} // namespace fu
