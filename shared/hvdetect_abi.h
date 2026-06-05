#pragma once

/*
 * PhantomHvDetectionLab probe-driver ABI.
 *
 * This header is consumed by both a Windows user-mode application and a WDM
 * kernel driver. Keep it freestanding: fixed-width integer types only, no STL,
 * no NT structs, no HANDLEs, and no compiler-specific packing surprises.
 */

#ifdef __cplusplus
#include <cstdint>
typedef std::uint8_t  HVDETECT_UINT8;
typedef std::uint16_t HVDETECT_UINT16;
typedef std::uint32_t HVDETECT_UINT32;
typedef std::uint64_t HVDETECT_UINT64;
#else
#if defined(HVDETECT_KERNEL_MODE)
typedef unsigned char      HVDETECT_UINT8;
typedef unsigned short     HVDETECT_UINT16;
typedef unsigned long      HVDETECT_UINT32;
typedef unsigned long long HVDETECT_UINT64;
#else
#include <stdint.h>
typedef uint8_t  HVDETECT_UINT8;
typedef uint16_t HVDETECT_UINT16;
typedef uint32_t HVDETECT_UINT32;
typedef uint64_t HVDETECT_UINT64;
#endif
#endif

#ifndef CTL_CODE
#define HVDETECT_CTL_CODE(_device_type_, _function_, _method_, _access_) \
    (((_device_type_) << 16) | ((_access_) << 14) | ((_function_) << 2) | (_method_))
#define HVDETECT_FILE_DEVICE_UNKNOWN 0x00000022u
#define HVDETECT_METHOD_BUFFERED     0u
#define HVDETECT_FILE_ANY_ACCESS     0u
#else
#define HVDETECT_CTL_CODE CTL_CODE
#define HVDETECT_FILE_DEVICE_UNKNOWN FILE_DEVICE_UNKNOWN
#define HVDETECT_METHOD_BUFFERED     METHOD_BUFFERED
#define HVDETECT_FILE_ANY_ACCESS     FILE_ANY_ACCESS
#endif

#define HVDETECT_ABI_VERSION 1u
#define HVDETECT_DEVICE_NAME L"\\Device\\PhantomHvDetectionLabProbe"
#define HVDETECT_DOS_DEVICE_NAME L"\\DosDevices\\PhantomHvDetectionLabProbe"
#define HVDETECT_WIN32_DEVICE_NAME L"\\\\.\\PhantomHvDetectionLabProbe"
#define HVDETECT_SERVICE_NAME L"PhantomHvDetectionLabProbe"

#define HVDETECT_IOCTL_BASE 0x900u
#define IOCTL_HVDETECT_QUERY_CAPABILITIES \
    HVDETECT_CTL_CODE(HVDETECT_FILE_DEVICE_UNKNOWN, HVDETECT_IOCTL_BASE + 1u, HVDETECT_METHOD_BUFFERED, HVDETECT_FILE_ANY_ACCESS)
#define IOCTL_HVDETECT_RUN_PROBES \
    HVDETECT_CTL_CODE(HVDETECT_FILE_DEVICE_UNKNOWN, HVDETECT_IOCTL_BASE + 2u, HVDETECT_METHOD_BUFFERED, HVDETECT_FILE_ANY_ACCESS)
#define IOCTL_HVDETECT_CLEAR_STATE \
    HVDETECT_CTL_CODE(HVDETECT_FILE_DEVICE_UNKNOWN, HVDETECT_IOCTL_BASE + 3u, HVDETECT_METHOD_BUFFERED, HVDETECT_FILE_ANY_ACCESS)

#define HVDETECT_PROBE_CPU_SNAPSHOT       0x00000001u
#define HVDETECT_PROBE_MSR_SNAPSHOT       0x00000002u
#define HVDETECT_PROBE_DESCRIPTOR_TABLES  0x00000004u
#define HVDETECT_PROBE_FAULT_BEHAVIOR     0x00000008u
#define HVDETECT_PROBE_TIMING             0x00000010u
#define HVDETECT_PROBE_DEFAULT_MASK \
    (HVDETECT_PROBE_CPU_SNAPSHOT | HVDETECT_PROBE_MSR_SNAPSHOT | \
     HVDETECT_PROBE_DESCRIPTOR_TABLES | HVDETECT_PROBE_FAULT_BEHAVIOR | \
     HVDETECT_PROBE_TIMING)

#define HVDETECT_REQUEST_FLAG_ALLOW_DESTRUCTIVE 0x00000001u

#define HVDETECT_RESULT_FLAG_RDMSR_VMX_BASIC_OK 0x00000001u
#define HVDETECT_RESULT_FLAG_RDMSR_EFER_OK      0x00000002u
#define HVDETECT_RESULT_FLAG_RDMSR_PAT_OK       0x00000004u
#define HVDETECT_RESULT_FLAG_RDPMC0_OK          0x00000008u

#define HVDETECT_MAX_CPU_RECORDS 256u

typedef struct HVDETECT_IOCTL_HEADER
{
    /* Size + Version are checked by the driver before every command. */
    HVDETECT_UINT32 Size;
    HVDETECT_UINT32 Version;
    /* Command mirrors the IOCTL code for dump/debugger readability. */
    HVDETECT_UINT32 Command;
    /* Request flags are reserved for opt-in behavior such as destructive labs. */
    HVDETECT_UINT32 Flags;
} HVDETECT_IOCTL_HEADER;

typedef struct HVDETECT_CAPABILITIES
{
    HVDETECT_IOCTL_HEADER Header;
    /* Bitmask of HVDETECT_PROBE_* classes this driver build can execute. */
    HVDETECT_UINT32 SupportedProbeMask;
    HVDETECT_UINT32 MaxCpuRecords;
    HVDETECT_UINT32 ActiveProcessorCount;
    HVDETECT_UINT32 Reserved;
} HVDETECT_CAPABILITIES;

typedef struct HVDETECT_PROBE_REQUEST
{
    HVDETECT_IOCTL_HEADER Header;
    /* Caller-requested subset; the result reports the executed subset. */
    HVDETECT_UINT32 ProbeMask;
    HVDETECT_UINT32 MaxRecords;
    /* Fault-guarded targets used to test RDMSR/RDPMC behavior. */
    HVDETECT_UINT32 TargetMsr;
    HVDETECT_UINT32 TargetPmc;
} HVDETECT_PROBE_REQUEST;

typedef struct HVDETECT_CPU_RECORD
{
    /* RecordSize supports forward-compatible readers if this struct grows. */
    HVDETECT_UINT32 RecordSize;
    HVDETECT_UINT32 ProcessorIndex;
    HVDETECT_UINT32 ProcessorGroup;
    HVDETECT_UINT32 ProcessorNumber;
    HVDETECT_UINT64 Tsc;
    HVDETECT_UINT64 Cr0;
    HVDETECT_UINT64 Cr2;
    HVDETECT_UINT64 Cr3;
    HVDETECT_UINT64 Cr4;
    HVDETECT_UINT64 Xcr0;
    HVDETECT_UINT64 Efer;
    HVDETECT_UINT64 Pat;
    HVDETECT_UINT64 Debugctl;
    HVDETECT_UINT64 TscAux;
    HVDETECT_UINT64 VmxBasic;
    HVDETECT_UINT64 SvmVmCr;
    HVDETECT_UINT64 GdtrBase;
    HVDETECT_UINT16 GdtrLimit;
    HVDETECT_UINT16 Reserved0;
    HVDETECT_UINT64 IdtrBase;
    HVDETECT_UINT16 IdtrLimit;
    HVDETECT_UINT16 LdtrSelector;
    HVDETECT_UINT16 TrSelector;
    HVDETECT_UINT16 Reserved1;
    HVDETECT_UINT64 RdmsrValue;
    HVDETECT_UINT64 RdpmcValue;
    HVDETECT_UINT64 KernelCpuidCycles;
    /* ExceptionCode* is zero on success or the captured SEH code on fault. */
    HVDETECT_UINT32 ExceptionCodeRdmsr;
    HVDETECT_UINT32 ExceptionCodeRdpmc;
    HVDETECT_UINT32 ResultFlags;
    HVDETECT_UINT32 Reserved2;
} HVDETECT_CPU_RECORD;

typedef struct HVDETECT_PROBE_RESULT
{
    HVDETECT_IOCTL_HEADER Header;
    HVDETECT_UINT32 ProbeMaskExecuted;
    HVDETECT_UINT32 RecordCount;
    HVDETECT_UINT32 DroppedRecordCount;
    HVDETECT_UINT32 Reserved;
    HVDETECT_CPU_RECORD Records[HVDETECT_MAX_CPU_RECORDS];
} HVDETECT_PROBE_RESULT;
