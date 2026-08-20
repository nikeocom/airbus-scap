#include "scap/ScapWriters.h"

#include "scap/SimpleXml.h"
#include "scap/Str.h"

namespace scap {
namespace {

std::string caseCode(CaseType type)
{
    return type == CaseType::Landing ? "2" : "1";
}

void writeArray(xml::Writer &writer, const std::string &name, const NumericBlock &block)
{
    writer.startElement("array");
    writer.writeAttribute("name", name);
    for (const auto &[index, value] : block) {
        writer.startElement("item");
        writer.writeAttribute("index", str::number(index));
        writer.writeTextElement("value", str::numberG(value, 12));
        writer.writeTextElement("unit", {});
        writer.writeTextElement("description", {});
        writer.endElement();
    }
    writer.endElement();
}

} // namespace

std::string ScapInputWriter::writeTextInput(const ScapInput &input) const
{
    if (input.cases.empty()) {
        return {};
    }

    const ScapCase &scapCase = input.cases.front();
    std::string output;
    output += caseCode(scapCase.type) + "\n";

    for (const auto &[blockName, block] : scapCase.numericBlocks) {
        output += "Common " + blockName + " -----------------------------------------------------------------------------------\n";
        for (const auto &[index, value] : block) {
            output += str::pad(blockName, -5) + " " + str::pad(str::number(index), 3) + " = " + str::numberG(value, 12) + "\n";
        }
    }

    output += "Common STRINGS -------------------------------------------------------------------------------\n";
    for (const auto &[name, value] : scapCase.stringFields) {
        output += name + " = " + value + "\n";
    }
    return output;
}

std::string ScapInputWriter::writeXmlInput(const ScapInput &input) const
{
    xml::Writer writer(true);
    writer.startDocument();
    writer.startElement("IATA_SCAP_TAKEOFF_AND_LANDING_INPUT_INTERFACE");
    writer.writeTextElement("interface_version", input.interfaceVersion.empty() ? "1" : input.interfaceVersion);
    writer.writeTextElement("run_id", input.runId.empty() ? "1" : input.runId);
    writer.writeTextElement("takeoff_spec_version", input.takeoffSpecVersion.empty() ? "17" : input.takeoffSpecVersion);
    writer.writeTextElement("landing_spec_version", input.landingSpecVersion.empty() ? "13" : input.landingSpecVersion);

    writer.startElement("config");
    writer.writeTextElement("output_file", input.outputFile);
    writer.writeTextElement("trace_file", input.traceFile);
    writer.writeTextElement("program_files", input.programFiles);
    writer.writeTextElement("data_files", input.dataFiles);
    writer.endElement();

    for (const ScapCase &scapCase : input.cases) {
        writer.startElement("block");
        writer.writeAttribute("type", caseTypeName(scapCase.type));
        writer.writeAttribute("id", scapCase.id);
        writer.startElement("case");
        writer.writeAttribute("id", scapCase.id);
        for (const auto &[name, block] : scapCase.numericBlocks) {
            writeArray(writer, name, block);
        }
        for (const auto &[name, value] : scapCase.stringFields) {
            writer.startElement("element");
            writer.writeAttribute("name", name);
            writer.writeTextElement("value", value);
            writer.writeTextElement("description", {});
            writer.endElement();
        }
        writer.endElement();
        writer.endElement();
    }

    writer.endElement();
    writer.endDocument();
    return writer.result();
}

std::string ScapOutputWriter::writeTextOutput(const ScapResult &result) const
{
    std::string output;
    output += "**************** MAIN RESULTS\n\n";
    for (const MainResult &mainResult : result.mainResults) {
        output += str::pad(mainResult.label, -40) + " -> "
            + (mainResult.rawValue.empty() ? str::numberG(mainResult.value, 12) : mainResult.rawValue) + "\n";
    }
    output += "\n**************** ALL RESULTS\n\n";
    for (const auto &[name, section] : result.sections) {
        output += "---------- " + name + "\n";
        for (std::size_t i = 0; i < section.values.size(); ++i) {
            output += " " + str::numberG(section.values.at(i), 12);
            if ((i + 1) % 5 == 0) {
                output += "\n";
            }
        }
        output += "\n";
    }
    return output;
}

std::string ScapOutputWriter::writeXmlOutput(const ScapResult &result) const
{
    xml::Writer writer(true);
    writer.startDocument();
    writer.startElement("IATA_SCAP_TAKEOFF_AND_LANDING_OUTPUT_INTERFACE");
    writer.writeTextElement("run_id", result.runId);
    writer.startElement("block");
    writer.writeAttribute("type", caseTypeName(result.type));
    writer.startElement("case");
    writer.writeAttribute("id", "1");
    for (const auto &[name, section] : result.sections) {
        NumericBlock block;
        for (std::size_t i = 0; i < section.values.size(); ++i) {
            block[static_cast<int>(i) + 1] = section.values.at(i);
        }
        writeArray(writer, name, block);
    }
    writer.endElement();
    writer.endElement();
    writer.endElement();
    writer.endDocument();
    return writer.result();
}

} // namespace scap
