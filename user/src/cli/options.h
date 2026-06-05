#pragma once

#include <cstdint>
#include <string>

namespace phdl
{
struct Options
{
    std::string Phase = "unspecified";
    std::string JsonPath = "PhantomHvDetectionLab.json";
    std::string CsvPath = "PhantomHvDetectionLab.csv";
    std::string ProbeDriverPath = "tools\\PhantomHvDetectionLab\\build\\bin\\Debug\\PhantomHvDetectionLabProbe.sys";
    std::uint32_t Samples = 1000;
    std::uint32_t Warmup = 100;
    bool IncludeFaultProbes = false;
    bool IncludePrivileged = false;
    bool QueryPhantom = false;
    bool QueryKernelProbe = false;
    bool InstallProbeDriver = false;
    bool StartProbeDriver = false;
    bool StopProbeDriver = false;
    bool UninstallProbeDriver = false;
    bool AllowDestructiveKernelProbes = false;
    bool FailOnDetection = false;
    bool PhantomHookLab = false;
    bool PhantomLeaveHookActive = false;
    bool PhantomInjectIntelFlush = false;
    bool PhantomInjectVmcsWrite = false;
};

void print_usage();
bool parse_args(int argc, char **argv, Options *options);
}
