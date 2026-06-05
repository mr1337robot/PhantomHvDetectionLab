#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace phdl
{
// Timing rows use percentile summaries because detector latency distributions
// are usually noisy and heavy-tailed. P50/P95/P99 are more useful than a single
// mean when comparing native, loaded, and hook-lab captures.
struct Stats
{
    std::uint64_t Count = 0;
    double Min = 0.0;
    double P50 = 0.0;
    double P95 = 0.0;
    double P99 = 0.0;
    double Max = 0.0;
    double Mean = 0.0;
};

// A Result is the stable row model shared by console output, JSON, CSV, and the
// browser report. Keep this intentionally plain so new probes can add evidence
// without forcing schema churn.
struct Result
{
    std::string Category;
    std::string Name;
    std::string Status = "ok";
    std::string Value;
    std::string Detail;
    bool HasDetection = false;
    bool Detected = false;
    bool HasStats = false;
    Stats Timing;
};

// Probe implementations write only through ResultSink. That keeps the probes
// independent of output format and lets the report viewer consume the exact
// same model as the CLI.
class ResultSink
{
public:
    void add_value(const std::string &category, const std::string &name, const std::string &value, const std::string &detail = "");
    void add_detection(const std::string &category, const std::string &name, bool detected, const std::string &value, const std::string &detail = "");
    void add_skipped(const std::string &category, const std::string &name, const std::string &detail);
    void add_error(const std::string &category, const std::string &name, const std::string &detail);
    void add_timing(const std::string &category, const std::string &name, const Stats &stats, const std::string &detail = "");

    const std::vector<Result> &items() const { return results_; }
    std::size_t detection_count() const;

private:
    std::vector<Result> results_;
};

std::string bool_text(bool value);
std::string hex64(std::uint64_t value);
Stats compute_stats(std::vector<std::uint64_t> values);
}
