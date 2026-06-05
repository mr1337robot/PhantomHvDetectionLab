#pragma once

/*
 * User-mode mirror of Phantom's public IOCTL ABI.
 *
 * Phantom's authoritative definitions live in include/hv_types.h, but that
 * header also carries kernel-only types. PhantomHvDetectionLab keeps this
 * narrow mirror in one shared location so user modules do not redefine structs
 * locally.
 */

#include <cstdint>

#ifndef CTL_CODE
#include <winioctl.h>
#endif

constexpr std::uint32_t PHANTOM_IOCTL_VERSION = 1;
constexpr std::uint32_t PHANTOM_IOCTL_BASE = 0x800;

/*
 * This mirror intentionally includes only the Phantom IOCTLs consumed by the
 * lab. Adding a new command here should mean a user-mode detector actually
 * needs it; keep production-only driver internals out of this file.
 */
constexpr std::uint32_t IOCTL_HV_QUERY_STATUS =
    CTL_CODE(FILE_DEVICE_UNKNOWN, PHANTOM_IOCTL_BASE + 1, METHOD_BUFFERED, FILE_ANY_ACCESS);
constexpr std::uint32_t IOCTL_HV_QUERY_VCPU_STATE =
    CTL_CODE(FILE_DEVICE_UNKNOWN, PHANTOM_IOCTL_BASE + 2, METHOD_BUFFERED, FILE_ANY_ACCESS);
constexpr std::uint32_t IOCTL_HV_INJECT_TEST_FAULT =
    CTL_CODE(FILE_DEVICE_UNKNOWN, PHANTOM_IOCTL_BASE + 5, METHOD_BUFFERED, FILE_ANY_ACCESS);
constexpr std::uint32_t IOCTL_HV_QUERY_EPT_TOPOLOGY =
    CTL_CODE(FILE_DEVICE_UNKNOWN, PHANTOM_IOCTL_BASE + 6, METHOD_BUFFERED, FILE_ANY_ACCESS);
constexpr std::uint32_t IOCTL_HV_HOOK_INSTALL =
    CTL_CODE(FILE_DEVICE_UNKNOWN, PHANTOM_IOCTL_BASE + 8, METHOD_BUFFERED, FILE_ANY_ACCESS);
constexpr std::uint32_t IOCTL_HV_HOOK_UNINSTALL =
    CTL_CODE(FILE_DEVICE_UNKNOWN, PHANTOM_IOCTL_BASE + 9, METHOD_BUFFERED, FILE_ANY_ACCESS);
constexpr std::uint32_t IOCTL_HV_QUERY_MEMORY_STATS =
    CTL_CODE(FILE_DEVICE_UNKNOWN, PHANTOM_IOCTL_BASE + 14, METHOD_BUFFERED, FILE_ANY_ACCESS);
constexpr std::uint32_t IOCTL_HV_RUN_DETECTION_PROBES =
    CTL_CODE(FILE_DEVICE_UNKNOWN, PHANTOM_IOCTL_BASE + 15, METHOD_BUFFERED, FILE_ANY_ACCESS);

constexpr std::uint32_t HV_DETECTION_PROBE_FLAG_CR4_VMXE_CONTRADICTION = 0x00000008u;
constexpr std::uint32_t HV_DETECTION_PROBE_FLAG_XSETBV_OSXSAVE_CLEAR_UD = 0x00000010u;
constexpr std::uint32_t HV_DETECTION_PROBE_FLAG_XSETBV_OSXSAVE_CLEAR_GP = 0x00000020u;
constexpr std::uint32_t HV_DETECTION_PROBE_FLAG_XSETBV_OSXSAVE_CLEAR_OK = 0x00000040u;
constexpr std::uint32_t HV_DETECTION_PROBE_FLAG_VMX_BASIC_MSR_READ_OK = 0x00000080u;
constexpr std::uint32_t HV_DETECTION_PROBE_FLAG_VMX_BASIC_MSR_GP = 0x00000100u;
constexpr std::uint32_t HV_DETECTION_PROBE_FLAG_VMX_BASIC_MSR_CONTRADICTION = 0x00000200u;
constexpr std::uint32_t HV_STAGE2_HOOK_MAX_PATCH_SIZE = 32;
constexpr std::uint32_t HV_HOOK_INSTALL_FLAG_ALLOW_EXECUTE_MODE_FALLBACK = 0x00000001u;
constexpr std::uint32_t HvStage2BackendNone = 0;
constexpr std::uint32_t HvStage2BackendIntelEpt = 1;
constexpr std::uint32_t HvStage2BackendAmdNptStub = 2;
constexpr std::uint32_t HvStage2BackendAmdNpt = 3;
constexpr std::uint32_t HvFaultStage2IntelFlush = 11;
constexpr std::uint32_t HvFaultVmcsWrite = 13;
constexpr std::uint32_t HvUserHookTargetPrivateTestPage = 1;
constexpr std::uint32_t HvHookExecuteBoth = 0;

struct HV_IOCTL_HEADER
{
    // Matches Phantom's kernel ABI header. Do not reorder without changing the
    // authoritative definition in include/hv_types.h at the same time.
    std::uint32_t Size;
    std::uint32_t Version;
    std::uint32_t Flags;
    std::uint32_t Reserved;
};

struct HV_STATUS_INFO
{
    HV_IOCTL_HEADER Header;
    std::uint32_t CpuCount;
    std::uint32_t LaunchedCount;
    std::uint32_t FailedCount;
    std::uint32_t Flags;
};

struct HV_MEMORY_STATS
{
    std::int64_t ActiveAllocations;
    std::int64_t ActiveBytes;
    std::int64_t PeakAllocations;
    std::int64_t PeakBytes;
    std::int64_t FailedAllocations;
    std::int64_t PrivateHeapPagesUsed;
    std::int64_t PrivateHeapPeakPagesUsed;
    std::int64_t PrivateHeapTotalPages;
    std::int64_t PrivateHeapSlabCount;
    std::int64_t PrivateHeapFallbackAllocations;
};

struct HV_MEMORY_STATS_INFO
{
    HV_IOCTL_HEADER Header;
    std::uint32_t Flags;
    std::uint32_t Reserved;
    HV_MEMORY_STATS Stats;
};

struct HV_DETECTION_PROBES_INFO
{
    HV_IOCTL_HEADER Header;
    // Flags encode consistency results; scalar fields preserve raw evidence for
    // rows and JSON artifacts.
    std::uint32_t Flags;
    std::uint32_t Reserved;
    std::uint64_t Cr4Before;
    std::uint64_t Cr4AfterVmxeWrite;
    std::uint32_t XsetbvExceptionCode;
    std::uint32_t VmxBasicMsrExceptionCode;
    std::uint64_t VmxBasicMsrValue;
};

struct HV_EPT_TOPOLOGY_QUERY
{
    HV_IOCTL_HEADER Header;
    std::uint32_t VcpuId;
    std::uint32_t Reserved;
};

struct HV_EPT_TOPOLOGY_INFO
{
    HV_IOCTL_HEADER Header;
    std::uint32_t VcpuId;
    std::uint32_t DynamicSplitCount;
    std::uint32_t SharedPdCount;
    std::uint32_t PrivatePdCount;
    std::uint32_t SharedPml1SplitCount;
    std::uint32_t Topology;
    std::uint64_t EptPointer;
    std::uint64_t Pml4Pa;
    std::uint64_t Pml3Pa;
    std::uint64_t Pml2Pa;
    // Stage2BackendKind tells the report whether the EPT or NPT counters below
    // are meaningful for this capture.
    std::uint32_t Stage2BackendKind;
    std::uint32_t ActiveHookSlots;
    std::uint32_t ActiveAmdNptStep;
    std::uint32_t Reserved0;
    std::uint64_t Stage2RootPa;
    std::uint64_t Stage2AuxRootPa;
    std::uint32_t NptSharedPml2Count;
    std::uint32_t NptPrivateRootPageCount;
    std::uint32_t NptPrivateCopiedPml2Count;
    std::uint32_t NptDynamicSplitCount;
    std::uint32_t NptActivePrimaryRootCount;
    std::uint32_t NptActiveSecondaryRootCount;
    std::uint32_t NptGlobalPrivateRootPageCount;
    std::uint32_t NptGlobalPrivateCopiedPml2Count;
    std::uint32_t NptGlobalDynamicSplitCount;
    std::uint32_t NptGlobalActiveStepCount;
    std::uint32_t Reserved1;
};

struct HV_FAULT_INJECTION_REQUEST
{
    HV_IOCTL_HEADER Header;
    std::uint32_t FaultPoint;
    std::uint32_t VcpuId;
};

struct HV_HOOK_INSTALL_REQUEST
{
    HV_IOCTL_HEADER Header;
    // The lab currently uses HvUserHookTargetPrivateTestPage so test hooks never
    // patch real application or kernel code.
    std::uint32_t TargetType;
    std::uint32_t PatchOffset;
    std::uint32_t PatchLength;
    std::uint32_t TestPageFill;
    std::uint64_t GuestPhysicalPage;
    std::uint8_t PatchBytes[HV_STAGE2_HOOK_MAX_PATCH_SIZE];
    std::uint32_t ExecuteMode;
    std::uint32_t InstallFlags;
};

struct HV_HOOK_INSTALL_RESULT
{
    HV_IOCTL_HEADER Header;
    std::uint64_t HookId;
    std::uint64_t GuestPhysicalPage;
    std::uint64_t InstallStatus;
    std::uint64_t ActiveHookCount;
    std::uint64_t PendingFreeHookCount;
};

struct HV_HOOK_UNINSTALL_REQUEST
{
    HV_IOCTL_HEADER Header;
    std::uint64_t HookId;
};

struct HV_HOOK_UNINSTALL_RESULT
{
    HV_IOCTL_HEADER Header;
    std::uint64_t HookId;
    std::uint64_t UninstallStatus;
    std::uint64_t ActiveHookCount;
    std::uint64_t PendingFreeHookCount;
};

struct HV_VCPU_STATE_QUERY
{
    HV_IOCTL_HEADER Header;
    std::uint32_t VcpuId;
    std::uint32_t Reserved;
};

struct HV_VCPU_STATE_INFO
{
    HV_IOCTL_HEADER Header;
    std::uint32_t VcpuId;
    std::uint32_t VmxState;
    std::uint32_t ProcessorGroup;
    std::uint32_t ProcessorNumber;
    std::uint64_t TscAux;
    std::uint64_t VmxonPa;
    std::uint64_t VmcsPa;
    std::uint64_t Eptp;
    std::uint64_t TelemetryWriteIndex;
    std::uint64_t TelemetryOverflowCount;
};
