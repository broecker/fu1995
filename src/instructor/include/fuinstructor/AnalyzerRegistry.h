#pragma once
// The lesson analyzers a program can choose from, by id, as
// fuengine::EngineRegistry holds the flight engines. A registry holds
// factories, so each lesson (or each analyzer shown side by side) gets its
// own.
//
//   AnalyzerRegistry analyzers;
//   registerBuiltinAnalyzers(analyzers);   // "fu1995"
//   analyzers.add([] { return std::make_unique<MyAnalyzer>(); });

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "fuinstructor/LessonAnalyzer.h"

namespace fuinstructor {

using AnalyzerFactory = std::function<std::unique_ptr<LessonAnalyzer>()>;

class AnalyzerRegistry {
public:
  // Adds an analyzer, or replaces the one with this id. The info is taken
  // from one the factory makes, so its id is the key.
  void add(AnalyzerFactory factory);

  bool contains(const std::string &id) const;
  // In the order they were added.
  const std::vector<AnalyzerInfo> &analyzers() const { return infos_; }
  // Throws std::out_of_range naming the id and the ones there are.
  std::unique_ptr<LessonAnalyzer> create(const std::string &id) const;

private:
  std::vector<AnalyzerInfo> infos_;
  std::vector<AnalyzerFactory> factories_;
};

// Fu1995Analyzer ("fu1995").
void registerBuiltinAnalyzers(AnalyzerRegistry &registry);

} // namespace fuinstructor
