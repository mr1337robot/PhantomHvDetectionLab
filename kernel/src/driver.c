#include <ntddk.h>
#include <intrin.h>

#include "../../shared/hvdetect_abi.h"

#define HVDETECT_POOL_TAG 'tdvH'

/*
 * Descriptor-table instructions do not have C intrinsics in the WDK, so the
 * tiny assembly shim keeps the probe driver portable across compiler versions.
 * The packed layout matches SGDT/SIDT's 10-byte memory operand in long mode.
 */
#pragma pack(push, 1)
typedef struct HVDETECT_DESCRIPTOR
{
    USHORT Limit;
    ULONG64 Base;
} HVDETECT_DESCRIPTOR;
#pragma pack(pop)

extern VOID AsmHvDetectSgdt(HVDETECT_DESCRIPTOR *Descriptor);
extern VOID AsmHvDetectSidt(HVDETECT_DESCRIPTOR *Descriptor);
extern USHORT AsmHvDetectSldt(VOID);
extern USHORT AsmHvDetectStr(VOID);

static NTSTATUS HvDetectCreateClose(PDEVICE_OBJECT DeviceObject, PIRP Irp);
static NTSTATUS HvDetectDeviceControl(PDEVICE_OBJECT DeviceObject, PIRP Irp);
static VOID HvDetectUnload(PDRIVER_OBJECT DriverObject);

static VOID
HvDetectComplete(PIRP Irp, NTSTATUS Status, ULONG_PTR Information)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static BOOLEAN
HvDetectValidateHeader(const HVDETECT_IOCTL_HEADER *Header, ULONG BufferLength, ULONG ExpectedSize)
{
    /*
     * Every public IOCTL begins with the same versioned header. Size equality
     * is intentional: it fails closed when either side silently changes a
     * structure instead of letting old user-mode code reinterpret new fields.
     */
    return Header &&
           BufferLength >= ExpectedSize &&
           Header->Size == ExpectedSize &&
           Header->Version == HVDETECT_ABI_VERSION;
}

static BOOLEAN
HvDetectReadMsr(ULONG Msr, ULONG64 *Value, ULONG *ExceptionCode)
{
    /*
     * Some MSRs are CPU-vendor, feature, or privilege-policy dependent. Guard
     * reads so one unsupported target becomes a result row instead of a system
     * bugcheck.
     */
    __try
    {
        *Value = __readmsr(Msr);
        *ExceptionCode = 0;
        return TRUE;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        *Value = 0;
        *ExceptionCode = GetExceptionCode();
        return FALSE;
    }
}

static BOOLEAN
HvDetectReadPmc(ULONG Counter, ULONG64 *Value, ULONG *ExceptionCode)
{
    /*
     * RDPMC may be blocked by CR4.PCE or by a virtualization policy. Treat the
     * exception vector as evidence; the probe never enables counters itself.
     */
    __try
    {
        *Value = __readpmc(Counter);
        *ExceptionCode = 0;
        return TRUE;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        *Value = 0;
        *ExceptionCode = GetExceptionCode();
        return FALSE;
    }
}

static VOID
HvDetectFillCpuRecord(HVDETECT_CPU_RECORD *Record, ULONG ProcessorIndex, const HVDETECT_PROBE_REQUEST *Request)
{
    PROCESSOR_NUMBER number = {0};
    HVDETECT_DESCRIPTOR gdtr = {0};
    HVDETECT_DESCRIPTOR idtr = {0};
    ULONG exception_code = 0;
    ULONG64 value = 0;

    RtlZeroMemory(Record, sizeof(*Record));
    Record->RecordSize = sizeof(*Record);
    Record->ProcessorIndex = ProcessorIndex;
    KeGetCurrentProcessorNumberEx(&number);
    Record->ProcessorGroup = number.Group;
    Record->ProcessorNumber = number.Number;

    /*
     * These snapshots intentionally record raw architectural state. Detectors
     * compare them against user-mode surfaces and Phantom telemetry to find
     * inconsistent virtualization policy, not to mutate machine state.
     */
    Record->Tsc = __rdtsc();
    Record->Cr0 = __readcr0();
    Record->Cr2 = __readcr2();
    Record->Cr3 = __readcr3();
    Record->Cr4 = __readcr4();
    __try
    {
        Record->Xcr0 = _xgetbv(0);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        Record->Xcr0 = 0;
    }

    if (HvDetectReadMsr(0xC0000080, &Record->Efer, &exception_code))
        Record->ResultFlags |= HVDETECT_RESULT_FLAG_RDMSR_EFER_OK;
    if (HvDetectReadMsr(0x277, &Record->Pat, &exception_code))
        Record->ResultFlags |= HVDETECT_RESULT_FLAG_RDMSR_PAT_OK;
    HvDetectReadMsr(0x1D9, &Record->Debugctl, &exception_code);
    HvDetectReadMsr(0xC0000103, &Record->TscAux, &exception_code);
    if (HvDetectReadMsr(0x480, &Record->VmxBasic, &exception_code))
        Record->ResultFlags |= HVDETECT_RESULT_FLAG_RDMSR_VMX_BASIC_OK;
    HvDetectReadMsr(0xC0010114, &Record->SvmVmCr, &exception_code);

    AsmHvDetectSgdt(&gdtr);
    AsmHvDetectSidt(&idtr);
    Record->GdtrBase = gdtr.Base;
    Record->GdtrLimit = gdtr.Limit;
    Record->IdtrBase = idtr.Base;
    Record->IdtrLimit = idtr.Limit;
    Record->LdtrSelector = AsmHvDetectSldt();
    Record->TrSelector = AsmHvDetectStr();

    if (HvDetectReadMsr(Request->TargetMsr, &value, &exception_code))
        Record->RdmsrValue = value;
    Record->ExceptionCodeRdmsr = exception_code;

    if (HvDetectReadPmc(Request->TargetPmc, &value, &exception_code))
    {
        Record->RdpmcValue = value;
        Record->ResultFlags |= HVDETECT_RESULT_FLAG_RDPMC0_OK;
    }
    Record->ExceptionCodeRdpmc = exception_code;

    {
        int regs[4] = {0};
        ULONG64 start;
        ULONG64 end;
        /*
         * Kernel CPUID timing gives a privileged-side comparison point for the
         * user-mode timing rows. It is not a stealth claim, just another sample
         * surface that can disagree with user-mode behavior.
         */
        __cpuid(regs, 0);
        start = __rdtsc();
        __cpuid(regs, 0);
        end = __rdtsc();
        Record->KernelCpuidCycles = end - start;
    }
}

static NTSTATUS
HvDetectRunProbes(PIRP Irp, ULONG InputLength, ULONG OutputLength)
{
    PVOID buffer = Irp->AssociatedIrp.SystemBuffer;
    HVDETECT_PROBE_REQUEST request;
    HVDETECT_PROBE_RESULT *result = (HVDETECT_PROBE_RESULT *)buffer;
    ULONG processor_count;
    ULONG max_records;
    ULONG record_count = 0;

    if (InputLength < sizeof(HVDETECT_PROBE_REQUEST) ||
        OutputLength < sizeof(HVDETECT_PROBE_RESULT))
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    RtlCopyMemory(&request, buffer, sizeof(request));
    if (!HvDetectValidateHeader(&request.Header, InputLength, sizeof(request)))
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(result, sizeof(*result));
    result->Header.Size = sizeof(*result);
    result->Header.Version = HVDETECT_ABI_VERSION;
    result->Header.Command = IOCTL_HVDETECT_RUN_PROBES;
    result->ProbeMaskExecuted = request.ProbeMask & HVDETECT_PROBE_DEFAULT_MASK;

    processor_count = KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS);
    max_records = request.MaxRecords;
    if (max_records == 0 || max_records > HVDETECT_MAX_CPU_RECORDS)
        max_records = HVDETECT_MAX_CPU_RECORDS;

    for (ULONG i = 0; i < processor_count && record_count < max_records; i++)
    {
        PROCESSOR_NUMBER processor_number;
        GROUP_AFFINITY affinity = {0};
        GROUP_AFFINITY old_affinity = {0};

        if (!NT_SUCCESS(KeGetProcessorNumberFromIndex(i, &processor_number)))
            continue;

        /*
         * Pin the current system thread to each logical processor long enough
         * to take a local snapshot. This avoids cross-core ambiguity in CR3,
         * TSC_AUX, descriptor tables, and TSC timing.
         */
        affinity.Group = processor_number.Group;
        affinity.Mask = ((KAFFINITY)1) << processor_number.Number;
        KeSetSystemGroupAffinityThread(&affinity, &old_affinity);
        HvDetectFillCpuRecord(&result->Records[record_count], i, &request);
        KeRevertToUserGroupAffinityThread(&old_affinity);
        record_count++;
    }

    result->RecordCount = record_count;
    result->DroppedRecordCount = processor_count > record_count ? processor_count - record_count : 0;
    Irp->IoStatus.Information = sizeof(*result);
    return STATUS_SUCCESS;
}

static NTSTATUS
HvDetectQueryCapabilities(PIRP Irp, ULONG OutputLength)
{
    HVDETECT_CAPABILITIES *caps = (HVDETECT_CAPABILITIES *)Irp->AssociatedIrp.SystemBuffer;
    if (OutputLength < sizeof(*caps))
        return STATUS_BUFFER_TOO_SMALL;

    RtlZeroMemory(caps, sizeof(*caps));
    caps->Header.Size = sizeof(*caps);
    caps->Header.Version = HVDETECT_ABI_VERSION;
    caps->Header.Command = IOCTL_HVDETECT_QUERY_CAPABILITIES;
    caps->SupportedProbeMask = HVDETECT_PROBE_DEFAULT_MASK;
    caps->MaxCpuRecords = HVDETECT_MAX_CPU_RECORDS;
    caps->ActiveProcessorCount = KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS);
    /*
     * Capability rows let user-mode size buffers and decide whether a missing
     * probe is unsupported versus a genuine IOCTL failure.
     */
    Irp->IoStatus.Information = sizeof(*caps);
    return STATUS_SUCCESS;
}

static NTSTATUS
HvDetectCreateClose(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    HvDetectComplete(Irp, STATUS_SUCCESS, 0);
    return STATUS_SUCCESS;
}

static NTSTATUS
HvDetectDeviceControl(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION stack;
    ULONG code;
    ULONG input_length;
    ULONG output_length;
    NTSTATUS status;

    UNREFERENCED_PARAMETER(DeviceObject);
    stack = IoGetCurrentIrpStackLocation(Irp);
    code = stack->Parameters.DeviceIoControl.IoControlCode;
    input_length = stack->Parameters.DeviceIoControl.InputBufferLength;
    output_length = stack->Parameters.DeviceIoControl.OutputBufferLength;

    switch (code)
    {
    /*
     * METHOD_BUFFERED keeps this diagnostic ABI simple and easy to inspect in
     * crash dumps: one validated system buffer in, one result buffer out.
     */
    case IOCTL_HVDETECT_QUERY_CAPABILITIES:
        status = HvDetectQueryCapabilities(Irp, output_length);
        break;
    case IOCTL_HVDETECT_RUN_PROBES:
        status = HvDetectRunProbes(Irp, input_length, output_length);
        break;
    case IOCTL_HVDETECT_CLEAR_STATE:
        status = STATUS_SUCCESS;
        Irp->IoStatus.Information = 0;
        break;
    default:
        status = STATUS_INVALID_DEVICE_REQUEST;
        Irp->IoStatus.Information = 0;
        break;
    }

    HvDetectComplete(Irp, status, Irp->IoStatus.Information);
    return status;
}

static VOID
HvDetectUnload(PDRIVER_OBJECT DriverObject)
{
    UNICODE_STRING dos_name;
    RtlInitUnicodeString(&dos_name, HVDETECT_DOS_DEVICE_NAME);
    IoDeleteSymbolicLink(&dos_name);
    if (DriverObject->DeviceObject)
        IoDeleteDevice(DriverObject->DeviceObject);
}

NTSTATUS
DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING device_name;
    UNICODE_STRING dos_name;
    PDEVICE_OBJECT device = NULL;
    NTSTATUS status;

    UNREFERENCED_PARAMETER(RegistryPath);

    RtlInitUnicodeString(&device_name, HVDETECT_DEVICE_NAME);
    /*
     * This companion driver deliberately has its own device namespace. It can
     * evolve privileged diagnostics without making Phantom's production IOCTL
     * surface larger or more dangerous.
     */
    status = IoCreateDevice(DriverObject,
                            0,
                            &device_name,
                            FILE_DEVICE_UNKNOWN,
                            FILE_DEVICE_SECURE_OPEN,
                            FALSE,
                            &device);
    if (!NT_SUCCESS(status))
        return status;

    RtlInitUnicodeString(&dos_name, HVDETECT_DOS_DEVICE_NAME);
    status = IoCreateSymbolicLink(&dos_name, &device_name);
    if (!NT_SUCCESS(status))
    {
        IoDeleteDevice(device);
        return status;
    }

    DriverObject->DriverUnload = HvDetectUnload;
    DriverObject->MajorFunction[IRP_MJ_CREATE] = HvDetectCreateClose;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = HvDetectCreateClose;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = HvDetectDeviceControl;
    return STATUS_SUCCESS;
}
