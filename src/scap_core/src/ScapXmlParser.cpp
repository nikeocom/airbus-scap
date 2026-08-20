#include "scap/ScapXmlParser.h"

#include "scap/FileIo.h"
#include "scap/SimpleXml.h"
#include "scap/Str.h"

namespace scap {
namespace {

std::string firstChildText(const xml::Element &element, const std::string &tagName)
{
    const std::vector<const xml::Element *> nodes = element.elementsByTagName(tagName);
    if (nodes.empty()) {
        return {};
    }
    return str::trim(nodes.front()->allText());
}

CaseType caseTypeFromBlockType(const std::string &type)
{
    if (str::icompare(type, "TAKEOFF") == 0) {
        return CaseType::Takeoff;
    }
    if (str::icompare(type, "LANDING") == 0) {
        return CaseType::Landing;
    }
    return CaseType::Unknown;
}

} // namespace

ScapXmlParser::ParseResult ScapXmlParser::parseFile(const std::string &filePath) const
{
    bool ok = false;
    const std::string content = io::readFile(filePath, &ok);
    if (!ok) {
        ParseResult result;
        result.diagnostics.push_back({Diagnostic::Severity::Error,
                                      "Unable to open XML input: " + filePath,
                                      filePath,
                                      0});
        return result;
    }

    return parseText(content, filePath);
}

ScapXmlParser::ParseResult ScapXmlParser::parseText(const std::string &xmlText, const std::string &source) const
{
    ParseResult result;
    xml::Element root;
    xml::ParseError error;
    if (!xml::parseDocument(xmlText, root, &error)) {
        result.diagnostics.push_back({Diagnostic::Severity::Error,
                                      "Invalid XML at " + str::number(error.line) + ":" + str::number(error.column) + ": " + error.message,
                                      source,
                                      error.line});
        return result;
    }

    result.input.interfaceVersion = firstChildText(root, "interface_version");
    result.input.runId = firstChildText(root, "run_id");
    result.input.takeoffSpecVersion = firstChildText(root, "takeoff_spec_version");
    result.input.landingSpecVersion = firstChildText(root, "landing_spec_version");

    const std::vector<const xml::Element *> configs = root.elementsByTagName("config");
    if (!configs.empty()) {
        const xml::Element &config = *configs.front();
        result.input.outputFile = firstChildText(config, "output_file");
        result.input.traceFile = firstChildText(config, "trace_file");
        result.input.programFiles = firstChildText(config, "program_files");
        result.input.dataFiles = firstChildText(config, "data_files");
    }

    const std::vector<const xml::Element *> blocks = root.elementsByTagName("block");
    for (const xml::Element *block : blocks) {
        const CaseType type = caseTypeFromBlockType(block->attribute("type"));
        const std::vector<const xml::Element *> cases = block->elementsByTagName("case");
        for (std::size_t c = 0; c < cases.size(); ++c) {
            const xml::Element &caseElement = *cases.at(c);
            ScapCase scapCase;
            scapCase.id = caseElement.attribute("id", str::number(static_cast<int>(c) + 1));
            scapCase.type = type;

            for (const xml::Element *array : caseElement.elementsByTagName("array")) {
                const std::string name = str::toUpper(array->attribute("name"));
                for (const xml::Element *item : array->elementsByTagName("item")) {
                    bool indexOk = false;
                    bool valueOk = false;
                    const int index = str::toInt(item->attribute("index"), &indexOk);
                    const double value = str::toDouble(firstChildText(*item, "value"), &valueOk);
                    if (indexOk && valueOk) {
                        scapCase.numericBlocks[name][index] = value;
                    }
                }
            }

            for (const xml::Element *element : caseElement.elementsByTagName("element")) {
                const std::string name = str::toUpper(element->attribute("name"));
                if (!name.empty()) {
                    scapCase.stringFields[name] = firstChildText(*element, "value");
                }
            }

            result.input.cases.push_back(std::move(scapCase));
        }
    }

    result.ok = !result.input.cases.empty();
    if (!result.ok) {
        result.diagnostics.push_back({Diagnostic::Severity::Error,
                                      "XML input contains no SCAP cases",
                                      source,
                                      0});
    }
    return result;
}

} // namespace scap
