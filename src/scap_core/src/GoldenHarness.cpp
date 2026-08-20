#include "scap/GoldenHarness.h"

#include "scap/FileIo.h"
#include "scap/ScapEngine.h"
#include "scap/ScapInputParser.h"
#include "scap/ScapOutputParser.h"
#include "scap/ScapXmlParser.h"
#include "scap/Str.h"

#include <filesystem>
#include <utility>

namespace scap {
namespace {

namespace fs = std::filesystem;

std::string expectedPathForInput(const std::string &inputPath)
{
    const fs::path info(inputPath);
    const fs::path dir = info.parent_path();
    const std::string base = info.stem().string();

    std::error_code ec;
    const fs::path xmlOut = dir / (base + ".OUT.xml");
    if (fs::exists(xmlOut, ec)) {
        return xmlOut.string();
    }

    const fs::path textOut = dir / (base + ".OUT");
    if (fs::exists(textOut, ec)) {
        return textOut.string();
    }

    std::string extension = info.extension().string();
    if (!extension.empty() && extension.front() == '.')
        extension.erase(extension.begin());
    if (str::icompare(extension, "IN") == 0) {
        const fs::path upperOut = dir / (base + ".OUT");
        if (fs::exists(upperOut, ec)) {
            return upperOut.string();
        }
    }

    return {};
}

bool isXml(const std::string &path)
{
    std::string extension = fs::path(path).extension().string();
    if (!extension.empty() && extension.front() == '.')
        extension.erase(extension.begin());
    return str::icompare(extension, "xml") == 0;
}

bool inputLooksXml(const std::string &path)
{
    if (isXml(path)) {
        return true;
    }

    bool ok = false;
    const std::string prefix = str::trim(io::readFileHeader(path, 256, &ok));
    if (!ok) {
        return false;
    }
    return str::startsWith(prefix, "<?xml") || str::startsWith(prefix, "<IATA_SCAP_");
}

void appendDiagnostics(std::vector<Diagnostic> &target, const std::vector<Diagnostic> &source)
{
    target.insert(target.end(), source.begin(), source.end());
}

} // namespace

std::vector<GoldenFixture> GoldenHarness::discoverFixtures(const std::string &rootDirectory) const
{
    std::vector<GoldenFixture> fixtures;
    std::error_code ec;
    fs::recursive_directory_iterator iterator(rootDirectory, fs::directory_options::skip_permission_denied, ec);
    const fs::recursive_directory_iterator end;
    for (; !ec && iterator != end; iterator.increment(ec)) {
        std::error_code statusEc;
        if (!iterator->is_regular_file(statusEc) || statusEc)
            continue;

        const fs::path &path = iterator->path();
        std::string extension = path.extension().string();
        if (!extension.empty() && extension.front() == '.')
            extension.erase(extension.begin());
        const bool matches = str::icompare(extension, "IN") == 0 || str::icompare(extension, "xml") == 0;
        if (!matches)
            continue;

        const std::string inputPath = path.string();
        if (str::endsWith(inputPath, ".OUT.xml", true)) {
            continue;
        }
        const std::string expectedOutputPath = expectedPathForInput(inputPath);
        if (!expectedOutputPath.empty()) {
            fixtures.push_back({inputPath, expectedOutputPath});
        }
    }
    return fixtures;
}

std::vector<GoldenFixtureResult> GoldenHarness::runFixtures(const std::vector<GoldenFixture> &fixtures) const
{
    std::vector<GoldenFixtureResult> results;
    ScapInputParser textInputParser;
    ScapXmlParser xmlInputParser;
    ScapOutputParser outputParser;
    ScapEngine engine;
    GoldenComparator comparator;

    for (const GoldenFixture &fixture : fixtures) {
        GoldenFixtureResult fixtureResult;
        fixtureResult.fixture = fixture;

        ScapInput input;
        bool inputOk = false;
        if (inputLooksXml(fixture.inputPath)) {
            const auto parsed = xmlInputParser.parseFile(fixture.inputPath);
            input = parsed.input;
            inputOk = parsed.ok;
            appendDiagnostics(fixtureResult.diagnostics, parsed.diagnostics);
        } else {
            const auto parsed = textInputParser.parseFile(fixture.inputPath);
            input = parsed.input;
            inputOk = parsed.ok;
            appendDiagnostics(fixtureResult.diagnostics, parsed.diagnostics);
        }

        const auto expected = isXml(fixture.expectedOutputPath)
            ? outputParser.parseXmlOutputFile(fixture.expectedOutputPath)
            : outputParser.parseTextOutputFile(fixture.expectedOutputPath);
        appendDiagnostics(fixtureResult.diagnostics, expected.diagnostics);

        if (inputOk && expected.ok) {
            const auto actual = engine.run(input);
            appendDiagnostics(fixtureResult.diagnostics, actual.diagnostics);
            if (actual.ok) {
                fixtureResult.comparison = comparator.compare(expected.result, actual.result);
                fixtureResult.ok = true;
            }
        }

        results.push_back(std::move(fixtureResult));
    }

    return results;
}

} // namespace scap
