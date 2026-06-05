#pragma once

#include "../cli/options.h"
#include "../core/result.h"

namespace phdl
{
// Owns SCM lifecycle actions and IOCTL collection for the companion probe
// driver. The probe driver is separate from Phantom so privileged diagnostic
// reads can be added without widening the hypervisor's production ABI.
void run_kernel_probe_actions(const Options &options, ResultSink &sink);
}
