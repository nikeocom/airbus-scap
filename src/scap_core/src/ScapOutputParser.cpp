#include "scap/ScapOutputParser.h"

#include "scap/FileIo.h"
#include "scap/SimpleXml.h"
#include "scap/Str.h"

#include <regex>

namespace scap {
namespace {

std::string readAll(const std::string &filePath, std::vector<Diagnostic> &diagnostics)
{
    bool ok = false;
    const std::string content = io::readFile(filePath, &ok);
    if (!ok) {
        diagnostics.push_back({Diagnostic::Severity::Error,
                               "Unable to open output file: " + filePath,
                               filePath,
                               0});
        return {};
    }
    return content;
}

std::vector<double> parseNumbers(const std::string &line)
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

std::string childText(const xml::Element &element, const std::string &name)
{
    const std::vector<const xml::Element *> nodes = element.elementsByTagName(name);
    if (nodes.empty())
        return {};
    return str::trim(nodes.front()->allText());
}

} // namespace

ScapOutputParser::ParseResult ScapOutputParser::parseTextOutputFile(const std::string &filePath) const
{
    ParseResult result;
    const std::string text = readAll(filePath, result.diagnostics);
    if (!result.diagnostics.empty()) {
        return result;
    }
    return parseTextOutput(text, filePath);
}

ScapOutputParser::ParseResult ScapOutputParser::parseTextOutput(const std::string &text, const std::string &source) const
{
    ParseResult parsed;
    parsed.result.rawOutput = text;
    parsed.result.type = CaseType::Unknown;

    const std::vector<std::string> lines = str::split(text, '\n', false);
    ResultSection *currentSection = nullptr;

    bool inMainResults = false;
    for (const std::string &raw : lines) {
        const std::string line = str::trim(raw);
        if (line.empty()) {
            continue;
        }
        if (str::startsWith(line, "**************** MAIN RESULTS")) {
            inMainResults = true;
            currentSection = nullptr;
            continue;
        }
        if (str::startsWith(line, "**************** ALL RESULTS")) {
            inMainResults = false;
            currentSection = nullptr;
            continue;
        }
        if (str::startsWith(line, "----------")) {
            const std::string name = str::toUpper(str::trim(line.substr(std::string("----------").size())));
            parsed.result.sections[name] = ResultSection{name, {}, {}, {}};
            currentSection = &parsed.result.sections[name];
            continue;
        }

        if (inMainResults && str::contains(line, "->")) {
            const std::vector<std::string> parts = [&line] {
                std::vector<std::string> out;
                std::size_t start = 0;
                std::size_t pos;
                while ((pos = line.find("->", start)) != std::string::npos) {
                    out.push_back(line.substr(start, pos - start));
                    start = pos + 2;
                }
                out.push_back(line.substr(start));
                return out;
            }();
            if (parts.size() >= 2) {
                const std::string label = str::trim(parts.at(0));
                const std::string rawValue = str::trim(parts.at(1));
                bool ok = false;
                const double value = str::toDouble(rawValue, &ok);
                if (ok) {
                    parsed.result.mainResults.push_back({label, value, rawValue});
                }
            }
            continue;
        }

        if (currentSection != nullptr) {
            const std::vector<double> values = parseNumbers(line);
            for (double value : values) {
                currentSection->values.push_back(value);
            }
        }
    }

    parsed.ok = !parsed.result.mainResults.empty() || !parsed.result.sections.empty();
    if (!parsed.ok) {
        parsed.diagnostics.push_back({Diagnostic::Severity::Warning,
                                      "No SCAP result sections were found",
                                      source,
                                      0});
    }
    return parsed;
}

ScapOutputParser::ParseResult ScapOutputParser::parseXmlOutputFile(const std::string &filePath) const
{
    ParseResult result;
    const std::string text = readAll(filePath, result.diagnostics);
    if (!result.diagnostics.empty()) {
        return result;
    }
    return parseXmlOutput(text, filePath);
}

ScapOutputParser::ParseResult ScapOutputParser::parseXmlOutput(const std::string &xmlText, const std::string &source) const
{
    ParseResult parsed;
    parsed.result.rawOutput = xmlText;

    xml::Element document;
    xml::ParseError error;
    if (!xml::parseDocument(xmlText, document, &error)) {
        parsed.diagnostics.push_back({Diagnostic::Severity::Error,
                                      "Invalid XML output at " + str::number(error.line) + ":" + str::number(error.column) + ": " + error.message,
                                      source,
                                      error.line});
        return parsed;
    }

    std::vector<const xml::Element *> arrays;
    if (document.tag == "array")
        arrays.push_back(&document);
    for (const xml::Element *node : document.elementsByTagName("array"))
        arrays.push_back(node);

    for (const xml::Element *array : arrays) {
        const std::string name = str::toUpper(array->attribute("name"));
        if (name.empty()) {
            continue;
        }

        ResultSection section{name, {}, {}, {}};
        for (const xml::Element *item : array->elementsByTagName("item")) {
            const std::string valueText = childText(*item, "value");
            bool ok = false;
            const double value = str::toDouble(valueText, &ok);
            if (ok) {
                section.values.push_back(value);
                section.units.push_back(childText(*item, "unit"));
                section.descriptions.push_back(childText(*item, "description"));
            }
        }
        parsed.result.sections[name] = section;
    }

    parsed.ok = !parsed.result.sections.empty();
    if (!parsed.ok) {
        parsed.diagnostics.push_back({Diagnostic::Severity::Warning,
                                      "No XML result arrays were found",
                                      source,
                                      0});
    }
    return parsed;
}

} // namespace scap
