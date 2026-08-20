#include "scap/PerformanceDataLoader.h"

#include "scap/FileIo.h"
#include "scap/Sha256.h"
#include "scap/Str.h"

#include <filesystem>

namespace scap {
namespace {

namespace fs = std::filesystem;

std::string suffixOf(const fs::path &path)
{
    std::string ext = path.extension().string();
    if (!ext.empty() && ext.front() == '.')
        ext.erase(ext.begin());
    return ext;
}

DataFileFamily familyFromSuffix(const fs::path &path)
{
    const std::string suffix = str::toLower(suffixOf(path));
    const std::string fileName = path.filename().string();
    if (suffix == "bdc" || (suffix.empty() && fileName.size() >= 7)) {
        return DataFileFamily::AircraftDatabase;
    }
    if (suffix == "pre") {
        return DataFileFamily::NeuralPrecalc;
    }
    if (suffix == "clsd") {
        return DataFileFamily::ComplementaryPerformance;
    }
    if (str::endsWith(suffix, "cdl") || suffix == "sacdl") {
        return DataFileFamily::ConfigurationDeviationList;
    }
    if (suffix == "fail") {
        return DataFileFamily::LandingFailure;
    }
    if (suffix == "lim") {
        return DataFileFamily::Limits;
    }
    if (suffix == "mdb") {
        return DataFileFamily::AccessDatabase;
    }
    if (suffix == "ftb" || suffix == "tod") {
        return DataFileFamily::PerformanceTable;
    }
    if (suffix == "bas" || suffix == "txt" || suffix == "cnf") {
        return DataFileFamily::TextSupport;
    }
    return DataFileFamily::Unknown;
}

bool looksTextual(const std::string &bytes)
{
    if (bytes.empty()) {
        return true;
    }

    int printable = 0;
    for (char c : bytes) {
        const unsigned char value = static_cast<unsigned char>(c);
        if (value == '\n' || value == '\r' || value == '\t' || (value >= 32 && value < 127)) {
            ++printable;
        }
    }
    return printable > (static_cast<int>(bytes.size()) * 8 / 10);
}

} // namespace

PerformanceDataLoader::LoadResult PerformanceDataLoader::loadFile(const std::string &path) const
{
    LoadResult result;
    bool ok = false;
    const std::string payload = io::readFile(path, &ok);
    if (!ok) {
        result.diagnostics.push_back({Diagnostic::Severity::Error,
                                      "Unable to load performance data file: " + path,
                                      path,
                                      0});
        return result;
    }

    const fs::path fsPath(path);
    std::error_code ec;
    const std::string header = payload.substr(0, std::min<std::size_t>(64, payload.size()));
    std::error_code sizeEc;
    const std::uintmax_t fileSize = fs::file_size(fsPath, sizeEc);

    DataFileInfo info;
    info.path = fs::absolute(fsPath, ec).string();
    info.fileName = fsPath.filename().string();
    info.extension = str::toLower(suffixOf(fsPath));
    info.family = familyFromSuffix(fsPath);
    info.size = sizeEc ? static_cast<std::int64_t>(payload.size()) : static_cast<std::int64_t>(fileSize);
    info.header = header;
    info.sha256 = sha256Hex(payload);
    info.likelyText = looksTextual(header);

    result.file = {info, payload};
    result.ok = true;

    if (result.file.info.family == DataFileFamily::Unknown) {
        result.diagnostics.push_back({Diagnostic::Severity::Warning,
                                      "Unknown performance data file family",
                                      path,
                                      0});
    }

    return result;
}

} // namespace scap
