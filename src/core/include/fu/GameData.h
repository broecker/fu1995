#pragma once
// Access to the Flight Unlimited files, from either a directory (the CD
// contents or an installation) or the CD image itself. Files are found by name
// anywhere in the tree, ignoring case, because the CD and installed layouts
// differ.

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "fu/Binary.h"
#include "fu/IsoImage.h"
#include "fu/ResFile.h"

namespace fu {

class GameFiles {
public:
  // A directory or a CD image (IsoImage.h); throws std::runtime_error if neither.
  explicit GameFiles(const std::string &path);

  const std::string &source() const { return source_; }
  bool isIso() const { return iso_ != nullptr; }
  size_t fileCount() const { return byName_.size(); }
  // Every file, in the order of the CD or the folder.
  const std::vector<std::string> &paths() const { return paths_; }

  // Path of the file called `name` (case-insensitive), if present. When several
  // files share the name, the one with the shortest path wins.
  std::optional<std::string> find(const std::string &name) const;
  // Path of the file called `name` directly inside a folder called `folder`
  // (both case-insensitive), for names the CD has more than once: e.g.
  // ("GERPILE", "AUDINSTR.RES").
  std::optional<std::string> find(const std::string &folder,
                                  const std::string &name) const;
  // Every file of that name.
  std::vector<std::string> findAll(const std::string &name) const;
  Bytes read(const std::string &path) const;
  // Its first bytes, at most `count`.
  Bytes head(const std::string &path, size_t count) const;
  // Where that file is, for messages: a path of find()'s, and the image if it
  // is in one.
  std::string where(const std::string &path) const;
  // Paths of the files directly inside folders called `folder` (case-
  // insensitive, e.g. "RECORD"), sorted by file name.
  std::vector<std::string> list(const std::string &folder) const;
  // find + read + parse; throws std::runtime_error naming the missing file.
  ResFile openRes(const std::string &name) const;

private:
  std::string source_;
  std::unique_ptr<IsoImage> iso_;
  std::map<std::string, std::string> byName_; // upper-case file name -> path
  std::vector<std::string> paths_;            // every file
};

} // namespace fu
