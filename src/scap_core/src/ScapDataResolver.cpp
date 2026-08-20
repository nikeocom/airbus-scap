#include "scap/ScapDataResolver.h"

#include "scap/PerformanceDataLoader.h"
#include "scap/Str.h"

#include <filesystem>
#include <initializer_list>
#include <system_error>

namespace scap {
namespace {

namespace fs = std::filesystem;

std::string normalizedBaseName(const std::string &path)
{
    std::string normalized = path;
    for (char &c : normalized) {
        if (c == '\\')
            c = '/';
    }
    std::string name = fs::path(normalized).filename().string();
    if (name.empty()) {
        name = normalized;
    }
    return name;
}

std::string findCaseInsensitive(const std::string &dataDirectory, const std::string &requested)
{
    if (requested.empty()) {
        return {};
    }

    std::error_code existsEc;
    if (fs::exists(requested, existsEc)) {
        std::error_code absEc;
        return fs::absolute(requested, absEc).string();
    }

    const std::string target = str::toLower(normalizedBaseName(requested));
    std::error_code ec;
    fs::recursive_directory_iterator iterator(dataDirectory, fs::directory_options::skip_permission_denied, ec);
    const fs::recursive_directory_iterator end;
    for (; !ec && iterator != end; iterator.increment(ec)) {
        std::error_code statusEc;
        if (!iterator->is_regular_file(statusEc) || statusEc)
            continue;
        if (str::toLower(iterator->path().filename().string()) == target) {
            std::error_code absEc;
            return fs::absolute(iterator->path(), absEc).string();
        }
    }
    return {};
}

std::string findAeroSubbank(const std::string &dataDirectory, const std::string &aircraftId)
{
    if (aircraftId.size() < 5) {
        return {};
    }

    const std::string prefix = str::toLower(aircraftId.substr(0, 5));
    std::string fallback;
    std::error_code ec;
    fs::recursive_directory_iterator iterator(dataDirectory, fs::directory_options::skip_permission_denied, ec);
    const fs::recursive_directory_iterator end;
    for (; !ec && iterator != end; iterator.increment(ec)) {
        std::error_code statusEc;
        if (!iterator->is_regular_file(statusEc) || statusEc)
            continue;
        const fs::path &path = iterator->path();
        if (str::toLower(path.extension().string()) != ".bdc")
            continue;
        const std::string fileName = str::toLower(path.filename().string());
        std::error_code absEc;
        if (str::startsWith(fileName, prefix + "k")) {
            return fs::absolute(path, absEc).string();
        }
        if (fallback.empty() && str::startsWith(fileName, prefix)) {
            fallback = fs::absolute(path, absEc).string();
        }
    }
    return fallback;
}

std::string expectedPrecalcName(const std::string &aircraftId)
{
    if (aircraftId.size() > 1) {
        return "x" + str::toLower(aircraftId.substr(1)) + ".pre";
    }
    return "x" + str::toLower(aircraftId) + ".pre";
}

std::string stringField(const ScapCase &scapCase, std::initializer_list<const char *> names)
{
    for (const char *name : names) {
        const std::string value = str::trim(str::mapValue(scapCase.stringFields, std::string(name)));
        if (!value.empty()) {
            return value;
        }
    }
    return {};
}

void appendResolved(ScapDataResolver::ResolveResult &result,
                    const std::string &role,
                    const std::string &requested,
                    const std::string &dataDirectory)
{
    if (str::trim(requested).empty()) {
        return;
    }

    const std::string resolved = findCaseInsensitive(dataDirectory, requested);
    if (resolved.empty()) {
        result.diagnostics.push_back({Diagnostic::Severity::Warning,
                                      "Unable to resolve " + role + ": " + requested,
                                      requested,
                                      0});
        return;
    }

    PerformanceDataLoader loader;
    DataFormatParser parser;
    const auto loaded = loader.loadFile(resolved);
    result.diagnostics.insert(result.diagnostics.end(), loaded.diagnostics.begin(), loaded.diagnostics.end());
    if (!loaded.ok) {
        return;
    }

    const auto parsed = parser.parse(loaded.file.info, loaded.file.payload);
    result.diagnostics.insert(result.diagnostics.end(), parsed.diagnostics.begin(), parsed.diagnostics.end());
    if (loaded.file.info.family == DataFileFamily::AircraftDatabase) {
        result.diagnostics.push_back({Diagnostic::Severity::Info,
                                      "Aircraft data " + parsed.format.aircraftDatabase.aircraftId + ": "
                                          + str::number(static_cast<int>(parsed.format.aircraftDetails.moduleRecords.size())) + " module(s), "
                                          + str::number(static_cast<int>(parsed.format.aircraftDetails.labels.size())) + " label descriptor(s), CKSUM2 "
                                          + (parsed.format.aircraftDetails.cksum2.empty() ? "-" : parsed.format.aircraftDetails.cksum2),
                                      resolved,
                                      0});
    }
    result.bundle.files.push_back({role, requested, resolved, loaded.file.info.family, parsed.format});
}

const ResolvedDataFile *findRole(const ScapDataBundle &bundle, const std::string &role)
{
    for (const ResolvedDataFile &file : bundle.files) {
        if (file.role == role) {
            return &file;
        }
    }
    return nullptr;
}

void validateGenCdlManifest(ScapDataResolver::ResolveResult &result,
                            const ResolvedDataFile &file,
                            const std::string &dataDirectory)
{
    for (const std::string &part : file.parsedFormat.genCdl.multiFileParts) {
        const std::string resolvedPart = findCaseInsensitive(dataDirectory, part);
        if (resolvedPart.empty()) {
            result.diagnostics.push_back({Diagnostic::Severity::Warning,
                                          "Unable to resolve CPDF manifest part " + part + " referenced by " + file.resolvedPath,
                                          file.resolvedPath,
                                          0});
        }
    }
}

} // namespace

ScapDataResolver::ResolveResult ScapDataResolver::resolve(const ScapInput &input, const std::string &dataDirectory) const
{
    ResolveResult result;
    if (input.cases.empty()) {
        result.diagnostics.push_back({Diagnostic::Severity::Error, "No SCAP case to resolve", {}, 0});
        return result;
    }

    const ScapCase &scapCase = input.cases.front();
    const std::string aircraft = stringField(scapCase, {"ACMDBI", "AMDBIL"});
    appendResolved(result, "aircraft", aircraft, dataDirectory);

    const ResolvedDataFile *aircraftFile = findRole(result.bundle, "aircraft");
    const std::string aircraftId = aircraftFile != nullptr
        ? aircraftFile->parsedFormat.aircraftDatabase.aircraftId
        : str::toUpper(fs::path(aircraft).stem().string());

    if (!aircraftId.empty()) {
        appendResolved(result, "limits_sidecar", aircraftId + ".LIM", dataDirectory);
        appendResolved(result, "expected_precalc", expectedPrecalcName(aircraftId), dataDirectory);
        const std::string aeroSubbank = findAeroSubbank(dataDirectory, aircraftId);
        if (!aeroSubbank.empty()) {
            appendResolved(result, "aero_subbank", aeroSubbank, dataDirectory);
        }
    }

    appendResolved(result, "precalc", stringField(scapCase, {"MISCLA", "MISCLL"}), dataDirectory);
    appendResolved(result, "cpdf", stringField(scapCase, {"CPDFIL", "CPDFLL"}), dataDirectory);
    appendResolved(result, "cdl", stringField(scapCase, {"CDLFIL"}), dataDirectory);
    appendResolved(result, "landing_failure", stringField(scapCase, {"IFCFIL"}), dataDirectory);

    const ResolvedDataFile *precalc = findRole(result.bundle, "precalc");
    if (aircraftFile != nullptr && precalc != nullptr) {
        const std::string precalcAircraft = precalc->parsedFormat.precalc.aircraftId;
        if (!precalcAircraft.empty() && str::icompare(precalcAircraft, aircraftId) != 0) {
            result.diagnostics.push_back({Diagnostic::Severity::Error,
                                          "Precalc aircraft ID " + precalcAircraft + " does not match aircraft " + aircraftId,
                                          precalc->resolvedPath,
                                          0});
        }
    }

    const ResolvedDataFile *lim = findRole(result.bundle, "limits_sidecar");
    if (lim != nullptr) {
        const std::string limAircraft = str::mapValue(lim->parsedFormat.lim.aircraft, std::string("Datafile"));
        const std::string limCpdf = str::mapValue(lim->parsedFormat.lim.aircraft, std::string("CPDF Datafile"));
        const std::string limLandingFailure = str::mapValue(lim->parsedFormat.lim.aircraft, std::string("OLD Datafile"));
        if (!limAircraft.empty() && str::icompare(limAircraft, aircraftId) != 0) {
            result.diagnostics.push_back({Diagnostic::Severity::Error,
                                          "LIM Datafile " + limAircraft + " does not match aircraft " + aircraftId,
                                          lim->resolvedPath,
                                          0});
        }
        appendResolved(result, "lim_cpdf", limCpdf, dataDirectory);
        appendResolved(result, "lim_landing_failure", limLandingFailure, dataDirectory);
    }

    for (const ResolvedDataFile &file : result.bundle.files) {
        if (file.family == DataFileFamily::ComplementaryPerformance) {
            validateGenCdlManifest(result, file, dataDirectory);
        }
    }

    result.ok = aircraftFile != nullptr;
    return result;
}

} // namespace scap
