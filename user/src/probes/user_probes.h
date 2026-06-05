#pragma once

#include "../core/probe_registry.h"

namespace phdl
{
// Registers safe user-mode probes first, followed by opt-in privileged and
// destructive placeholders. The order is stable so JSON/CSV diffs stay readable
// across native, loaded, and hook-lab captures.
void register_user_probes(ProbeRegistry &registry);
}
