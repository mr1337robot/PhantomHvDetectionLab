#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "phantom_client.h"

#include <windows.h>

#include "../../../shared/phantom_abi.h"

#include <cstdint>
#include <sstream>

namespace phdl
{
namespace
{
bool ioctl_buffer(HANDLE device, DWORD code, void *buffer, DWORD buffer_size, DWORD *bytes)
{
    // Phantom's diagnostics use buffered in/out structs, so callers pass one
    // mutable buffer and then validate the returned byte count before reading.
    DWORD returned = 0;
    const BOOL ok = DeviceIoControl(device, code, buffer, buffer_size, buffer, buffer_size, &returned, nullptr);
    if (bytes)
        *bytes = returned;
    return ok != FALSE;
}

template <typename T>
void init_header(T &value)
{
    // Keep Phantom request initialization in one place so ABI-version drift is
    // obvious when a structure is added or changed.
    value.Header.Size = sizeof(value);
    value.Header.Version = PHANTOM_IOCTL_VERSION;
}

bool phantom_inject_fault(HANDLE device, std::uint32_t fault_point, std::uint32_t vcpu, const std::string &name, ResultSink &sink)
{
    /*
     * Fault points are debug/test-only levers. A Release or non-lab driver
     * should reject them, which is recorded as skipped rather than failed.
     */
    HV_FAULT_INJECTION_REQUEST request = {};
    init_header(request);
    request.FaultPoint = fault_point;
    request.VcpuId = vcpu;

    DWORD bytes = 0;
    const bool ok = ioctl_buffer(device, IOCTL_HV_INJECT_TEST_FAULT, &request, sizeof(request), &bytes);
    if (ok)
        sink.add_value("phantom-lab", name, "armed", "Debug/test fault IOCTL accepted");
    else
        sink.add_skipped("phantom-lab", name, "Fault IOCTL unavailable or rejected: " + hex64(GetLastError()));
    return ok;
}

std::string stage2_backend_name(std::uint32_t backend)
{
    switch (backend)
    {
    case HvStage2BackendIntelEpt:
        return "ept";
    case HvStage2BackendAmdNptStub:
        return "npt_stub";
    case HvStage2BackendAmdNpt:
        return "npt";
    case HvStage2BackendNone:
    default:
        return "none";
    }
}

std::string stage2_topology_detail(const HV_EPT_TOPOLOGY_INFO &info)
{
    std::ostringstream detail;
    detail << "backend=" << stage2_backend_name(info.Stage2BackendKind)
           << " vcpu=" << info.VcpuId
           << " active_slots=" << info.ActiveHookSlots
           << " root=" << hex64(info.Stage2RootPa)
           << " aux_root=" << hex64(info.Stage2AuxRootPa);
    return detail.str();
}

std::string ept_topology_detail(const HV_EPT_TOPOLOGY_INFO &info)
{
    std::ostringstream detail;
    detail << "splits=" << info.DynamicSplitCount
           << " shared_pd=" << info.SharedPdCount
           << " private_pd=" << info.PrivatePdCount
           << " shared_pml1=" << info.SharedPml1SplitCount
           << " eptp=" << hex64(info.EptPointer)
           << " pml4=" << hex64(info.Pml4Pa);
    return detail.str();
}

std::string npt_topology_detail(const HV_EPT_TOPOLOGY_INFO &info)
{
    std::ostringstream detail;
    detail << "vcpu_shared_pml2=" << info.NptSharedPml2Count
           << " vcpu_root_pages=" << info.NptPrivateRootPageCount
           << " vcpu_copied_pml2=" << info.NptPrivateCopiedPml2Count
           << " vcpu_splits=" << info.NptDynamicSplitCount
           << " primary_roots=" << info.NptActivePrimaryRootCount
           << " secondary_roots=" << info.NptActiveSecondaryRootCount
           << " total_root_pages=" << info.NptGlobalPrivateRootPageCount
           << " total_copied_pml2=" << info.NptGlobalPrivateCopiedPml2Count
           << " total_splits=" << info.NptGlobalDynamicSplitCount
           << " active_steps=" << info.NptGlobalActiveStepCount
           << " ncr3=" << hex64(info.Stage2RootPa);
    return detail.str();
}

void phantom_query_topology(HANDLE device, const std::string &suffix, ResultSink &sink)
{
    /*
     * The topology query returns one union-like result shape for Intel EPT and
     * AMD NPT. The generic stage2 row gives a cross-vendor summary; the
     * backend-specific row preserves details needed for hook baseline diffs.
     */
    struct TopologyBuffer
    {
        HV_EPT_TOPOLOGY_QUERY Query;
        std::uint8_t Padding[sizeof(HV_EPT_TOPOLOGY_INFO) - sizeof(HV_EPT_TOPOLOGY_QUERY)];
    } buffer = {};

    init_header(buffer.Query);
    buffer.Query.VcpuId = 0;

    DWORD bytes = 0;
    if (ioctl_buffer(device, IOCTL_HV_QUERY_EPT_TOPOLOGY, &buffer, sizeof(buffer), &bytes))
    {
        const auto *info = reinterpret_cast<const HV_EPT_TOPOLOGY_INFO *>(&buffer);
        const std::string backend = stage2_backend_name(info->Stage2BackendKind);

        sink.add_value("phantom-lab", "stage2_topology." + suffix, backend, stage2_topology_detail(*info));
        if (info->Stage2BackendKind == HvStage2BackendIntelEpt)
            sink.add_value("phantom-lab", "ept_topology." + suffix, ept_topology_detail(*info));
        else if (info->Stage2BackendKind == HvStage2BackendAmdNpt)
            sink.add_value("phantom-lab", "npt_topology." + suffix, npt_topology_detail(*info));
    }
    else
    {
        sink.add_skipped("phantom-lab", "stage2_topology." + suffix, "Stage-2 topology IOCTL unavailable or rejected: " + hex64(GetLastError()));
    }
}

void run_phantom_hook_lab(HANDLE device, const Options &options, ResultSink &sink)
{
    /*
     * The hook lab uses Phantom's private synthetic page instead of patching a
     * real code page. That makes hook install/uninstall/topology behavior
     * observable without mutating user binaries or kernel text.
     */
    phantom_query_topology(device, "before_hook", sink);

    if (options.PhantomInjectIntelFlush)
        phantom_inject_fault(device, HvFaultStage2IntelFlush, 0xFFFFFFFFu, "fault.HvFaultStage2IntelFlush", sink);
    if (options.PhantomInjectVmcsWrite)
        phantom_inject_fault(device, HvFaultVmcsWrite, 0xFFFFFFFFu, "fault.HvFaultVmcsWrite", sink);

    constexpr std::size_t install_buffer_size =
        sizeof(HV_HOOK_INSTALL_REQUEST) > sizeof(HV_HOOK_INSTALL_RESULT)
            ? sizeof(HV_HOOK_INSTALL_REQUEST)
            : sizeof(HV_HOOK_INSTALL_RESULT);
    alignas(HV_HOOK_INSTALL_REQUEST) std::uint8_t install_buffer[install_buffer_size] = {};
    auto *install_request = reinterpret_cast<HV_HOOK_INSTALL_REQUEST *>(install_buffer);

    init_header(*install_request);
    install_request->TargetType = HvUserHookTargetPrivateTestPage;
    install_request->PatchLength = 1;
    install_request->TestPageFill = 0x90;
    install_request->PatchBytes[0] = 0xCC;
    /*
     * Execute-both asks Phantom to use the strongest available hook mode. The
     * fallback flag keeps older or vendor-limited backends testable while still
     * reporting the topology that was actually installed.
     */
    install_request->ExecuteMode = HvHookExecuteBoth;
    install_request->InstallFlags = HV_HOOK_INSTALL_FLAG_ALLOW_EXECUTE_MODE_FALLBACK;

    DWORD bytes = 0;
    const bool install_ok = ioctl_buffer(device, IOCTL_HV_HOOK_INSTALL, &install_buffer, sizeof(install_buffer), &bytes);
    const DWORD install_error = install_ok ? 0 : GetLastError();
    const auto *install_result = reinterpret_cast<const HV_HOOK_INSTALL_RESULT *>(&install_buffer);
    const bool install_result_valid = bytes >= sizeof(HV_HOOK_INSTALL_RESULT);
    std::ostringstream install_detail;
    install_detail << "ioctl=" << (install_ok ? "ok" : "failed")
                   << " win32=" << hex64(install_error)
                   << " bytes=" << bytes;
    if (install_result_valid)
    {
        install_detail << " ntstatus=" << hex64(install_result->InstallStatus)
                       << " hook_id=" << install_result->HookId
                       << " gpa=" << hex64(install_result->GuestPhysicalPage)
                       << " active=" << install_result->ActiveHookCount
                       << " pending_free=" << install_result->PendingFreeHookCount;
    }
    else
    {
        install_detail << " result=unavailable";
    }
    sink.add_detection("phantom-lab", "hook.install_private_test_page", !install_ok, install_ok ? "installed" : "failed", install_detail.str());

    phantom_query_topology(device, "after_hook_install", sink);

    if (!install_ok || !install_result_valid || install_result->HookId == 0)
        return;

    if (options.PhantomLeaveHookActive)
    {
        /*
         * This is intentionally dangerous and explicit: it leaves a lab hook in
         * place so the next driver unload can prove active-hook teardown.
         */
        sink.add_value("phantom-lab", "hook.left_active_for_unload_test", std::to_string(install_result->HookId), "Unload the driver after this run to test active-hook teardown.");
        return;
    }

    struct UninstallBuffer
    {
        HV_HOOK_UNINSTALL_REQUEST Request;
        std::uint8_t Padding[sizeof(HV_HOOK_UNINSTALL_RESULT) - sizeof(HV_HOOK_UNINSTALL_REQUEST)];
    } uninstall_buffer = {};

    init_header(uninstall_buffer.Request);
    uninstall_buffer.Request.HookId = install_result->HookId;

    const bool uninstall_ok = ioctl_buffer(device, IOCTL_HV_HOOK_UNINSTALL, &uninstall_buffer, sizeof(uninstall_buffer), &bytes);
    const auto *uninstall_result = reinterpret_cast<const HV_HOOK_UNINSTALL_RESULT *>(&uninstall_buffer);
    std::ostringstream uninstall_detail;
    uninstall_detail << "ioctl=" << (uninstall_ok ? "ok" : "failed")
                     << " ntstatus=" << hex64(uninstall_result->UninstallStatus)
                     << " hook_id=" << uninstall_result->HookId
                     << " active=" << uninstall_result->ActiveHookCount
                     << " pending_free=" << uninstall_result->PendingFreeHookCount;
    sink.add_detection("phantom-lab", "hook.uninstall_private_test_page", !uninstall_ok, uninstall_ok ? "uninstalled" : "failed", uninstall_detail.str());

    phantom_query_topology(device, "after_hook_uninstall", sink);
}
}

void run_phantom_correlation(const Options &options, ResultSink &sink)
{
    /*
     * Phantom correlation is optional. Native/unloaded baselines should still
     * produce useful detector rows, so device-open failure becomes a skipped
     * row rather than a process failure.
     */
    HANDLE device = CreateFileW(L"\\\\.\\Phantom", GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (device == INVALID_HANDLE_VALUE)
    {
        sink.add_skipped("phantom", "ioctl.open", "Phantom device \\\\.\\Phantom is not available");
        return;
    }

    sink.add_value("phantom", "ioctl.open", "true");

    HV_STATUS_INFO status = {};
    status.Header.Size = sizeof(status.Header);
    status.Header.Version = PHANTOM_IOCTL_VERSION;
    DWORD bytes = 0;
    if (ioctl_buffer(device, IOCTL_HV_QUERY_STATUS, &status, sizeof(status), &bytes))
    {
        sink.add_value("phantom", "status.cpu_count", std::to_string(status.CpuCount));
        sink.add_value("phantom", "status.launched_count", std::to_string(status.LaunchedCount), "Raw driver field; AMD builds may expose launch state through telemetry first");
        sink.add_value("phantom", "status.failed_count", std::to_string(status.FailedCount));
    }
    else
    {
        sink.add_error("phantom", "status", "IOCTL_HV_QUERY_STATUS failed with " + hex64(GetLastError()));
    }

    HV_MEMORY_STATS_INFO memory = {};
    memory.Header.Size = sizeof(memory.Header);
    memory.Header.Version = PHANTOM_IOCTL_VERSION;
    if (ioctl_buffer(device, IOCTL_HV_QUERY_MEMORY_STATS, &memory, sizeof(memory), &bytes))
    {
        sink.add_value("phantom", "memory.active_allocations", std::to_string(memory.Stats.ActiveAllocations));
        sink.add_value("phantom", "memory.active_bytes", std::to_string(memory.Stats.ActiveBytes));
        sink.add_value("phantom", "memory.private_heap_pages_used", std::to_string(memory.Stats.PrivateHeapPagesUsed));
        sink.add_value("phantom", "memory.private_heap_total_pages", std::to_string(memory.Stats.PrivateHeapTotalPages));
    }
    else
    {
        sink.add_error("phantom", "memory", "IOCTL_HV_QUERY_MEMORY_STATS failed with " + hex64(GetLastError()));
    }

    std::uint64_t telemetry_total = 0;
    std::uint64_t overflow_total = 0;
    for (std::uint32_t cpu = 0; cpu < status.CpuCount; ++cpu)
    {
        struct VcpuBuffer
        {
            HV_VCPU_STATE_QUERY Query;
            std::uint8_t Padding[sizeof(HV_VCPU_STATE_INFO) - sizeof(HV_VCPU_STATE_QUERY)];
        } buffer = {};

        init_header(buffer.Query);
        buffer.Query.VcpuId = cpu;
        if (ioctl_buffer(device, IOCTL_HV_QUERY_VCPU_STATE, &buffer, sizeof(buffer), &bytes))
        {
            const auto *info = reinterpret_cast<const HV_VCPU_STATE_INFO *>(&buffer);
            telemetry_total += info->TelemetryWriteIndex;
            overflow_total += info->TelemetryOverflowCount;
        }
    }

    if (status.CpuCount != 0)
    {
        sink.add_value("phantom", "telemetry.write_index_total", std::to_string(telemetry_total));
        sink.add_value("phantom", "telemetry.overflow_total", std::to_string(overflow_total));
    }

    HV_DETECTION_PROBES_INFO probes = {};
    probes.Header.Size = sizeof(probes.Header);
    probes.Header.Version = PHANTOM_IOCTL_VERSION;
    if (ioctl_buffer(device, IOCTL_HV_RUN_DETECTION_PROBES, &probes, sizeof(probes), &bytes))
    {
        /*
         * These rows are consistency probes, not proof of invisibility. They
         * flag contradictions such as hidden CPUID.VMX with readable VMX MSRs
         * or the wrong exception vector for XSETBV when OSXSAVE is hidden.
         */
        const bool vmx_contradiction = (probes.Flags & HV_DETECTION_PROBE_FLAG_CR4_VMXE_CONTRADICTION) != 0;
        sink.add_detection("phantom", "cpuid_cr4.vmxe_consistency", vmx_contradiction, vmx_contradiction ? "contradiction" : "consistent", "flags=" + hex64(probes.Flags));

        const bool xsetbv_ud = (probes.Flags & HV_DETECTION_PROBE_FLAG_XSETBV_OSXSAVE_CLEAR_UD) != 0;
        const bool xsetbv_bad = (probes.Flags & (HV_DETECTION_PROBE_FLAG_XSETBV_OSXSAVE_CLEAR_GP | HV_DETECTION_PROBE_FLAG_XSETBV_OSXSAVE_CLEAR_OK)) != 0 || !xsetbv_ud;
        sink.add_detection("phantom", "xsetbv.osxsave_clear_exception", xsetbv_bad, xsetbv_ud ? "ud" : "not_ud", "exception=" + hex64(probes.XsetbvExceptionCode));

        const bool vmx_msr_contradiction = (probes.Flags & HV_DETECTION_PROBE_FLAG_VMX_BASIC_MSR_CONTRADICTION) != 0;
        const bool vmx_msr_gp = (probes.Flags & HV_DETECTION_PROBE_FLAG_VMX_BASIC_MSR_GP) != 0;
        const bool vmx_msr_read_ok = (probes.Flags & HV_DETECTION_PROBE_FLAG_VMX_BASIC_MSR_READ_OK) != 0;
        sink.add_detection("phantom",
                           "cpuid_msr.vmx_basic_consistency",
                           vmx_msr_contradiction,
                           vmx_msr_contradiction ? "contradiction" : (vmx_msr_gp ? "gp" : (vmx_msr_read_ok ? "readable" : "fault")),
                           "value=" + hex64(probes.VmxBasicMsrValue));
    }
    else
    {
        sink.add_skipped("phantom", "detection_probe_ioctl", "IOCTL_HV_RUN_DETECTION_PROBES unavailable; expected in debug/test driver builds only");
    }

    if (options.PhantomHookLab)
        run_phantom_hook_lab(device, options, sink);

    CloseHandle(device);
}
}
