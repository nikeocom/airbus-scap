#pragma once

#include <map>
#include <string>
#include <vector>

namespace scap {

enum class CaseType {
    Unknown = 0,
    Takeoff = 1,
    Landing = 2,
};

struct Diagnostic {
    enum class Severity {
        Info,
        Warning,
        Error,
    };

    Severity severity = Severity::Info;
    std::string message;
    std::string source;
    int line = 0;
};

using NumericBlock = std::map<int, double>;
using NumericBlocks = std::map<std::string, NumericBlock>;
using StringFields = std::map<std::string, std::string>;

struct ScapCase {
    std::string id;
    CaseType type = CaseType::Unknown;
    NumericBlocks numericBlocks;
    StringFields stringFields;
};

struct ScapInput {
    std::string interfaceVersion;
    std::string runId;
    std::string takeoffSpecVersion;
    std::string landingSpecVersion;
    std::string outputFile;
    std::string traceFile;
    std::string programFiles;
    std::string dataFiles;
    std::vector<ScapCase> cases;
};

struct ResultSection {
    std::string name;
    std::vector<double> values;
    std::vector<std::string> units;
    std::vector<std::string> descriptions;
};

struct MainResult {
    std::string label;
    double value = 0.0;
    std::string rawValue;
};

struct ScapResult {
    std::string runId;
    CaseType type = CaseType::Unknown;
    std::vector<MainResult> mainResults;
    std::map<std::string, ResultSection> sections;
    std::string rawOutput;
};

constexpr double NotApplicableSentinel = 8.9999998e20;
constexpr double LargeWeightSentinel = 9999999.0;

std::string caseTypeName(CaseType type);
CaseType caseTypeFromCode(int code);
bool isSentinel(double value);

} // namespace scap
