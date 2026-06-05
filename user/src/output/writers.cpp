#include "writers.h"

#include <fstream>
#include <iomanip>
#include <sstream>

namespace phdl
{
namespace
{
std::string json_escape(const std::string &input)
{
    // Keep JSON emission dependency-free so the detector binary stays tiny and
    // easy to build in WDK/VS environments without package restore.
    std::ostringstream out;
    for (char c : input)
    {
        switch (c)
        {
        case '\\': out << "\\\\"; break;
        case '"': out << "\\\""; break;
        case '\n': out << "\\n"; break;
        case '\r': out << "\\r"; break;
        case '\t': out << "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20)
                out << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<int>(c);
            else
                out << c;
            break;
        }
    }
    return out.str();
}

std::string csv_escape(const std::string &input)
{
    // CSV is meant for quick spreadsheet and diff-tool inspection; quote only
    // when required so hand-read output stays clean.
    if (input.find_first_of(",\"\r\n") == std::string::npos)
        return input;

    std::string out = "\"";
    for (char c : input)
    {
        if (c == '"')
            out += "\"\"";
        else
            out += c;
    }
    out += "\"";
    return out;
}
}

bool write_json(const Options &options, const ResultSink &sink)
{
    /*
     * JSON is the canonical artifact for the browser report. Schema 2 keeps the
     * flat result rows from the original CLI while adding suite metadata and
     * timing/stat fields needed for compare views.
     */
    std::ofstream out(options.JsonPath, std::ios::binary);
    if (!out)
        return false;

    out << "{\n";
    out << "  \"schema\": 2,\n";
    out << "  \"suite\": \"PhantomHvDetectionLab\",\n";
    out << "  \"phase\": \"" << json_escape(options.Phase) << "\",\n";
    out << "  \"samples\": " << options.Samples << ",\n";
    out << "  \"warmup\": " << options.Warmup << ",\n";
    out << "  \"includeFaultProbes\": " << (options.IncludeFaultProbes ? "true" : "false") << ",\n";
    out << "  \"includePrivileged\": " << (options.IncludePrivileged ? "true" : "false") << ",\n";
    out << "  \"queryPhantom\": " << (options.QueryPhantom ? "true" : "false") << ",\n";
    out << "  \"queryKernelProbe\": " << (options.QueryKernelProbe ? "true" : "false") << ",\n";
    out << "  \"failOnDetection\": " << (options.FailOnDetection ? "true" : "false") << ",\n";
    out << "  \"results\": [\n";

    const auto &items = sink.items();
    for (std::size_t i = 0; i < items.size(); ++i)
    {
        const Result &r = items[i];
        out << "    {\n";
        out << "      \"category\": \"" << json_escape(r.Category) << "\",\n";
        out << "      \"name\": \"" << json_escape(r.Name) << "\",\n";
        out << "      \"status\": \"" << json_escape(r.Status) << "\"";
        if (!r.Value.empty())
            out << ",\n      \"value\": \"" << json_escape(r.Value) << "\"";
        if (!r.Detail.empty())
            out << ",\n      \"detail\": \"" << json_escape(r.Detail) << "\"";
        if (r.HasDetection)
            out << ",\n      \"detected\": " << (r.Detected ? "true" : "false");
        if (r.HasStats)
        {
            out << ",\n      \"stats\": {";
            out << "\"count\": " << r.Timing.Count;
            out << ", \"min\": " << r.Timing.Min;
            out << ", \"p50\": " << r.Timing.P50;
            out << ", \"p95\": " << r.Timing.P95;
            out << ", \"p99\": " << r.Timing.P99;
            out << ", \"max\": " << r.Timing.Max;
            out << ", \"mean\": " << std::fixed << std::setprecision(2) << r.Timing.Mean << std::defaultfloat;
            out << "}";
        }
        out << "\n    }" << (i + 1 == items.size() ? "\n" : ",\n");
    }

    out << "  ]\n";
    out << "}\n";
    return true;
}

bool write_csv(const Options &options, const ResultSink &sink)
{
    /*
     * CSV mirrors the JSON rows in a stable column order. Empty stat fields are
     * deliberate, letting timing and non-timing rows live in one file.
     */
    std::ofstream out(options.CsvPath, std::ios::binary);
    if (!out)
        return false;

    out << "phase,category,name,status,detected,value,detail,count,min,p50,p95,p99,max,mean\n";
    for (const Result &r : sink.items())
    {
        out << csv_escape(options.Phase) << ',';
        out << csv_escape(r.Category) << ',';
        out << csv_escape(r.Name) << ',';
        out << csv_escape(r.Status) << ',';
        out << (r.HasDetection ? (r.Detected ? "true" : "false") : "") << ',';
        out << csv_escape(r.Value) << ',';
        out << csv_escape(r.Detail) << ',';
        if (r.HasStats)
        {
            out << r.Timing.Count << ',';
            out << r.Timing.Min << ',';
            out << r.Timing.P50 << ',';
            out << r.Timing.P95 << ',';
            out << r.Timing.P99 << ',';
            out << r.Timing.Max << ',';
            out << std::fixed << std::setprecision(2) << r.Timing.Mean << std::defaultfloat;
        }
        else
        {
            out << ",,,,,,";
        }
        out << "\n";
    }
    return true;
}
}
