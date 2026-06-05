#pragma once

#include "../cli/options.h"
#include "../core/result.h"

namespace phdl
{
bool write_json(const Options &options, const ResultSink &sink);
bool write_csv(const Options &options, const ResultSink &sink);
}

