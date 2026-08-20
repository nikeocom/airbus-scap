#include "scap/FileIo.h"
#include "scap/ScapEngine.h"
#include "scap/ScapInputParser.h"
#include "scap/ScapWriters.h"
#include "scap/ScapXmlParser.h"
#include "scap/Str.h"

#include <filesystem>
#include <iostream>

namespace {

void printUsage(std::ostream &stream, const std::string &program)
{
    stream << "Usage: " << program << " <input.IN|input.xml> <output.OUT|output.OUT.xml> [Data directory]\n";
}

bool inputLooksXml(const std::string &path)
{
    bool ok = false;
    const std::string prefix = scap::str::trim(scap::io::readFileHeader(path, 256, &ok));
    if (!ok) {
        return scap::str::endsWith(path, ".xml", true);
    }
    return scap::str::startsWith(prefix, "<?xml") || scap::str::startsWith(prefix, "<IATA_SCAP_");
}

void appendDiagnostics(std::vector<scap::Diagnostic> &target, const std::vector<scap::Diagnostic> &source)
{
    target.insert(target.end(), source.begin(), source.end());
}

} // namespace

int main(int argc, char *argv[])
{
    if (argc < 3 || argc > 4) {
        printUsage(std::cerr, std::filesystem::path(argv[0]).filename().string());
        return 2;
    }

    const std::string inputPath = argv[1];
    const std::string outputPath = argv[2];
    const std::string dataDirectory = argc > 3 ? argv[3] : std::string();

    scap::ScapInput input;
    std::vector<scap::Diagnostic> diagnostics;
    bool inputOk = false;
    if (inputLooksXml(inputPath)) {
        scap::ScapXmlParser parser;
        const auto parsed = parser.parseFile(inputPath);
        input = parsed.input;
        appendDiagnostics(diagnostics, parsed.diagnostics);
        inputOk = parsed.ok;
    } else {
        scap::ScapInputParser parser;
        const auto parsed = parser.parseFile(inputPath);
        input = parsed.input;
        appendDiagnostics(diagnostics, parsed.diagnostics);
        inputOk = parsed.ok;
    }

    if (!inputOk) {
        for (const scap::Diagnostic &diagnostic : diagnostics) {
            std::cerr << diagnostic.message << "\n";
        }
        return 1;
    }

    scap::ScapEngine engine;
    scap::ScapEngine::RunOptions options;
    options.dataDirectory = dataDirectory;
    const auto run = engine.run(input, options);
    appendDiagnostics(diagnostics, run.diagnostics);
    if (!run.ok) {
        for (const scap::Diagnostic &diagnostic : diagnostics) {
            std::cerr << diagnostic.message << "\n";
        }
        return 1;
    }

    scap::ScapOutputWriter writer;
    const std::string content = scap::str::endsWith(outputPath, ".xml", true)
        ? writer.writeXmlOutput(run.result)
        : writer.writeTextOutput(run.result);
    std::string writeError;
    if (!scap::io::writeFile(outputPath, content, &writeError)) {
        std::cerr << "Unable to write output file: " << writeError << "\n";
        return 1;
    }

    std::cout << "Calculated " << inputPath << " -> " << outputPath << "\n";
    for (const scap::Diagnostic &diagnostic : diagnostics) {
        const char *tag = diagnostic.severity == scap::Diagnostic::Severity::Error
            ? "[error] "
            : diagnostic.severity == scap::Diagnostic::Severity::Warning ? "[warn]  " : "[info]  ";
        std::cout << tag << diagnostic.message << "\n";
    }
    return 0;
}
