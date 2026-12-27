#pragma once
// The files of one area: in a zip file, or in a folder.

#include <filesystem>
#include <map>
#include <string>

#include "fu/Binary.h"

namespace fu::areas {

class AreaFiles {
public:
  // Reads only the zip's list of contents. Its files may be in a folder of
  // their own in there, as when a folder was packed. Throws FormatError.
  explicit AreaFiles(std::filesystem::path path);

  bool has(const std::string &name) const;
  // Throws FormatError, naming the file, if it is missing or damaged.
  Bytes read(const std::string &name) const;

private:
  struct Entry {
    uint32_t offset, packed, size, crc;
    uint16_t method;
  };
  Bytes part(uint64_t offset, uint64_t size) const; // of the zip

  std::filesystem::path path_;
  bool folder_;
  uint64_t zipSize_ = 0;
  std::string inside_; // the folder in the zip, "samedan/"
  std::map<std::string, Entry> entries_;
};

} // namespace fu::areas
