#pragma once

#include "scap/ScapTypes.h"

#include <string>
#include <vector>

namespace scap {

struct LimitRule {
    std::string key;
    int id = 0;
    double minimum = 0.0;
    double maximum = 0.0;
    std::string description;
    std::vector<double> numbers;
    std::string rawLine;
};

struct ErrorMessage {
    std::string code;
    int numericCode = 0;
    std::string packageName;
    int packageCode = 0;
    std::string text;
    std::string rawLine;
};

struct ErrorPackage {
    std::string name;
    int packageCode = 0;
    int declaredErrorCount = 0;
    std::vector<ErrorMessage> errors;
};

struct OctocnfConfig {
    int standardInputUnit = 0;
    int standardOutputUnit = 0;
    std::vector<int> availableLogicalUnits;
    std::string traceMode;
    std::string errorTraceFile;
    std::string warningTraceFile;
    std::string errorsConfigPath;
    std::string limitsConfigPath;
};

struct ScapConfig {
    std::string checksum;
    std::string productFamily;
    std::string productVersion;
    std::vector<LimitRule> limits;
    std::vector<ErrorMessage> errors;
    std::vector<ErrorPackage> errorPackages;
    OctocnfConfig octocnf;
};

class ConfigParser {
public:
    struct ParseResult {
        ScapConfig config;
        std::vector<Diagnostic> diagnostics;
        bool ok = false;
    };

    ParseResult parseDirectory(const std::string &configDirectory) const;
    std::vector<LimitRule> parseLimitsText(const std::string &text) const;
    std::vector<ErrorMessage> parseErrorsText(const std::string &text) const;
    OctocnfConfig parseOctocnfText(const std::string &text) const;
    ScapConfig parseConfigTexts(const std::string &limitsText, const std::string &errorsText) const;
};

} // namespace scap
