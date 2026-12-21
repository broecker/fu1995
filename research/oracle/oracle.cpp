#include "oracle.h"

#include <asm/prctl.h>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>
#include <vector>

namespace oracle {
namespace {

// Linux refuses mappings below vm.mmap_min_addr, 64 KB on most systems. The
// game's flight code never reads the first 64 KB (DOS's interrupt table and
// kernel), so the dump is mapped from there up.
constexpr uint32_t kLow = 0x10000, kHigh = 0x4000000;
constexpr uint32_t kStackLow = 0x50000000, kStackSize = 0x100000;
std::vector<uint8_t> pristine;
std::vector<uint32_t> *traceSink = nullptr;
uint64_t g_divideFixes = 0;
unsigned long g_hostFs = 0; // the host's thread pointer (FS base)

} // namespace
} // namespace oracle

// The thunk: 64-bit code saves its state, switches to a stack below 4 GB and
// far-returns into 32-bit code, which calls the routine and far-returns back.
extern "C" {
uint32_t g_regs[7]; // eax edx ebx ecx esi edi ebp
uint32_t g_fn;
uint64_t g_rsp;
uint32_t g_trace;
void oracle_enter(uint64_t stackTop);
}
__asm__(R"(
  .text
  .globl oracle_enter
oracle_enter:
  push %rbx; push %rbp; push %r12; push %r13; push %r14; push %r15
  mov %rsp, g_rsp(%rip)
  mov $0x2b, %eax; mov %eax, %ds; mov %eax, %es
  mov %rdi, %rsp
  pushq $0x23
  lea oracle_stub32(%rip), %rax
  push %rax
  lretq
oracle_back64:
  mov g_rsp(%rip), %rsp
  pop %r15; pop %r14; pop %r13; pop %r12; pop %rbp; pop %rbx
  ret

  .code32
oracle_stub32:
  cld
  movl g_regs+0, %eax
  movl g_regs+4, %edx
  movl g_regs+8, %ebx
  movl g_regs+12, %ecx
  movl g_regs+16, %esi
  movl g_regs+20, %edi
  movl g_regs+24, %ebp
  testl $1, g_trace
  jz 1f
  pushfl
  orl $0x100, (%esp)
  popfl
1:
  call *g_fn
  pushfl
  andl $0xfffffeff, (%esp)
  popfl
  movl %eax, g_regs+0
  movl %edx, g_regs+4
  movl %ebx, g_regs+8
  movl %ecx, g_regs+12
  movl %esi, g_regs+16
  movl %edi, g_regs+20
  movl %ebp, g_regs+24
  pushl $0x33
  pushl $oracle_back64
  lret
  .code64
)");

namespace oracle {
namespace {

// The game's divide-error handler (exception 0, installed at 0x8C62B:
// 0xC8370, then 0xC8449) doesn't stop it: it decodes the div or idiv,
// skips it and saturates the result. An idiv whose dividend (edx) and
// divisor have the same sign (0 counts as positive) gives 0x7FFFFFFF,
// remainder 0xFFFFFFFF; otherwise 0x80000001, remainder 0. A div gives
// 0xFFFFFFFF in both. The game counts them at 0x1403BC (live 0x3413BC):
// over 117,000 in a session at full throttle (the propeller, 0x742FC).
// Done here for 32-bit register divisors, the only kind seen; anything
// else still stops.
uint64_t &reg32(ucontext_t *u, int r) {
  static const int map[8] = {REG_RAX, REG_RCX, REG_RDX, REG_RBX,
                             REG_RSP, REG_RBP, REG_RSI, REG_RDI};
  return reinterpret_cast<uint64_t &>(u->uc_mcontext.gregs[map[r]]);
}

bool fixDivide(ucontext_t *u) {
  const uint8_t *ip = reinterpret_cast<const uint8_t *>(
      uintptr_t(u->uc_mcontext.gregs[REG_RIP]));
  if (ip[0] != 0xF7 || (ip[1] & 0xC0) != 0xC0) return false;
  const int op = (ip[1] >> 3) & 7, rm = ip[1] & 7;
  if (op != 6 && op != 7) return false;
  const int32_t divisor = int32_t(uint32_t(reg32(u, rm)));
  const int32_t high = int32_t(uint32_t(reg32(u, 2)));
  uint32_t q, r;
  if (op == 6) {
    q = r = 0xFFFFFFFFu;
  } else if ((high >= 0) == (divisor >= 0)) {
    q = 0x7FFFFFFFu, r = 0xFFFFFFFFu;
  } else {
    q = 0x80000001u, r = 0;
  }
  reg32(u, 0) = q;
  reg32(u, 2) = r;
  u->uc_mcontext.gregs[REG_RIP] += 2;
  ++g_divideFixes;
  return true;
}

void onFault(int sig, siginfo_t *si, void *context) {
  auto *u = static_cast<ucontext_t *>(context);
  if (sig == SIGTRAP && g_trace) {
    uint64_t rip = u->uc_mcontext.gregs[REG_RIP];
    if (traceSink && rip >= kCodeShift + 0x10000 && rip < kCodeShift + 0x114000)
      traceSink->push_back(uint32_t(rip - kCodeShift));
    return;
  }
  uint64_t rip = u->uc_mcontext.gregs[REG_RIP];
  uint32_t file = rip >= kCodeShift + 0x10000 && rip < kCodeShift + 0x114000
                      ? uint32_t(rip - kCodeShift)
                      : 0;
  if (sig == SIGFPE && u->uc_mcontext.gregs[REG_TRAPNO] == 0 && file &&
      fixDivide(u))
    return;
  // The game's code may have loaded FS, which zeroes the thread pointer
  // libc needs: put the host's back before reporting (and never return).
  syscall(SYS_arch_prctl, ARCH_SET_FS, g_hostFs);
  if (traceSink) { // what ran up to the fault, for a look afterwards
    if (FILE *f = std::fopen("oracle-fault-trace.txt", "w")) {
      for (uint32_t a : *traceSink) std::fprintf(f, "%x\n", a);
      std::fclose(f);
    }
  }
  std::fprintf(stderr,
               "oracle: signal %d at %#llx (file %#x), address %p, trap %lld\n",
               sig, (unsigned long long)rip, file, si->si_addr,
               (long long)u->uc_mcontext.gregs[REG_TRAPNO]);
  // What called it: return addresses on the game's stack (dwords that point
  // into the code object), nearest first.
  const uint32_t esp = uint32_t(u->uc_mcontext.gregs[REG_RSP]);
  if (esp >= kStackLow && esp < kStackLow + kStackSize) {
    std::fprintf(stderr, "oracle: on the stack:");
    int shown = 0;
    for (uint32_t a = esp; a + 4 <= kStackLow + kStackSize && shown < 16;
         a += 4) {
      const uint32_t v = *reinterpret_cast<const uint32_t *>(uintptr_t(a));
      if (v >= kCodeShift + 0x10000 && v < kCodeShift + 0x114000) {
        std::fprintf(stderr, " %#x", v - kCodeShift);
        ++shown;
      }
    }
    std::fprintf(stderr, "\n");
  }
  std::_Exit(3);
}

void installHandlers() {
  syscall(SYS_arch_prctl, ARCH_GET_FS, &g_hostFs);
  static char altStack[1 << 16];
  stack_t ss{};
  ss.ss_sp = altStack;
  ss.ss_size = sizeof altStack;
  sigaltstack(&ss, nullptr);
  struct sigaction sa {};
  sa.sa_sigaction = onFault;
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
  for (int s : {SIGSEGV, SIGILL, SIGBUS, SIGFPE, SIGTRAP})
    sigaction(s, &sa, nullptr);
}

} // namespace

void load(const std::string &flatImage) {
  static bool mapped = false;
  if (!mapped) {
    auto map = [](uint32_t at, uint32_t size, int prot) {
      void *want = reinterpret_cast<void *>(uintptr_t(at));
      void *p = mmap(want, size, prot,
                     MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
      if (p == want) return;
      const int error = errno;
      if (p != MAP_FAILED) munmap(p, size); // an old kernel took it as a hint
      char what[200];
      std::snprintf(
          what, sizeof what, "oracle: cannot map %#x-%#x: %s%s", at, at + size,
          p == MAP_FAILED ? std::strerror(error) : "placed elsewhere",
          error == EPERM ? " (is vm.mmap_min_addr above 65536?)" : "");
      throw std::runtime_error(what);
    };
    map(kLow, kHigh - kLow, PROT_READ | PROT_WRITE | PROT_EXEC);
    map(kStackLow, kStackSize, PROT_READ | PROT_WRITE);
    installHandlers();
    mapped = true;
  }
  FILE *f = std::fopen(flatImage.c_str(), "rb");
  if (!f) throw std::runtime_error("oracle: cannot open " + flatImage);
  pristine.assign(kHigh, 0);
  size_t n = std::fread(pristine.data(), 1, kHigh, f);
  std::fclose(f);
  if (n < 0x400000)
    throw std::runtime_error("oracle: image too short: " + flatImage);
  reset();
}

void reset() {
  std::memcpy(reinterpret_cast<void *>(uintptr_t(kLow)), pristine.data() + kLow,
              kHigh - kLow);
}

uint8_t *mem(uint32_t fileAddress) {
  return reinterpret_cast<uint8_t *>(uintptr_t(live(fileAddress)));
}

Regs call(uint32_t fileAddress, Regs in) {
  g_fn = live(fileAddress);
  uint32_t r[7] = {in.eax, in.edx, in.ebx, in.ecx, in.esi, in.edi, in.ebp};
  std::memcpy(g_regs, r, sizeof r);
  oracle_enter(kStackLow + kStackSize - 64);
  Regs out;
  out.eax = g_regs[0];
  out.edx = g_regs[1];
  out.ebx = g_regs[2];
  out.ecx = g_regs[3];
  out.esi = g_regs[4];
  out.edi = g_regs[5];
  out.ebp = g_regs[6];
  return out;
}

uint64_t divideFixes() { return g_divideFixes; }

void trace(std::vector<uint32_t> *sink) {
  traceSink = sink;
  g_trace = sink != nullptr;
}

void stub(uint32_t fileAddress, uint32_t returnValue) {
  uint8_t *p = mem(fileAddress);
  p[0] = 0xB8; // mov eax, imm32
  std::memcpy(p + 1, &returnValue, 4);
  p[5] = 0xC3; // ret
}

} // namespace oracle
