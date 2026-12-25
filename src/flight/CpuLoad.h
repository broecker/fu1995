#pragma once
// What this process and the machine's cores are busy with, read from /proc.
// Linux only: everywhere else a sample comes back not valid and the caller
// shows nothing.
//
//   CpuLoad cpu;
//   if (CpuSample s = cpu.take(); s.valid) ...   // a few times a second
//
// Load is counted in cores' worth rather than percent: 1.0 is one core kept
// busy, so a renderer spread over eight of them reads about 8. Each core's
// own figure is 0 to 1 and covers the whole machine, not just this process,
// since that is what /proc/stat counts.
//
// Threads are reported by name where they have one. Linux gives every thread
// the program's name to start with, so one that still carries it is counted
// as a worker rather than listed: a thread only stands out here once whoever
// made it has named it (pthread_setname_np).

#include <chrono>
#include <map>
#include <string>
#include <vector>

namespace fuview {

// Threads sharing a name are counted together: a pool of sixteen is one row
// carrying their total, not sixteen rows of a sixteenth each.
struct ThreadLoad {
  std::string name;
  int count = 0;
  float load = 0; // cores' worth, added over the threads of that name
};

struct CpuSample {
  bool valid = false;            // false for the first call and off Linux
  float process = 0;             // cores' worth used by this process
  float main = 0;                // the thread that draws
  std::vector<ThreadLoad> named; // threads someone has named
  float workers = 0;             // everything else, added up
  int workerCount = 0;
  int threads = 0;          // threads this process has right now
  std::vector<float> cores; // 0 to 1 each, the whole machine
};

class CpuLoad {
public:
  // The load since the previous call. The first one has nothing to compare
  // against and comes back not valid.
  CpuSample take();

private:
  using Clock = std::chrono::steady_clock;
  struct CoreTicks {
    unsigned long long busy = 0, total = 0;
  };

  bool started_ = false;
  Clock::time_point when_{};
  std::map<int, unsigned long long> threadTicks_; // by thread id
  std::vector<CoreTicks> cores_;
};

} // namespace fuview
