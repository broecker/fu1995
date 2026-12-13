#include "fuinstructor/AnalyzerRegistry.h"

#include <stdexcept>

#include "fuinstructor/Fu1995Analyzer.h"

namespace fuinstructor {

void AnalyzerRegistry::add(AnalyzerFactory factory) {
  if (!factory) throw std::invalid_argument("AnalyzerRegistry: empty factory");
  const std::unique_ptr<LessonAnalyzer> probe = factory();
  if (!probe)
    throw std::invalid_argument("AnalyzerRegistry: factory made no analyzer");
  const AnalyzerInfo info = probe->info();
  if (info.id.empty())
    throw std::invalid_argument("AnalyzerRegistry: analyzer without an id");
  for (size_t i = 0; i < infos_.size(); ++i) {
    if (infos_[i].id != info.id) continue;
    infos_[i] = info;
    factories_[i] = std::move(factory);
    return;
  }
  infos_.push_back(info);
  factories_.push_back(std::move(factory));
}

bool AnalyzerRegistry::contains(const std::string &id) const {
  for (const auto &info : infos_)
    if (info.id == id) return true;
  return false;
}

std::unique_ptr<LessonAnalyzer>
AnalyzerRegistry::create(const std::string &id) const {
  for (size_t i = 0; i < infos_.size(); ++i)
    if (infos_[i].id == id) return factories_[i]();
  std::string known;
  for (const auto &info : infos_)
    known += (known.empty() ? "" : ", ") + info.id;
  throw std::out_of_range("no lesson analyzer \"" + id + "\" (there are: " +
                          (known.empty() ? "none" : known) + ")");
}

void registerBuiltinAnalyzers(AnalyzerRegistry &registry) {
  registry.add([] { return std::make_unique<Fu1995Analyzer>(); });
}

} // namespace fuinstructor
