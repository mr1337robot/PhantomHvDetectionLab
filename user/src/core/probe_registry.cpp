#include "probe_registry.h"

namespace phdl
{
void ProbeRegistry::add(std::string name, std::string category, ProbeFn fn)
{
    probes_.push_back(ProbeDescriptor{std::move(name), std::move(category), std::move(fn)});
}

void ProbeRegistry::run_all(const Options &options, ResultSink &sink) const
{
    for (const auto &probe : probes_)
        probe.Run(options, sink);
}
}

