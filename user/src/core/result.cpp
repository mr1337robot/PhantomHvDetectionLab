#include "result.h"

#include <algorithm>
#include <iomanip>
#include <numeric>
#include <sstream>

namespace phdl
{
void ResultSink::add_value(const std::string &category, const std::string &name, const std::string &value, const std::string &detail)
{
    results_.push_back(Result{category, name, "ok", value, detail});
}

void ResultSink::add_detection(const std::string &category, const std::string &name, bool detected, const std::string &value, const std::string &detail)
{
    // Detection rows preserve both the boolean verdict and the evidence string.
    // The report viewer can then show flips without hiding the raw context.
    Result result;
    result.Category = category;
    result.Name = name;
    result.Value = value;
    result.Detail = detail;
    result.HasDetection = true;
    result.Detected = detected;
    results_.push_back(result);
}

void ResultSink::add_skipped(const std::string &category, const std::string &name, const std::string &detail)
{
    Result result;
    result.Category = category;
    result.Name = name;
    result.Status = "skipped";
    result.Detail = detail;
    results_.push_back(result);
}

void ResultSink::add_error(const std::string &category, const std::string &name, const std::string &detail)
{
    Result result;
    result.Category = category;
    result.Name = name;
    result.Status = "error";
    result.Detail = detail;
    results_.push_back(result);
}

void ResultSink::add_timing(const std::string &category, const std::string &name, const Stats &stats, const std::string &detail)
{
    Result result;
    result.Category = category;
    result.Name = name;
    result.Detail = detail;
    result.HasStats = true;
    result.Timing = stats;
    results_.push_back(result);
}

std::size_t ResultSink::detection_count() const
{
    return static_cast<std::size_t>(std::count_if(results_.begin(), results_.end(), [](const Result &result) {
        return result.HasDetection && result.Detected;
    }));
}

std::string bool_text(bool value)
{
    return value ? "true" : "false";
}

std::string hex64(std::uint64_t value)
{
    std::ostringstream out;
    out << "0x" << std::hex << std::uppercase << value;
    return out.str();
}

Stats compute_stats(std::vector<std::uint64_t> values)
{
    Stats stats;
    if (values.empty())
        return stats;

    /*
     * Percentiles use the nearest-rank style index over sorted samples. That is
     * simple, deterministic, and good enough for comparing detector runs where
     * the exact interpolation method is less important than stable ordering.
     */
    std::sort(values.begin(), values.end());
    const std::uint64_t sum = std::accumulate(values.begin(), values.end(), std::uint64_t{0});
    const auto percentile = [&](double p) -> double {
        const auto index = static_cast<std::size_t>((values.size() - 1) * p);
        return static_cast<double>(values[index]);
    };

    stats.Count = static_cast<std::uint64_t>(values.size());
    stats.Min = static_cast<double>(values.front());
    stats.P50 = percentile(0.50);
    stats.P95 = percentile(0.95);
    stats.P99 = percentile(0.99);
    stats.Max = static_cast<double>(values.back());
    stats.Mean = static_cast<double>(sum) / static_cast<double>(values.size());
    return stats;
}
}
