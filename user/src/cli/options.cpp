#include "options.h"

#include <cstdlib>
#include <iostream>
#include <limits>

namespace phdl
{
namespace
{
bool parse_uint(const char *text, std::uint32_t *out)
{
    // Use a strict decimal parser for repeatable scripts; partial values like
    // "100x" should fail instead of quietly becoming 100.
    char *end = nullptr;
    const unsigned long value = std::strtoul(text, &end, 10);
    if (!text[0] || !end || *end != 0 || value > std::numeric_limits<std::uint32_t>::max())
        return false;
    *out = static_cast<std::uint32_t>(value);
    return true;
}
}

void print_usage()
{
    std::cout
        << "PhantomHvDetectionLab --phase native|loaded|hooks [--json file] [--csv file]\n"
        << "         [--samples N] [--warmup N] [--phantom] [--kernel-probe]\n"
        << "         [--install-probe-driver] [--start-probe-driver]\n"
        << "         [--stop-probe-driver] [--uninstall-probe-driver]\n"
        << "         [--probe-driver-path file] [--include-fault-probes]\n"
        << "         [--include-privileged] [--allow-destructive-kernel-probes]\n"
        << "         [--phantom-hook-lab] [--phantom-leave-hook-active]\n"
        << "         [--phantom-inject-intel-flush] [--phantom-inject-vmcs-write]\n"
        << "         [--fail-on-detection]\n";
}

bool parse_args(int argc, char **argv, Options *options)
{
    /*
     * Flags intentionally compose instead of selecting a single mode. For
     * example, a run can capture safe user probes, Phantom telemetry, kernel
     * snapshots, and hook-lab evidence in one artifact.
     */
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        const auto require_value = [&](const char *name) -> const char * {
            if (i + 1 >= argc)
            {
                std::cerr << "missing value for " << name << "\n";
                return nullptr;
            }
            return argv[++i];
        };

        if (arg == "--help" || arg == "-h")
        {
            print_usage();
            std::exit(0);
        }
        else if (arg == "--phase")
        {
            const char *value = require_value("--phase");
            if (!value)
                return false;
            options->Phase = value;
        }
        else if (arg == "--json")
        {
            const char *value = require_value("--json");
            if (!value)
                return false;
            options->JsonPath = value;
        }
        else if (arg == "--csv")
        {
            const char *value = require_value("--csv");
            if (!value)
                return false;
            options->CsvPath = value;
        }
        else if (arg == "--probe-driver-path")
        {
            const char *value = require_value("--probe-driver-path");
            if (!value)
                return false;
            options->ProbeDriverPath = value;
        }
        else if (arg == "--samples")
        {
            const char *value = require_value("--samples");
            if (!value || !parse_uint(value, &options->Samples) || options->Samples == 0)
                return false;
        }
        else if (arg == "--warmup")
        {
            const char *value = require_value("--warmup");
            if (!value || !parse_uint(value, &options->Warmup))
                return false;
        }
        else if (arg == "--include-privileged")
            options->IncludePrivileged = true;
        else if (arg == "--include-fault-probes")
            options->IncludeFaultProbes = true;
        else if (arg == "--phantom")
            options->QueryPhantom = true;
        else if (arg == "--kernel-probe")
            options->QueryKernelProbe = true;
        else if (arg == "--install-probe-driver")
            options->InstallProbeDriver = true;
        else if (arg == "--start-probe-driver")
            options->StartProbeDriver = true;
        else if (arg == "--stop-probe-driver")
            options->StopProbeDriver = true;
        else if (arg == "--uninstall-probe-driver")
            options->UninstallProbeDriver = true;
        else if (arg == "--allow-destructive-kernel-probes")
            options->AllowDestructiveKernelProbes = true;
        else if (arg == "--phantom-hook-lab")
        {
            // Hook-lab implies Phantom correlation because install/topology
            // IOCTLs live behind the Phantom device.
            options->QueryPhantom = true;
            options->PhantomHookLab = true;
        }
        else if (arg == "--phantom-leave-hook-active")
        {
            options->QueryPhantom = true;
            options->PhantomHookLab = true;
            options->PhantomLeaveHookActive = true;
        }
        else if (arg == "--phantom-inject-intel-flush")
        {
            options->QueryPhantom = true;
            options->PhantomHookLab = true;
            options->PhantomInjectIntelFlush = true;
        }
        else if (arg == "--phantom-inject-vmcs-write")
        {
            options->QueryPhantom = true;
            options->PhantomHookLab = true;
            options->PhantomInjectVmcsWrite = true;
        }
        else if (arg == "--fail-on-detection")
            options->FailOnDetection = true;
        else
        {
            std::cerr << "unknown argument: " << arg << "\n";
            return false;
        }
    }

    return true;
}
}
