#pragma once

#include "../cli/options.h"
#include "result.h"

#include <functional>
#include <string>
#include <vector>

namespace phdl
{
using ProbeFn = std::function<void(const Options &, ResultSink &)>;

// ProbeDescriptor is small on purpose: a probe declares how it should be
// grouped and exposes one runner. Dependency-heavy setup belongs in clients,
// not in the registry.
struct ProbeDescriptor
{
    std::string Name;
    std::string Category;
    ProbeFn Run;
};

// The registry gives the suite a scalable shape. New user-mode detectors can
// register as modules without expanding main.cpp into another monolith.
class ProbeRegistry
{
public:
    void add(std::string name, std::string category, ProbeFn fn);
    void run_all(const Options &options, ResultSink &sink) const;

private:
    std::vector<ProbeDescriptor> probes_;
};
}
