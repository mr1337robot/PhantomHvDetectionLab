#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "user_probes.h"

#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <sstream>
#include <vector>

namespace phdl
{
namespace
{
struct CpuidRegs
{
    int Eax;
    int Ebx;
    int Ecx;
    int Edx;
};

CpuidRegs cpuid(std::uint32_t leaf, std::uint32_t subleaf = 0)
{
    int regs[4] = {};
    __cpuidex(regs, static_cast<int>(leaf), static_cast<int>(subleaf));
    return {regs[0], regs[1], regs[2], regs[3]};
}

std::string vendor_from_cpuid(const CpuidRegs &regs)
{
    char vendor[13] = {};
    std::memcpy(vendor + 0, &regs.Ebx, sizeof(std::uint32_t));
    std::memcpy(vendor + 4, &regs.Edx, sizeof(std::uint32_t));
    std::memcpy(vendor + 8, &regs.Ecx, sizeof(std::uint32_t));
    return vendor;
}

std::string hv_vendor_from_cpuid(const CpuidRegs &regs)
{
    char vendor[13] = {};
    std::memcpy(vendor + 0, &regs.Ebx, sizeof(std::uint32_t));
    std::memcpy(vendor + 4, &regs.Ecx, sizeof(std::uint32_t));
    std::memcpy(vendor + 8, &regs.Edx, sizeof(std::uint32_t));
    return vendor;
}

int capture_exception_code(PEXCEPTION_POINTERS exception, std::uint32_t *exception_code)
{
    if (exception && exception->ExceptionRecord && exception_code)
        *exception_code = static_cast<std::uint32_t>(exception->ExceptionRecord->ExceptionCode);
    return EXCEPTION_EXECUTE_HANDLER;
}

bool try_xgetbv(std::uint32_t index, std::uint64_t *value, std::uint32_t *exception_code)
{
    // Faulting probes must stay inside SEH so detector runs remain comparable
    // even when the expected answer is an exception.
    __try
    {
        *value = _xgetbv(index);
        return true;
    }
    __except (capture_exception_code(GetExceptionInformation(), exception_code))
    {
        return false;
    }
}

bool try_rdmsr(std::uint32_t msr, std::uint64_t *value, std::uint32_t *exception_code)
{
    __try
    {
        *value = __readmsr(msr);
        return true;
    }
    __except (capture_exception_code(GetExceptionInformation(), exception_code))
    {
        return false;
    }
}

bool try_rdpmc(std::uint32_t counter, std::uint64_t *value, std::uint32_t *exception_code)
{
    __try
    {
        *value = __readpmc(counter);
        return true;
    }
    __except (capture_exception_code(GetExceptionInformation(), exception_code))
    {
        return false;
    }
}

std::uint64_t rdtsc_serialized_begin()
{
    int regs[4] = {};
    __cpuid(regs, 0);
    return __rdtsc();
}

std::uint64_t rdtsc_serialized_end()
{
    unsigned int aux = 0;
    const std::uint64_t value = __rdtscp(&aux);
    int regs[4] = {};
    __cpuid(regs, 0);
    return value;
}

template <typename Fn>
Stats collect_timing(const Options &options, Fn fn)
{
    /*
     * Warmup is intentionally separate from recorded samples. It absorbs first
     * touch, branch predictor, and power-management noise before percentile
     * timing rows are emitted.
     */
    for (std::uint32_t i = 0; i < options.Warmup; ++i)
        fn();

    std::vector<std::uint64_t> samples;
    samples.reserve(options.Samples);
    for (std::uint32_t i = 0; i < options.Samples; ++i)
    {
        const std::uint64_t start = rdtsc_serialized_begin();
        fn();
        const std::uint64_t end = rdtsc_serialized_end();
        samples.push_back(end - start);
    }
    return compute_stats(std::move(samples));
}

void run_cpuid_tests(const Options &, ResultSink &sink)
{
    /*
     * CPUID probes focus on surface consistency. A hidden virtualization bit is
     * only convincing if related feature leaves and capability rows disappear
     * with it.
     */
    const CpuidRegs leaf0 = cpuid(0);
    const CpuidRegs leaf1 = cpuid(1);
    const CpuidRegs leaf_ext = cpuid(0x80000000u);
    const CpuidRegs leaf_ext_features = cpuid(0x80000001u);
    const CpuidRegs leaf_svm = cpuid(0x8000000Au);
    const CpuidRegs hv_leaf = cpuid(0x40000000u);

    const bool hypervisor_present = (static_cast<std::uint32_t>(leaf1.Ecx) & (1u << 31)) != 0;
    const bool vmx_present = (static_cast<std::uint32_t>(leaf1.Ecx) & (1u << 5)) != 0;
    const bool smx_present = (static_cast<std::uint32_t>(leaf1.Ecx) & (1u << 6)) != 0;
    const bool extended_features_present = static_cast<std::uint32_t>(leaf_ext.Eax) >= 0x80000001u;
    const bool svm_present = extended_features_present &&
                             (static_cast<std::uint32_t>(leaf_ext_features.Ecx) & (1u << 2)) != 0;
    const bool svm_leaf_present = static_cast<std::uint32_t>(leaf_ext.Eax) >= 0x8000000Au;
    const bool svm_np_present = svm_leaf_present &&
                                (static_cast<std::uint32_t>(leaf_svm.Edx) & (1u << 0)) != 0;

    sink.add_value("safe", "cpuid.vendor", vendor_from_cpuid(leaf0));
    sink.add_value("safe", "cpuid.max_standard_leaf", hex64(static_cast<std::uint32_t>(leaf0.Eax)));
    sink.add_value("safe", "cpuid.max_extended_leaf", hex64(static_cast<std::uint32_t>(leaf_ext.Eax)));
    sink.add_value("safe", "cpuid.vmx_exposed", bool_text(vmx_present), "CPUID.1:ECX[5]");
    sink.add_value("safe", "cpuid.smx_exposed", bool_text(smx_present), "CPUID.1:ECX[6]");
    sink.add_value("safe", "cpuid.svm_exposed", bool_text(svm_present), "CPUID.80000001:ECX[2]");
    sink.add_value("safe", "cpuid.svm_leaf_present", bool_text(svm_leaf_present), "CPUID.8000000A availability");
    sink.add_value("safe", "cpuid.svm_np_supported", bool_text(svm_np_present), "CPUID.8000000A:EDX[0]");
    sink.add_detection("safe",
                       "cpuid.svm_leaf_without_svm",
                       svm_leaf_present && !svm_present,
                       std::string("svm=") + bool_text(svm_present) + " svm_leaf=" + bool_text(svm_leaf_present),
                       "SVM feature leaf should be hidden when CPUID.80000001:ECX[2] hides SVM");
    sink.add_detection("safe", "cpuid.hypervisor_present", hypervisor_present, bool_text(hypervisor_present), "CPUID.1:ECX[31]");

    const bool hv_leaf_present =
        static_cast<std::uint32_t>(hv_leaf.Eax) >= 0x40000000u &&
        static_cast<std::uint32_t>(hv_leaf.Eax) <= 0x4FFFFFFFu;
    sink.add_detection("safe",
                       "cpuid.hypervisor_leaf_present",
                       hypervisor_present && hv_leaf_present,
                       hv_vendor_from_cpuid(hv_leaf),
                       "CPUID.40000000 vendor/max leaf");

    if (static_cast<std::uint32_t>(leaf0.Eax) >= 0xDu)
    {
        const CpuidRegs d0 = cpuid(0xDu, 0);
        const CpuidRegs d1 = cpuid(0xDu, 1);
        const bool same = d0.Eax == d1.Eax && d0.Ebx == d1.Ebx && d0.Ecx == d1.Ecx && d0.Edx == d1.Edx;
        sink.add_detection("safe", "cpuid.xsave_ecx_suppressed", same, bool_text(same), "CPUID.0D.0 and 0D.1 should not be identical");
    }
    else
    {
        sink.add_skipped("safe", "cpuid.xsave_ecx_suppressed", "CPUID max standard leaf is below 0xD");
    }
}

void run_xgetbv_tests(const Options &options, ResultSink &sink)
{
    /*
     * XGETBV is both a feature probe and an exception probe. Invalid-index
     * testing is opt-in because deliberate exceptions can be noisy under some
     * debuggers and endpoint tools.
     */
    const CpuidRegs leaf1 = cpuid(1);
    const bool osxsave = (static_cast<std::uint32_t>(leaf1.Ecx) & (1u << 27)) != 0;
    if (!osxsave)
    {
        sink.add_skipped("safe", "xgetbv.xcr0", "OSXSAVE is not exposed");
        sink.add_skipped("safe", "xgetbv.invalid_index_faults", "OSXSAVE is not exposed");
        return;
    }

    std::uint64_t value = 0;
    std::uint32_t exception = 0;
    if (try_xgetbv(0, &value, &exception))
        sink.add_value("safe", "xgetbv.xcr0", hex64(value));
    else
        sink.add_error("safe", "xgetbv.xcr0", "XGETBV(0) faulted with " + hex64(exception));

    if (!options.IncludeFaultProbes)
    {
        sink.add_skipped("safe", "xgetbv.invalid_index_faults", "Use --include-fault-probes to run deliberate exception probes");
        return;
    }

    value = 0;
    exception = 0;
    const bool ok = try_xgetbv(0x80000000u, &value, &exception);
    sink.add_detection("safe",
                       "xgetbv.invalid_index_faults",
                       ok,
                       ok ? hex64(value) : ("fault " + hex64(exception)),
                       "Invalid XGETBV index should fault");
}

void run_timing_tests(const Options &options, ResultSink &sink)
{
    /*
     * Timing rows are detector inputs, not verdicts by themselves. The useful
     * signal is shape: CPUID latency, delay-loop scaling, and first/second
     * RDTSC behavior compared across native, loaded, and hook-lab runs.
     */
    volatile std::uint64_t sink_value = 0;

    sink.add_timing("safe", "timing.nop", collect_timing(options, [&]() {
                        _mm_lfence();
                        sink_value++;
                        _mm_lfence();
                    }));

    sink.add_timing("safe", "timing.cpuid_leaf0", collect_timing(options, [&]() {
                        int regs[4] = {};
                        __cpuid(regs, 0);
                        sink_value += static_cast<std::uint32_t>(regs[0]);
                    }));

    const CpuidRegs leaf1 = cpuid(1);
    if ((static_cast<std::uint32_t>(leaf1.Ecx) & (1u << 27)) != 0)
    {
        sink.add_timing("safe", "timing.xgetbv_xcr0", collect_timing(options, [&]() {
                            sink_value += _xgetbv(0);
                        }));
    }
    else
    {
        sink.add_skipped("safe", "timing.xgetbv_xcr0", "OSXSAVE is not exposed");
    }

    sink.add_timing("safe", "storm.cpuid_leaf0_x1000", collect_timing(options, [&]() {
                        int regs[4] = {};
                        for (std::uint32_t i = 0; i < 1000; ++i)
                            __cpuid(regs, 0);
                        sink_value += static_cast<std::uint32_t>(regs[0]);
                    }), "Total cycles for 1000 serialized CPUID instructions");

    const auto collect_cpuid_delay = [&](const std::string &name, std::uint32_t delay_iterations, bool first_read) {
        /*
         * Insert guest work after CPUID and verify elapsed TSC grows with that
         * work. Compensation that simply returns entry+constant tends to
         * flatten these rows.
         */
        for (std::uint32_t i = 0; i < options.Warmup; ++i)
        {
            int regs[4] = {};
            const std::uint64_t start = rdtsc_serialized_begin();
            __cpuid(regs, 0);
            for (std::uint32_t j = 0; j < delay_iterations; ++j)
            {
                _mm_pause();
                sink_value += j & 1u;
            }
            _mm_lfence();
            sink_value += first_read ? (__rdtsc() - start) : (rdtsc_serialized_end() - start);
        }

        std::vector<std::uint64_t> samples;
        samples.reserve(options.Samples);
        for (std::uint32_t i = 0; i < options.Samples; ++i)
        {
            int regs[4] = {};
            const std::uint64_t start = rdtsc_serialized_begin();
            __cpuid(regs, 0);
            for (std::uint32_t j = 0; j < delay_iterations; ++j)
            {
                _mm_pause();
                sink_value += j & 1u;
            }
            _mm_lfence();
            samples.push_back(first_read ? (__rdtsc() - start) : (rdtsc_serialized_end() - start));
        }

        const Stats stats = compute_stats(std::move(samples));
        sink.add_timing("safe", name, stats, first_read ? "Cycles to first post-CPUID RDTSC" : "Cycles to serialized post-delay RDTSC");
        return stats;
    };

    const Stats delay0 = collect_cpuid_delay("timing.cpuid_delay_rdtsc_0", 0, false);
    const Stats delay256 = collect_cpuid_delay("timing.cpuid_delay_rdtsc_256", 256, false);
    const Stats delay4096 = collect_cpuid_delay("timing.cpuid_delay_rdtsc_4096", 4096, false);
    const bool flattened = delay4096.P50 <= delay0.P50 + 128.0 || delay4096.P50 <= delay256.P50 + 64.0;
    std::ostringstream scaling;
    scaling << "p50_0=" << delay0.P50 << " p50_256=" << delay256.P50 << " p50_4096=" << delay4096.P50;
    sink.add_detection("safe", "timing.cpuid_delay_rdtsc_scaling", flattened, scaling.str(), "Elapsed cycles should grow when guest work is inserted");

    const Stats single0 = collect_cpuid_delay("timing.cpuid_single_rdtsc_0", 0, true);
    const Stats single256 = collect_cpuid_delay("timing.cpuid_single_rdtsc_256", 256, true);
    const Stats single4096 = collect_cpuid_delay("timing.cpuid_single_rdtsc_4096", 4096, true);
    const bool single_flattened = single4096.P50 < single0.P50 + 1024.0 ||
                                  (single0.P50 > 0.0 && (single4096.P50 / single0.P50) < 8.0);
    std::ostringstream single_scaling;
    single_scaling << "p50_0=" << single0.P50 << " p50_256=" << single256.P50 << " p50_4096=" << single4096.P50;
    sink.add_detection("safe", "timing.cpuid_single_rdtsc_scaling", single_flattened, single_scaling.str(), "First post-CPUID RDTSC should scale with inserted work");

    std::vector<std::uint64_t> first_delta_samples;
    std::vector<std::uint64_t> second_delta_samples;
    first_delta_samples.reserve(options.Samples);
    second_delta_samples.reserve(options.Samples);
    for (std::uint32_t i = 0; i < options.Samples; ++i)
    {
        /*
         * The double-read probe catches synthetic first-read compensation. If
         * the first RDTSC is massaged but the second is native again, the jump
         * between them can become larger than normal serialized noise.
         */
        int regs[4] = {};
        const std::uint64_t start = rdtsc_serialized_begin();
        __cpuid(regs, 0);
        for (std::uint32_t j = 0; j < 4096; ++j)
            _mm_pause();
        _mm_lfence();
        const std::uint64_t first = __rdtsc();
        const std::uint64_t second = rdtsc_serialized_end();
        first_delta_samples.push_back(first - start);
        second_delta_samples.push_back(second - first);
    }
    const Stats first_delta = compute_stats(std::move(first_delta_samples));
    const Stats double_jump = compute_stats(std::move(second_delta_samples));
    sink.add_timing("safe", "timing.cpuid_double_rdtsc_first_delta_4096", first_delta, "Cycles from serialized CPUID start to first post-delay RDTSC");
    sink.add_timing("safe", "timing.cpuid_double_rdtsc_second_delta_4096", double_jump, "Cycles between first and second post-delay RDTSC reads");
    sink.add_timing("safe", "timing.cpuid_double_rdtsc_jump_4096", double_jump, "Jump between first and second post-delay RDTSC reads");
    const double jump_threshold = std::max(1000.0, delay0.P50 * 3.0);
    sink.add_detection("safe",
                       "timing.cpuid_double_rdtsc_jump",
                       double_jump.P50 > jump_threshold,
                       "jump_p50=" + std::to_string(double_jump.P50) + " threshold=" + std::to_string(jump_threshold),
                       "Large first-to-second RDTSC jump can indicate synthetic first-read compensation");

    (void)sink_value;
}

void run_cross_core_tsc(const Options &, ResultSink &sink)
{
    /*
     * Cross-core skew is a coarse sanity check for per-core TSC offset mistakes.
     * It is expected to vary with scheduling and hardware, so it is reported as
     * timing evidence rather than an automatic detection.
     */
    const DWORD cpu_count = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    if (cpu_count < 2)
    {
        sink.add_skipped("safe", "tsc.cross_core_skew", "Need at least two logical processors");
        return;
    }

    const DWORD_PTR original_affinity = SetThreadAffinityMask(GetCurrentThread(), 1);
    if (original_affinity == 0)
    {
        sink.add_error("safe", "tsc.cross_core_skew", "SetThreadAffinityMask failed");
        return;
    }

    _mm_lfence();
    const std::uint64_t base = __rdtsc();
    _mm_lfence();

    std::vector<std::uint64_t> deltas;
    for (DWORD cpu = 0; cpu < std::min<DWORD>(cpu_count, sizeof(DWORD_PTR) * 8); ++cpu)
    {
        const DWORD_PTR mask = static_cast<DWORD_PTR>(1) << cpu;
        if (SetThreadAffinityMask(GetCurrentThread(), mask) == 0)
            continue;
        _mm_lfence();
        const std::uint64_t now = __rdtsc();
        _mm_lfence();
        deltas.push_back(now > base ? now - base : base - now);
    }

    SetThreadAffinityMask(GetCurrentThread(), original_affinity);
    sink.add_timing("safe", "tsc.cross_core_skew", compute_stats(std::move(deltas)), "Absolute TSC deltas while rotating thread affinity");
}

void run_privileged_tests(const Options &options, ResultSink &sink)
{
    /*
     * These probes are "privileged" because normal Windows user-mode should
     * fault. Successful RDMSR/RDPMC can indicate unusual OS policy, a debugger,
     * or a hypervisor exposing something it should not.
     */
    if (!options.IncludePrivileged)
    {
        sink.add_skipped("privileged", "rdmsr.ia32_vmx_basic", "Use --include-privileged or --kernel-probe for privileged probes");
        sink.add_skipped("privileged", "rdpmc.fixed0", "Use --include-privileged or --kernel-probe for privileged probes");
        return;
    }

    std::uint64_t value = 0;
    std::uint32_t exception = 0;
    const bool vmx_msr_ok = try_rdmsr(0x480, &value, &exception);
    sink.add_detection("privileged", "rdmsr.ia32_vmx_basic", vmx_msr_ok, vmx_msr_ok ? hex64(value) : ("fault " + hex64(exception)), "User-mode RDMSR should fault on Windows");

    value = 0;
    exception = 0;
    const bool rdpmc_ok = try_rdpmc(0, &value, &exception);
    sink.add_detection("privileged", "rdpmc.counter0", rdpmc_ok, rdpmc_ok ? hex64(value) : ("fault " + hex64(exception)), "User-mode RDPMC depends on CR4.PCE policy");
}

void add_destructive_stubs(const Options &, ResultSink &sink)
{
    /*
     * The suite names destructive classes so future work has obvious extension
     * points, but keeps them absent unless a separate isolated lab driver is
     * built specifically for mutation tests.
     */
    sink.add_skipped("destructive", "idt_mutation", "Destructive probes require an isolated kernel lab driver and explicit opt-in");
    sink.add_skipped("destructive", "page_table_mutation", "Destructive probes are intentionally absent from the safe harness");
}
}

void register_user_probes(ProbeRegistry &registry)
{
    // Stable registration order keeps console counts and CSV/JSON diffs calm
    // while still allowing modules to grow independently.
    registry.add("cpuid", "safe", run_cpuid_tests);
    registry.add("xgetbv", "safe", run_xgetbv_tests);
    registry.add("timing", "safe", run_timing_tests);
    registry.add("cross-core-tsc", "safe", run_cross_core_tsc);
    registry.add("privileged-user", "privileged", run_privileged_tests);
    registry.add("destructive-stubs", "destructive", add_destructive_stubs);
}
}
