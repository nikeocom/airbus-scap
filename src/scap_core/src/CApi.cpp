#include "scap/CApi.h"

#include "scap/Json.h"
#include "scap/ScapEngine.h"
#include "scap/ScapInputParser.h"
#include "scap/ScapTypes.h"
#include "scap/ScapWriters.h"
#include "scap/ScapXmlParser.h"

#include <cstdlib>
#include <cstring>

namespace {

using namespace scap;

const char *severityName(Diagnostic::Severity severity)
{
    switch (severity) {
    case Diagnostic::Severity::Error: return "error";
    case Diagnostic::Severity::Warning: return "warning";
    case Diagnostic::Severity::Info: default: return "info";
    }
}

void writeDiagnostics(json::Writer &w, const std::vector<Diagnostic> &diagnostics)
{
    w.key("diagnostics").beginArray();
    for (const Diagnostic &d : diagnostics) {
        w.beginObject();
        w.key("severity").value(severityName(d.severity));
        w.key("message").value(d.message);
        w.key("source").value(d.source);
        w.key("line").value(d.line);
        w.endObject();
    }
    w.endArray();
}

void writeCase(json::Writer &w, const ScapCase &scapCase)
{
    w.beginObject();
    w.key("id").value(scapCase.id);
    w.key("type").value(caseTypeName(scapCase.type));
    w.key("numericBlocks").beginObject();
    for (const auto &block : scapCase.numericBlocks) {
        w.key(block.first).beginObject();
        for (const auto &entry : block.second) {
            w.key(std::to_string(entry.first)).value(entry.second);
        }
        w.endObject();
    }
    w.endObject();
    w.key("stringFields").beginObject();
    for (const auto &field : scapCase.stringFields) {
        w.key(field.first).value(field.second);
    }
    w.endObject();
    w.endObject();
}

void writeInput(json::Writer &w, const ScapInput &input)
{
    w.key("interfaceVersion").value(input.interfaceVersion);
    w.key("takeoffSpecVersion").value(input.takeoffSpecVersion);
    w.key("landingSpecVersion").value(input.landingSpecVersion);
    w.key("cases").beginArray();
    for (const ScapCase &scapCase : input.cases) {
        writeCase(w, scapCase);
    }
    w.endArray();
}

void writeResult(json::Writer &w, const ScapResult &result)
{
    w.key("type").value(caseTypeName(result.type));
    w.key("rawOutput").value(result.rawOutput);
    w.key("mainResults").beginArray();
    for (const MainResult &main : result.mainResults) {
        w.beginObject();
        w.key("label").value(main.label);
        w.key("value").value(main.value);
        w.key("rawValue").value(main.rawValue);
        w.endObject();
    }
    w.endArray();
    w.key("sections").beginObject();
    for (const auto &entry : result.sections) {
        const ResultSection &section = entry.second;
        w.key(entry.first).beginObject();
        w.key("values").beginArray();
        for (double v : section.values) w.value(v);
        w.endArray();
        w.key("units").beginArray();
        for (const std::string &u : section.units) w.value(u);
        w.endArray();
        w.key("descriptions").beginArray();
        for (const std::string &d : section.descriptions) w.value(d);
        w.endArray();
        w.endObject();
    }
    w.endObject();
}

char *toHeapString(std::string s)
{
    char *out = static_cast<char *>(std::malloc(s.size() + 1));
    if (!out) return nullptr;
    std::memcpy(out, s.c_str(), s.size() + 1);
    return out;
}

} // namespace

char *scap_parse_input_json(const char *inputText, int isXml)
{
    const std::string text = inputText ? inputText : "";

    ScapInput input;
    std::vector<Diagnostic> diagnostics;
    bool ok = false;
    if (isXml) {
        ScapXmlParser parser;
        const auto parsed = parser.parseText(text, "input");
        input = parsed.input;
        diagnostics = parsed.diagnostics;
        ok = parsed.ok;
    } else {
        ScapInputParser parser;
        const auto parsed = parser.parseText(text, "input");
        input = parsed.input;
        diagnostics = parsed.diagnostics;
        ok = parsed.ok;
    }

    json::Writer w;
    w.beginObject();
    w.key("ok").value(ok);
    writeDiagnostics(w, diagnostics);
    writeInput(w, input);
    w.endObject();
    return toHeapString(w.take());
}

char *scap_run_json(const char *inputText, int isXml, const char *dataDirectory)
{
    const std::string text = inputText ? inputText : "";
    const std::string dataDir = dataDirectory ? dataDirectory : "";

    ScapInput input;
    std::vector<Diagnostic> diagnostics;
    bool parseOk = false;
    if (isXml) {
        ScapXmlParser parser;
        const auto parsed = parser.parseText(text, "input");
        input = parsed.input;
        diagnostics = parsed.diagnostics;
        parseOk = parsed.ok;
    } else {
        ScapInputParser parser;
        const auto parsed = parser.parseText(text, "input");
        input = parsed.input;
        diagnostics = parsed.diagnostics;
        parseOk = parsed.ok;
    }

    json::Writer w;
    w.beginObject();

    if (!parseOk) {
        w.key("ok").value(false);
        writeDiagnostics(w, diagnostics);
        w.endObject();
        return toHeapString(w.take());
    }

    ScapEngine engine;
    ScapEngine::RunOptions options;
    options.dataDirectory = dataDir;
    const auto run = engine.run(input, options);
    diagnostics.insert(diagnostics.end(), run.diagnostics.begin(), run.diagnostics.end());

    w.key("ok").value(run.ok);
    writeDiagnostics(w, diagnostics);
    if (run.ok) {
        writeResult(w, run.result);
        ScapOutputWriter writer;
        w.key("textOutput").value(writer.writeTextOutput(run.result));
        w.key("xmlOutput").value(writer.writeXmlOutput(run.result));
    }
    w.endObject();
    return toHeapString(w.take());
}

void scap_free(char *ptr)
{
    std::free(ptr);
}
