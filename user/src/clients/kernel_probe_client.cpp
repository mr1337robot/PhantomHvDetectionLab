#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "kernel_probe_client.h"

#include <windows.h>

#include "../../../shared/hvdetect_abi.h"

#include <sstream>
#include <vector>

namespace phdl
{
namespace
{
std::wstring widen(const std::string &input)
{
    // Driver paths arrive from CLI/JSON-friendly UTF-8 strings; SCM APIs need
    // UTF-16. Keeping conversion local avoids leaking Windows types into Options.
    if (input.empty())
        return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, input.c_str(), -1, nullptr, 0);
    std::wstring output(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, input.c_str(), -1, output.data(), needed);
    if (!output.empty() && output.back() == L'\0')
        output.pop_back();
    return output;
}

bool ioctl_buffer(HANDLE device, DWORD code, void *buffer, DWORD buffer_size, DWORD *bytes)
{
    // The companion probe ABI is METHOD_BUFFERED, matching the kernel driver's
    // single in/out system buffer contract.
    DWORD returned = 0;
    const BOOL ok = DeviceIoControl(device, code, buffer, buffer_size, buffer, buffer_size, &returned, nullptr);
    if (bytes)
        *bytes = returned;
    return ok != FALSE;
}

SC_HANDLE open_scm(ResultSink &sink)
{
    /*
     * SCM access is intentionally explicit. The lab does not auto-elevate or
     * hide service failures because those are useful setup facts in reports.
     */
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ALL_ACCESS);
    if (!scm)
        sink.add_error("kernel-probe", "scm.open", "OpenSCManager failed: " + hex64(GetLastError()));
    return scm;
}

void install_driver(const Options &options, ResultSink &sink)
{
    /*
     * Install is idempotent: if the service exists, open it and report success.
     * This keeps repeated load/capture/unload cycles from becoming noisy.
     */
    SC_HANDLE scm = open_scm(sink);
    if (!scm)
        return;

    const std::wstring path = widen(options.ProbeDriverPath);
    SC_HANDLE service = CreateServiceW(scm,
                                       HVDETECT_SERVICE_NAME,
                                       HVDETECT_SERVICE_NAME,
                                       SERVICE_ALL_ACCESS,
                                       SERVICE_KERNEL_DRIVER,
                                       SERVICE_DEMAND_START,
                                       SERVICE_ERROR_NORMAL,
                                       path.c_str(),
                                       nullptr,
                                       nullptr,
                                       nullptr,
                                       nullptr,
                                       nullptr);
    if (!service && GetLastError() == ERROR_SERVICE_EXISTS)
        service = OpenServiceW(scm, HVDETECT_SERVICE_NAME, SERVICE_ALL_ACCESS);

    if (service)
    {
        sink.add_value("kernel-probe", "service.install", "ok", options.ProbeDriverPath);
        CloseServiceHandle(service);
    }
    else
    {
        sink.add_error("kernel-probe", "service.install", "CreateService/OpenService failed: " + hex64(GetLastError()));
    }
    CloseServiceHandle(scm);
}

void start_driver(ResultSink &sink)
{
    SC_HANDLE scm = open_scm(sink);
    if (!scm)
        return;
    SC_HANDLE service = OpenServiceW(scm, HVDETECT_SERVICE_NAME, SERVICE_ALL_ACCESS);
    if (!service)
    {
        sink.add_error("kernel-probe", "service.start", "OpenService failed: " + hex64(GetLastError()));
        CloseServiceHandle(scm);
        return;
    }

    const BOOL ok = StartServiceW(service, 0, nullptr);
    if (ok || GetLastError() == ERROR_SERVICE_ALREADY_RUNNING)
        sink.add_value("kernel-probe", "service.start", "ok");
    else
        sink.add_error("kernel-probe", "service.start", "StartService failed: " + hex64(GetLastError()));
    CloseServiceHandle(service);
    CloseServiceHandle(scm);
}

void stop_driver(ResultSink &sink)
{
    SC_HANDLE scm = open_scm(sink);
    if (!scm)
        return;
    SC_HANDLE service = OpenServiceW(scm, HVDETECT_SERVICE_NAME, SERVICE_ALL_ACCESS);
    if (!service)
    {
        sink.add_error("kernel-probe", "service.stop", "OpenService failed: " + hex64(GetLastError()));
        CloseServiceHandle(scm);
        return;
    }

    SERVICE_STATUS status = {};
    if (ControlService(service, SERVICE_CONTROL_STOP, &status) || GetLastError() == ERROR_SERVICE_NOT_ACTIVE)
        sink.add_value("kernel-probe", "service.stop", "ok");
    else
        sink.add_error("kernel-probe", "service.stop", "ControlService failed: " + hex64(GetLastError()));
    CloseServiceHandle(service);
    CloseServiceHandle(scm);
}

void uninstall_driver(ResultSink &sink)
{
    SC_HANDLE scm = open_scm(sink);
    if (!scm)
        return;
    SC_HANDLE service = OpenServiceW(scm, HVDETECT_SERVICE_NAME, SERVICE_ALL_ACCESS);
    if (!service)
    {
        sink.add_error("kernel-probe", "service.uninstall", "OpenService failed: " + hex64(GetLastError()));
        CloseServiceHandle(scm);
        return;
    }

    if (DeleteService(service))
        sink.add_value("kernel-probe", "service.uninstall", "ok");
    else
        sink.add_error("kernel-probe", "service.uninstall", "DeleteService failed: " + hex64(GetLastError()));
    CloseServiceHandle(service);
    CloseServiceHandle(scm);
}

void query_kernel_probe(const Options &options, ResultSink &sink)
{
    /*
     * Kernel probing is optional and safe-by-default. If the companion driver
     * is absent, native baselines still run and the report records why kernel
     * rows are missing.
     */
    HANDLE device = CreateFileW(HVDETECT_WIN32_DEVICE_NAME, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (device == INVALID_HANDLE_VALUE)
    {
        sink.add_skipped("kernel-probe", "ioctl.open", "PhantomHvDetectionLabProbe device is not available");
        return;
    }

    HVDETECT_CAPABILITIES caps = {};
    caps.Header.Size = sizeof(caps);
    caps.Header.Version = HVDETECT_ABI_VERSION;
    caps.Header.Command = IOCTL_HVDETECT_QUERY_CAPABILITIES;
    DWORD bytes = 0;
    if (ioctl_buffer(device, IOCTL_HVDETECT_QUERY_CAPABILITIES, &caps, sizeof(caps), &bytes))
    {
        sink.add_value("kernel-probe", "capabilities.active_processors", std::to_string(caps.ActiveProcessorCount));
        sink.add_value("kernel-probe", "capabilities.supported_probe_mask", hex64(caps.SupportedProbeMask));
    }
    else
    {
        sink.add_error("kernel-probe", "capabilities", "IOCTL failed: " + hex64(GetLastError()));
    }

    std::vector<unsigned char> probe_buffer(sizeof(HVDETECT_PROBE_RESULT));
    auto *request = reinterpret_cast<HVDETECT_PROBE_REQUEST *>(probe_buffer.data());
    request->Header.Size = sizeof(HVDETECT_PROBE_REQUEST);
    request->Header.Version = HVDETECT_ABI_VERSION;
    request->Header.Command = IOCTL_HVDETECT_RUN_PROBES;
    /*
     * Destructive kernel probes remain opt-in at the ABI level even though the
     * current companion driver only exposes read-only snapshots. This prevents
     * future expansion from silently becoming unsafe.
     */
    request->Header.Flags = options.AllowDestructiveKernelProbes ? HVDETECT_REQUEST_FLAG_ALLOW_DESTRUCTIVE : 0;
    request->ProbeMask = HVDETECT_PROBE_DEFAULT_MASK;
    request->MaxRecords = HVDETECT_MAX_CPU_RECORDS;
    request->TargetMsr = 0x480;
    request->TargetPmc = 0;

    if (ioctl_buffer(device, IOCTL_HVDETECT_RUN_PROBES, probe_buffer.data(), static_cast<DWORD>(probe_buffer.size()), &bytes))
    {
        const auto *result = reinterpret_cast<const HVDETECT_PROBE_RESULT *>(probe_buffer.data());
        sink.add_value("kernel-probe", "records.count", std::to_string(result->RecordCount));
        sink.add_value("kernel-probe", "records.dropped", std::to_string(result->DroppedRecordCount));
        for (std::uint32_t i = 0; i < result->RecordCount && i < HVDETECT_MAX_CPU_RECORDS; ++i)
        {
            /*
             * Project each CPU record into flat rows instead of nesting JSON.
             * Flat keys make CSV usable and make report compare rows line up
             * naturally across unloaded, loaded, and hook-lab captures.
             */
            const auto &record = result->Records[i];
            const std::string prefix = "cpu" + std::to_string(record.ProcessorIndex) + ".";
            const auto rdmsr_status = [&]() {
                return record.ExceptionCodeRdmsr == 0 ? ("ok " + hex64(record.RdmsrValue)) : ("fault " + hex64(record.ExceptionCodeRdmsr));
            };
            const auto rdpmc_status = [&]() {
                return record.ExceptionCodeRdpmc == 0 ? ("ok " + hex64(record.RdpmcValue)) : ("fault " + hex64(record.ExceptionCodeRdpmc));
            };
            sink.add_value("kernel-probe", prefix + "processor", "group=" + std::to_string(record.ProcessorGroup) + " number=" + std::to_string(record.ProcessorNumber));
            sink.add_value("kernel-probe", prefix + "tsc", hex64(record.Tsc), "per-core kernel snapshot");
            sink.add_value("kernel-probe", prefix + "cr0", hex64(record.Cr0), "kernel snapshot");
            sink.add_value("kernel-probe", prefix + "cr2", hex64(record.Cr2), "kernel snapshot");
            sink.add_value("kernel-probe", prefix + "cr3", hex64(record.Cr3), "kernel snapshot");
            sink.add_value("kernel-probe", prefix + "cr4", hex64(record.Cr4), "kernel snapshot");
            sink.add_value("kernel-probe", prefix + "xcr0", hex64(record.Xcr0), "kernel snapshot");
            sink.add_value("kernel-probe", prefix + "efer", hex64(record.Efer), "kernel snapshot");
            sink.add_value("kernel-probe", prefix + "pat", hex64(record.Pat), "kernel snapshot");
            sink.add_value("kernel-probe", prefix + "debugctl", hex64(record.Debugctl), "kernel snapshot");
            sink.add_value("kernel-probe", prefix + "tsc_aux", hex64(record.TscAux), "kernel snapshot");
            sink.add_value("kernel-probe", prefix + "vmx_basic", (record.ResultFlags & HVDETECT_RESULT_FLAG_RDMSR_VMX_BASIC_OK) ? hex64(record.VmxBasic) : "fault");
            sink.add_value("kernel-probe", prefix + "svm_vm_cr", hex64(record.SvmVmCr), "AMD SVM VM_CR MSR snapshot when readable");
            sink.add_value("kernel-probe", prefix + "gdtr", hex64(record.GdtrBase) + ":" + std::to_string(record.GdtrLimit));
            sink.add_value("kernel-probe", prefix + "idtr", hex64(record.IdtrBase) + ":" + std::to_string(record.IdtrLimit));
            sink.add_value("kernel-probe", prefix + "ldtr", hex64(record.LdtrSelector));
            sink.add_value("kernel-probe", prefix + "tr", hex64(record.TrSelector));
            sink.add_value("kernel-probe", prefix + "rdmsr_target", rdmsr_status(), "fault-guarded kernel RDMSR target");
            sink.add_value("kernel-probe", prefix + "rdpmc_target", rdpmc_status(), "fault-guarded kernel RDPMC target");
            sink.add_value("kernel-probe", prefix + "kernel_cpuid_cycles", std::to_string(record.KernelCpuidCycles), "kernel CPUID timing snapshot");
        }
    }
    else
    {
        sink.add_error("kernel-probe", "run_probes", "IOCTL failed: " + hex64(GetLastError()));
    }

    CloseHandle(device);
}
}

void run_kernel_probe_actions(const Options &options, ResultSink &sink)
{
    /*
     * Preserve the user's requested lifecycle order. This supports one-shot
     * commands like install/start/query/stop/uninstall as well as query-only
     * runs when the service is already managed externally.
     */
    if (options.InstallProbeDriver)
        install_driver(options, sink);
    if (options.StartProbeDriver)
        start_driver(sink);
    if (options.QueryKernelProbe)
        query_kernel_probe(options, sink);
    if (options.StopProbeDriver)
        stop_driver(sink);
    if (options.UninstallProbeDriver)
        uninstall_driver(sink);
}
}
