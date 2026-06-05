#include "cli/options.h"
#include "clients/kernel_probe_client.h"
#include "clients/phantom_client.h"
#include "core/probe_registry.h"
#include "output/writers.h"
#include "probes/user_probes.h"

#include <iostream>

int main(int argc, char **argv)
{
    phdl::Options options;
    if (!phdl::parse_args(argc, argv, &options))
    {
        phdl::print_usage();
        return 2;
    }

    phdl::ResultSink sink;
    phdl::ProbeRegistry registry;
    /*
     * The run order is: always collect safe user-mode probes, optionally add
     * companion kernel-probe rows, optionally correlate with Phantom telemetry,
     * then write artifacts. That makes unloaded/native captures comparable to
     * loaded/hook-lab captures because the base row set is always present.
     */
    phdl::register_user_probes(registry);
    registry.run_all(options, sink);

    if (options.QueryKernelProbe ||
        options.InstallProbeDriver ||
        options.StartProbeDriver ||
        options.StopProbeDriver ||
        options.UninstallProbeDriver)
    {
        phdl::run_kernel_probe_actions(options, sink);
    }

    if (options.QueryPhantom)
        phdl::run_phantom_correlation(options, sink);

    if (!phdl::write_json(options, sink))
        sink.add_error("output", "json", "failed to write " + options.JsonPath);
    if (!phdl::write_csv(options, sink))
        sink.add_error("output", "csv", "failed to write " + options.CsvPath);

    const std::size_t detections = sink.detection_count();
    std::cout << "PhantomHvDetectionLab phase=" << options.Phase
              << " results=" << sink.items().size()
              << " detections=" << detections
              << " json=" << options.JsonPath
              << " csv=" << options.CsvPath
              << "\n";
    return options.FailOnDetection && detections ? 1 : 0;
}
