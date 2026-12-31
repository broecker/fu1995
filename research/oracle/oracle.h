// Runs FLIGHT.EXE's own code, natively, on a DOSBox memory dump.
//
// A development tool for porting the flight model (docs/FLIGHT_MODEL.md,
// "How it is checked"): the dump is mapped at its linear addresses in a
// 64-bit Linux process, and the game's 32-bit routines are called in
// compatibility mode (code selector 0x23), so their integer and x87
// arithmetic is the CPU's own. Nothing of the game is built in: the code and
// data come from the dump.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace oracle {

// Linear addresses as the game ran: DOS/4GW put the code object at 0x22D000
// and the data object at 0x331000 in every dump so far, against 0x10000 and
// 0x130000 in the file.
constexpr uint32_t kCodeShift = 0x21D000, kDataShift = 0x201000;
inline uint32_t live(uint32_t fileAddress) {
  return fileAddress + (fileAddress < 0x130000 ? kCodeShift : kDataShift);
}

struct Regs {
  uint32_t eax = 0, edx = 0, ebx = 0, ecx = 0, esi = 0, edi = 0, ebp = 0;
};

// Maps linear 0x10000..0x4000000 and loads a flat image of the dump into it
// (research/flat.py: linear address = file offset).
void load(const std::string &flatImage);
// Restores the memory loaded last (fast: copies back from a private copy).
void reset();

uint8_t *mem(uint32_t fileAddress); // pointer to a global, by file address
inline int32_t &i32(uint32_t fileAddress) {
  return *reinterpret_cast<int32_t *>(mem(fileAddress));
}

// Calls a routine (file address) with Watcom's register convention; returns
// the registers as the routine left them.
Regs call(uint32_t fileAddress, Regs in = {});

// Records the file address of every instruction the game executes in later
// calls (single-stepping), or stops recording (nullptr).
void trace(std::vector<uint32_t> *sink);

// How many divide errors were handled as the game's own handler does
// (saturated and skipped) since the program started.
uint64_t divideFixes();

// Writes `ret` at a routine's entry, so that calls to it do nothing.
void stub(uint32_t fileAddress, uint32_t returnValue = 0);

} // namespace oracle
