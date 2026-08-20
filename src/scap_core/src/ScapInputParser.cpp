#include "scap/ScapInputParser.h"

#include "scap/FileIo.h"
#include "scap/Str.h"

#include <regex>
#include <utility>

namespace scap {
namespace {

std::string stripInlineComment(std::string line)
{
    // SCAP text inputs use "//" for end-of-line comments. Do not treat '+' as a
    // comment marker: configuration tokens such as "CONF 1+F" contain '+'.
    const std::size_t slashMarker = line.find("//");
    if (slashMarker != std::string::npos)
        line.resize(slashMarker);
    return str::trim(line);
}

void addDiagnostic(std::vector<Diagnostic> &diagnostics,
                   Diagnostic::Severity severity,
                   std::string message,
                   std::string source,
                   int line)
{
    diagnostics.push_back({severity, std::move(message), std::move(source), line});
}

} // namespace

ScapInputParser::ParseResult ScapInputParser::parseFile(const std::string &filePath) const
{
    bool ok = false;
    const std::string content = io::readFile(filePath, &ok);
    if (!ok) {
        ParseResult result;
        addDiagnostic(result.diagnostics,
                      Diagnostic::Severity::Error,
                      "Unable to open input file: " + filePath,
                      filePath,
                      0);
        return result;
    }

    return parseText(content, filePath);
}

ScapInputParser::ParseResult ScapInputParser::parseText(const std::string &text, const std::string &source) const
{
    ParseResult result;
    ScapCase currentCase;
    currentCase.id = "1";

    static const std::regex numericPattern(
        R"(^([A-Za-z0-9_]{3,8})\s+(\d+)\s*=\s*([+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[Ee][+-]?\d+)?)\s*$)");
    static const std::regex stringPattern(R"(^([A-Za-z0-9_]{3,12})\s*=\s*(.*)$)");

    const std::vector<std::string> lines = str::split(text, '\n', false);
    bool sawCaseType = false;

    for (std::size_t i = 0; i < lines.size(); ++i) {
        const int lineNumber = static_cast<int>(i) + 1;
        const std::string line = stripInlineComment(lines.at(i));
        if (line.empty() || str::startsWith(line, "Common ", true)) {
            continue;
        }

        if (!sawCaseType) {
            bool ok = false;
            const int code = str::toInt(line, &ok);
            if (!ok) {
                addDiagnostic(result.diagnostics,
                              Diagnostic::Severity::Error,
                              "First non-comment line must be case type 1 or 2",
                              source,
                              lineNumber);
                return result;
            }
            currentCase.type = caseTypeFromCode(code);
            sawCaseType = true;
            continue;
        }

        std::smatch numericMatch;
        if (std::regex_match(line, numericMatch, numericPattern)) {
            const std::string blockName = str::toUpper(numericMatch[1].str());
            const int index = str::toInt(numericMatch[2].str());
            bool ok = false;
            const double value = str::toDouble(numericMatch[3].str(), &ok);
            if (ok) {
                currentCase.numericBlocks[blockName][index] = value;
            } else {
                addDiagnostic(result.diagnostics,
                              Diagnostic::Severity::Warning,
                              "Unable to parse numeric value",
                              source,
                              lineNumber);
            }
            continue;
        }

        std::smatch stringMatch;
        if (std::regex_match(line, stringMatch, stringPattern)) {
            currentCase.stringFields[str::toUpper(stringMatch[1].str())] = str::trim(stringMatch[2].str());
            continue;
        }
    }

    if (!sawCaseType || currentCase.type == CaseType::Unknown) {
        addDiagnostic(result.diagnostics,
                      Diagnostic::Severity::Error,
                      "Unsupported or missing SCAP case type",
                      source,
                      0);
        return result;
    }

    result.input.runId = "1";
    result.input.cases.push_back(std::move(currentCase));
    result.ok = true;
    return result;
}

} // namespace scap
