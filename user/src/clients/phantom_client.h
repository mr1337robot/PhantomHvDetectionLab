#pragma once

#include "../cli/options.h"
#include "../core/result.h"

namespace phdl
{
// Queries the Phantom hypervisor control device. This is optional by design:
// absence of \\.\Phantom should produce skipped rows, not a failed run, so the
// same binary can capture native, unloaded, loaded, and hook-lab baselines.
void run_phantom_correlation(const Options &options, ResultSink &sink);
}
