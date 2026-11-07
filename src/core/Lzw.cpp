#include "fuview/Lzw.h"

#include <algorithm>
#include <array>

namespace fu93::fuview {
namespace {

constexpr int kBits = 14;
constexpr uint32_t kEnd = (1u << kBits) - 1; // 0x3FFF
constexpr uint32_t kFlush = kEnd - 1;        // 0x3FFE
constexpr uint32_t kMaxCode = kEnd - 2;      // 0x3FFD: last code that may be assigned

class BitReader {
public:
    explicit BitReader(ByteView src) : src_(src) {}

    uint32_t code() {
        while (count_ <= 24) {
            // Past the end the original reads garbage; we feed zeros and let the caller
            // detect overrun.
            uint32_t byte = pos_ < src_.size() ? src_[pos_] : 0;
            ++pos_;
            buffer_ |= byte << (24 - count_);
            count_ += 8;
        }
        uint32_t value = buffer_ >> (32 - kBits);
        buffer_ <<= kBits;
        count_ -= kBits;
        return value;
    }

    bool overrun() const { return pos_ > src_.size() + 4; }

private:
    ByteView src_;
    size_t pos_ = 0;
    uint32_t buffer_ = 0;
    int count_ = 0;
};

} // namespace

Bytes lzwExpand(ByteView src, std::optional<size_t> expectedSize) {
    static thread_local std::array<uint16_t, 1u << kBits> prefix;
    static thread_local std::array<uint8_t, 1u << kBits> append;
    std::vector<uint8_t> stack;
    stack.reserve(4096);

    const size_t limit = expectedSize.value_or(SIZE_MAX);
    Bytes out;
    if (expectedSize) out.reserve(*expectedSize);
    if (limit == 0) return out;

    BitReader in(src);
    uint32_t nextCode = 256;

    // Writes the string for `code` (plus optional trailing char) and returns its first byte.
    auto emit = [&](uint32_t code, int trailing) -> uint8_t {
        stack.clear();
        if (trailing >= 0) stack.push_back(static_cast<uint8_t>(trailing));
        while (code > 255) {
            if (code >= nextCode || stack.size() > (1u << kBits))
                throw FormatError("corrupt LZW stream (bad code)");
            stack.push_back(append[code]);
            code = prefix[code];
        }
        stack.push_back(static_cast<uint8_t>(code));
        for (auto it = stack.rbegin(); it != stack.rend() && out.size() < limit; ++it) out.push_back(*it);
        return static_cast<uint8_t>(code);
    };

    auto readLiteral = [&]() -> uint32_t {
        uint32_t c = in.code();
        if (c > 255) throw FormatError("corrupt LZW stream (first code not a literal)");
        return c;
    };

    uint32_t oldCode = readLiteral();
    uint8_t character = static_cast<uint8_t>(oldCode);
    out.push_back(character);

    while (out.size() < limit) {
        uint32_t newCode = in.code();
        if (in.overrun()) throw FormatError("LZW stream runs past end of input");
        if (newCode == kEnd) break;
        if (newCode == kFlush) {
            nextCode = 256;
            oldCode = readLiteral();
            character = static_cast<uint8_t>(oldCode);
            out.push_back(character);
            continue;
        }
        if (newCode >= nextCode) {
            if (newCode != nextCode) throw FormatError("corrupt LZW stream (code out of range)");
            character = emit(oldCode, character); // the KwKwK case: old string + its first char
        } else {
            character = emit(newCode, -1);
        }
        if (nextCode <= kMaxCode) {
            prefix[nextCode] = static_cast<uint16_t>(oldCode);
            append[nextCode] = character;
            ++nextCode;
        }
        oldCode = newCode;
    }

    if (expectedSize && out.size() != *expectedSize)
        throw FormatError("LZW stream ended early (" + std::to_string(out.size()) + " of " +
                          std::to_string(*expectedSize) + " bytes)");
    return out;
}

} // namespace fu93::fuview
