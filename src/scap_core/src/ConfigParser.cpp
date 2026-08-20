#include "scap/ConfigParser.h"

#include "scap/FileIo.h"
#include "scap/Str.h"

#include <filesystem>
#include <regex>

namespace scap {
namespace {

namespace fs = std::filesystem;

std::string readTextFile(const std::string &path, std::vector<Diagnostic> &diagnostics)
{
    bool ok = false;
    const std::string content = io::readFile(path, &ok);
    if (!ok) {
        diagnostics.push_back({Diagnostic::Severity::Warning,
                               "Unable to read config file: " + path,
                               path,
                               0});
        return {};
    }
    return content;
}

std::vector<double> numbersFromLine(const std::string &line)
{
    static const std::regex numberPattern(R"([+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[Ee][+-]?\d+)?)");
    std::vector<double> values;
    for (auto it = std::sregex_iterator(line.begin(), line.end(), numberPattern); it != std::sregex_iterator(); ++it) {
        bool ok = false;
        const double value = str::toDouble(it->str(0), &ok);
        if (ok)
            values.push_back(value);
    }
    return values;
}

std::string commentText(const std::string &line)
{
    const std::size_t marker = line.find('{');
    if (marker == std::string::npos)
        return {};
    return str::trim(line.substr(marker + 1));
}

std::string valueBeforeComment(std::string line)
{
    const std::size_t marker = line.find('{');
    if (marker != std::string::npos)
        line.resize(marker);
    return str::trim(line);
}

std::string firstPathToken(std::string line)
{
    line = valueBeforeComment(line);
    const std::size_t underscore = line.find(" _");
    if (underscore != std::string::npos)
        line.resize(underscore);
    return str::trim(line);
}

void parseProductHeader(const std::vector<std::string> &lines, ScapConfig &config)
{
    config.checksum = str::trim(str::value(lines, 0));
    for (const std::string &raw : str::mid(lines, 1, 3)) {
        const std::string line = str::trim(raw);
        if (str::startsWith(line, "PRODUCT_FAMILY")) {
            config.productFamily = str::trim(str::section(line, 1));
        } else if (str::startsWith(line, "PRODUCT_VERSION")) {
            config.productVersion = str::trim(str::section(line, 1));
        }
    }
}

} // namespace

ConfigParser::ParseResult ConfigParser::parseDirectory(const std::string &configDirectory) const
{
    ParseResult result;
    const fs::path dir(configDirectory);
    result.config = parseConfigTexts(readTextFile((dir / "limits.cnf").string(), result.diagnostics),
                                     readTextFile((dir / "errors.cnf").string(), result.diagnostics));
    fs::path octocnfPath = dir / "octocnf";
    std::error_code ec;
    if (!fs::exists(octocnfPath, ec)) {
        octocnfPath = dir / ".." / "octocnf";
    }
    result.config.octocnf = parseOctocnfText(readTextFile(octocnfPath.string(), result.diagnostics));
    result.ok = !result.config.limits.empty() || !result.config.errors.empty();
    return result;
}

std::vector<LimitRule> ConfigParser::parseLimitsText(const std::string &text) const
{
    std::vector<LimitRule> rules;
    const std::vector<std::string> lines = str::split(text, '\n', false);
    for (const std::string &raw : lines) {
        const std::string line = str::trim(raw);
        if (line.empty() || str::startsWith(line, "{") || str::startsWith(line, "#")) {
            continue;
        }

        if (str::startsWith(line, "PRODUCT_") || str::contains(line, "OCTOPUS")) {
            continue;
        }

        const std::string dataPart = valueBeforeComment(line);
        const std::string key = str::trim(str::section(dataPart, 0, 0));
        const std::vector<double> numbers = numbersFromLine(dataPart);
        if (!key.empty() && numbers.size() >= 3) {
            rules.push_back({
                key,
                static_cast<int>(numbers.at(0)),
                numbers.at(1),
                numbers.at(2),
                commentText(line),
                numbers,
                line,
            });
        }
    }
    return rules;
}

std::vector<ErrorMessage> ConfigParser::parseErrorsText(const std::string &text) const
{
    std::vector<ErrorMessage> messages;
    const std::vector<std::string> lines = str::split(text, '\n', false);
    std::string currentPackageName;
    int currentPackageCode = 0;

    static const std::regex packagePattern(
        R"(^([A-Z0-9]{3,8})\s+(\d+)\s+(\d+)\s+\(PACKAGE CODE / NUMBER OF ERRORS\))");
    static const std::regex errorPattern(
        R"(^([A-Z0-9]{6})\s+(-?\d+)\s+Code\s*=\s*(-?\d+)\s+(.*)$)");

    for (const std::string &raw : lines) {
        const std::string line = str::trim(raw);
        if (line.empty() || str::startsWith(line, "{") || str::startsWith(line, "#")) {
            continue;
        }

        std::smatch packageMatch;
        if (std::regex_search(line, packageMatch, packagePattern)) {
            currentPackageName = packageMatch[1].str();
            currentPackageCode = str::toInt(packageMatch[2].str());
            continue;
        }

        std::smatch errorMatch;
        if (std::regex_search(line, errorMatch, errorPattern)) {
            messages.push_back({
                errorMatch[1].str(),
                str::toInt(errorMatch[2].str()),
                currentPackageName,
                currentPackageCode,
                str::simplify(errorMatch[4].str()),
                line,
            });
        }
    }
    return messages;
}

OctocnfConfig ConfigParser::parseOctocnfText(const std::string &text) const
{
    OctocnfConfig config;
    const std::vector<std::string> lines = str::split(text, '\n', false);
    const std::vector<double> standardUnits = numbersFromLine(str::value(lines, 0));
    if (standardUnits.size() >= 2) {
        config.standardInputUnit = static_cast<int>(standardUnits.at(0));
        config.standardOutputUnit = static_cast<int>(standardUnits.at(1));
    }

    const std::vector<double> availableUnits = numbersFromLine(str::value(lines, 1));
    for (double unit : availableUnits) {
        config.availableLogicalUnits.push_back(static_cast<int>(unit));
    }

    config.traceMode = valueBeforeComment(str::value(lines, 4));
    config.errorTraceFile = firstPathToken(str::value(lines, 5));
    config.warningTraceFile = firstPathToken(str::value(lines, 6));
    config.errorsConfigPath = firstPathToken(str::value(lines, 7));
    config.limitsConfigPath = firstPathToken(str::value(lines, 8));
    return config;
}

ScapConfig ConfigParser::parseConfigTexts(const std::string &limitsText, const std::string &errorsText) const
{
    ScapConfig config;
    parseProductHeader(str::split(limitsText, '\n', false), config);
    config.limits = parseLimitsText(limitsText);
    config.errors = parseErrorsText(errorsText);

    const std::vector<std::string> lines = str::split(errorsText, '\n', false);
    parseProductHeader(lines, config);

    static const std::regex packagePattern(
        R"(^([A-Z0-9]{3,8})\s+(\d+)\s+(\d+)\s+\(PACKAGE CODE / NUMBER OF ERRORS\))");

    ErrorPackage current;
    bool hasCurrent = false;
    for (const std::string &raw : lines) {
        const std::string line = str::trim(raw);
        std::smatch packageMatch;
        if (std::regex_search(line, packageMatch, packagePattern)) {
            if (hasCurrent) {
                config.errorPackages.push_back(current);
            }
            current = ErrorPackage{
                packageMatch[1].str(),
                str::toInt(packageMatch[2].str()),
                str::toInt(packageMatch[3].str()),
                {},
            };
            hasCurrent = true;
            continue;
        }

        if (!hasCurrent) {
            continue;
        }

        for (const ErrorMessage &message : config.errors) {
            if (message.packageName == current.name && message.rawLine == line) {
                current.errors.push_back(message);
                break;
            }
        }
    }
    if (hasCurrent) {
        config.errorPackages.push_back(current);
    }

    return config;
}

} // namespace scap
