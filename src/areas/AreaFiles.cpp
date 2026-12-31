#include "AreaFiles.h"

#include <algorithm>
#include <array>
#include <fstream>

#include "Stb.h"

namespace fs = std::filesystem;

namespace fu::areas {
namespace {

// More than any area needs, and still what stb_image can count.
constexpr uint32_t kLargestFile = 1u << 30;

uint32_t crc32(const Bytes &data) {
  static const auto table = [] {
    std::array<uint32_t, 256> t{};
    for (uint32_t n = 0; n < 256; ++n) {
      uint32_t c = n;
      for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      t[n] = c;
    }
    return t;
  }();
  uint32_t c = ~0u;
  for (const uint8_t b : data) c = table[(c ^ b) & 0xFF] ^ (c >> 8);
  return ~c;
}

} // namespace

AreaFiles::AreaFiles(fs::path path)
    : path_(std::move(path)), folder_(fs::is_directory(path_)) {
  if (folder_) return;
  std::error_code error;
  zipSize_ = fs::file_size(path_, error);
  if (error) throw FormatError("can't read it: " + error.message());
  // The end record is the last thing but for a comment of up to 64 KB.
  constexpr size_t kEnd = 22;
  const uint64_t tail = std::min<uint64_t>(zipSize_, kEnd + 0xFFFF);
  const Bytes end = part(zipSize_ - tail, tail);
  size_t at = end.size();
  for (size_t i = end.size() + 1 - std::min(end.size() + 1, kEnd); i-- > 0;)
    if (readU32(end, i) == 0x06054b50) {
      at = i;
      break;
    }
  if (at == end.size()) throw FormatError("not a zip file, or cut short");
  const uint16_t count = readU16(end, at + 10);
  const uint32_t size = readU32(end, at + 12), offset = readU32(end, at + 16);
  if (count == 0xFFFF || offset == 0xFFFFFFFF)
    throw FormatError("a zip64 file; an area must be a plain zip");
  const Bytes list = part(offset, size);
  size_t p = 0;
  for (int i = 0; i < count; ++i) {
    if (readU32(list, p) != 0x02014b50)
      throw FormatError("the zip file's list of contents is damaged");
    const size_t name = readU16(list, p + 28), extra = readU16(list, p + 30),
                 comment = readU16(list, p + 32);
    const ByteView text = subspan(list, p + 46, name);
    Entry e{readU32(list, p + 42), readU32(list, p + 20), readU32(list, p + 24),
            readU32(list, p + 16), readU16(list, p + 10)};
    if (readU16(list, p + 8) & 1)
      throw FormatError("the zip file is encrypted");
    entries_[std::string(text.begin(), text.end())] = e;
    p += 46 + name + extra + comment;
  }
  if (!entries_.count("area.conf"))
    for (const auto &[name, e] : entries_)
      if (const size_t slash = name.find('/');
          slash != std::string::npos && name.substr(slash + 1) == "area.conf") {
        inside_ = name.substr(0, slash + 1);
        break;
      }
}

Bytes AreaFiles::part(uint64_t offset, uint64_t size) const {
  if (offset > zipSize_ || size > zipSize_ - offset)
    throw FormatError("the zip file is damaged or cut short");
  std::ifstream in(path_, std::ios::binary);
  Bytes data(size);
  in.seekg(static_cast<std::streamoff>(offset));
  in.read(reinterpret_cast<char *>(data.data()),
          static_cast<std::streamsize>(size));
  if (!in) throw FormatError("can't read it");
  return data;
}

bool AreaFiles::has(const std::string &name) const {
  return folder_ ? fs::is_regular_file(path_ / name)
                 : entries_.count(inside_ + name) > 0;
}

Bytes AreaFiles::read(const std::string &name) const {
  if (!has(name)) throw FormatError("no " + name + " in it");
  if (folder_) {
    if (fs::file_size(path_ / name) > kLargestFile)
      throw FormatError(name + " is too large");
    return readFile((path_ / name).string());
  }
  const Entry &e = entries_.at(inside_ + name);
  if (e.size > kLargestFile) throw FormatError(name + " is too large");
  // The name and the extra field are there again, not always as in the list.
  const Bytes head = part(e.offset, 30);
  if (readU32(head, 0) != 0x04034b50) throw FormatError(name + " is damaged");
  Bytes data =
      part(uint64_t(e.offset) + 30 + readU16(head, 26) + readU16(head, 28),
           e.packed);
  if (e.method == 8) {
    Bytes out(e.size);
    if (stbi_zlib_decode_noheader_buffer(
            reinterpret_cast<char *>(out.data()), static_cast<int>(out.size()),
            reinterpret_cast<const char *>(data.data()),
            static_cast<int>(data.size())) != static_cast<int>(out.size()))
      throw FormatError(name + " is damaged");
    data = std::move(out);
  } else if (e.method != 0) {
    throw FormatError(name + " is packed in a way this program can't read");
  }
  if (data.size() != e.size || crc32(data) != e.crc)
    throw FormatError(name + " is damaged");
  return data;
}

} // namespace fu::areas
