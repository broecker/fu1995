#pragma once
// Looking Glass LZW decompression, as used by the "LG Res File v2" resource
// system (System Shock, Flight Unlimited era): 14-bit codes packed MSB-first,
// code 0x3FFE flushes the string table, code 0x3FFF ends the stream.

#include <optional>

#include "fuview/Binary.h"

namespace fu93::fuview {

// Decompresses an LG LZW stream. If expectedSize is given, output stops after
// that many bytes (resources store their uncompressed size); otherwise it runs
// to the end code. Throws FormatError if the stream is corrupt or runs past the
// end of the input.
Bytes lzwExpand(ByteView src,
                std::optional<size_t> expectedSize = std::nullopt);

} // namespace fu93::fuview
