#include "CpuLoad.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#ifndef _WIN32
#include <unistd.h>
#endif

namespace fu {

#ifdef _WIN32

// Not done: it has neither /proc nor sysconf.
CpuSample CpuLoad::take() { return {}; }

#else

namespace {

struct Stat {
  bool ok = false;
  std::string name;
  unsigned long long ticks = 0; // utime + stime
};

// One line of /proc/<pid>/task/<tid>/stat. The fields are positional, but the
// second is the thread's name in brackets and may itself hold spaces or
// brackets, so counting from the front is unsafe: split what follows the LAST
// ')'. That leaves field 3 (the state) first, which puts utime and stime,
// fields 14 and 15, at offsets 11 and 12.
Stat readStat(const std::filesystem::path &path) {
  Stat out;
  std::ifstream in(path);
  std::string line;
  if (!in || !std::getline(in, line)) return out;
  const auto open = line.find('(');
  const auto close = line.rfind(')');
  if (open == std::string::npos || close == std::string::npos || close < open)
    return out;
  out.name = line.substr(open + 1, close - open - 1);

  std::istringstream rest(line.substr(close + 1));
  std::vector<std::string> fields;
  for (std::string f; rest >> f;) fields.push_back(f);
  if (fields.size() < 13) return out;
  out.ticks = std::strtoull(fields[11].c_str(), nullptr, 10) +
              std::strtoull(fields[12].c_str(), nullptr, 10);
  out.ok = true;
  return out;
}

} // namespace

CpuSample CpuLoad::take() {
  namespace fs = std::filesystem;
  CpuSample out;
  const auto now = Clock::now();

  std::error_code ec;
  if (!fs::exists("/proc/self/task", ec)) return out; // not Linux

  const int pid = static_cast<int>(::getpid());
  const double hz = static_cast<double>(::sysconf(_SC_CLK_TCK));
  const double seconds = std::chrono::duration<double>(now - when_).count();
  const bool canCompare = started_ && seconds > 0 && hz > 0;

  std::map<int, unsigned long long> ticksNow;
  std::map<std::string, ThreadLoad> byName;
  std::string processName;

  // The main thread's entry carries the program's name, which is also the
  // name every other thread starts with; read it first so the rest can be
  // told apart from it.
  if (const Stat s =
          readStat("/proc/self/task/" + std::to_string(pid) + "/stat");
      s.ok)
    processName = s.name;

  for (const auto &entry : fs::directory_iterator("/proc/self/task", ec)) {
    const int tid = std::atoi(entry.path().filename().string().c_str());
    if (tid <= 0) continue;
    const Stat s = readStat(entry.path() / "stat");
    if (!s.ok) continue;
    ++out.threads;
    ticksNow[tid] = s.ticks;
    if (!canCompare) continue;
    const auto before = threadTicks_.find(tid);
    if (before == threadTicks_.end()) continue; // new since the last sample
    const unsigned long long delta =
        s.ticks > before->second ? s.ticks - before->second : 0;
    const float load = static_cast<float>(delta / hz / seconds);
    out.process += load;
    if (tid == pid)
      out.main = load;
    else if (!s.name.empty() && s.name != processName) {
      ThreadLoad &t = byName[s.name];
      t.name = s.name;
      ++t.count;
      t.load += load;
    } else {
      out.workers += load;
      ++out.workerCount;
    }
  }
  for (auto &[name, t] : byName) out.named.push_back(t);

  // Per core, from /proc/stat: "cpuN user nice system idle iowait irq ...".
  std::vector<CoreTicks> coresNow;
  if (std::ifstream in("/proc/stat"); in) {
    std::string line;
    while (std::getline(in, line)) {
      if (line.rfind("cpu", 0) != 0) break; // the cpu lines come first
      std::istringstream fields(line);
      std::string label;
      fields >> label;
      if (label == "cpu") continue; // the total over all of them
      CoreTicks t;
      unsigned long long v = 0, idle = 0;
      for (int i = 0; i < 10 && fields >> v; ++i) {
        t.total += v;
        if (i == 3 || i == 4) idle += v; // idle and iowait
      }
      t.busy = t.total - idle;
      coresNow.push_back(t);
    }
  }
  if (canCompare && coresNow.size() == cores_.size())
    for (size_t i = 0; i < coresNow.size(); ++i) {
      const auto total = coresNow[i].total - cores_[i].total;
      const auto busy = coresNow[i].busy - cores_[i].busy;
      out.cores.push_back(total ? static_cast<float>(static_cast<double>(busy) /
                                                     static_cast<double>(total))
                                : 0.f);
    }

  threadTicks_ = std::move(ticksNow);
  cores_ = std::move(coresNow);
  when_ = now;
  started_ = true;
  out.valid = canCompare;
  return out;
}

#endif

} // namespace fu
