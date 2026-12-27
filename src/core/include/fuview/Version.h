#pragma once

namespace fuview {

// Which build this is: "0.1.0" for a release, "0.1.0-124-g8d5b33f" for the
// 124th commit after it, with "-dirty" if files were changed since that commit.
const char *version();

} // namespace fuview
