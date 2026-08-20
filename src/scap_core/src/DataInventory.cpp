#include "scap/DataInventory.h"

#include "scap/FileIo.h"
#include "scap/Sha256.h"
#include "scap/Str.h"

#include <filesystem>
#include <system_error>

namespace scap {
namespace {

namespace fs = std::filesystem;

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

std::string suffixOf(const fs::path &path)
{
    std::string ext = path.extension().string();
    if (!ext.empty() && ext.front() == '.')
        ext.erase(ext.begin());
    return ext;
}

DataFileFamily classify(const fs::path &path)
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

} // namespace

DataInventory::ScanResult DataInventory::scanDirectory(const std::string &dataDirectory) const
{
    ScanResult result;
    std::error_code ec;
    fs::recursive_directory_iterator iterator(dataDirectory, fs::directory_options::skip_permission_denied, ec);
    const fs::recursive_directory_iterator end;

    for (; !ec && iterator != end; iterator.increment(ec)) {
        const fs::directory_entry &entry = *iterator;
        std::error_code statusEc;
        if (!entry.is_regular_file(statusEc) || statusEc)
            continue;

        const fs::path path = entry.path();
        bool headerOk = false;
        const std::string header = io::readFileHeader(path.string(), 64, &headerOk);
        if (!headerOk) {
            result.diagnostics.push_back({Diagnostic::Severity::Warning,
                                          "Unable to read data file header",
                                          path.string(),
                                          0});
        }

        bool fullOk = false;
        const std::string fullContent = io::readFile(path.string(), &fullOk);
        const std::string digest = fullOk ? sha256Hex(fullContent) : std::string();

        std::error_code sizeEc;
        const std::uintmax_t fileSize = fs::file_size(path, sizeEc);

        const DataFileFamily family = classify(path);
        DataFileInfo fileInfo;
        fileInfo.path = fs::absolute(path, ec).string();
        fileInfo.fileName = path.filename().string();
        fileInfo.extension = str::toLower(suffixOf(path));
        fileInfo.family = family;
        fileInfo.size = sizeEc ? 0 : static_cast<std::int64_t>(fileSize);
        fileInfo.header = header;
        fileInfo.sha256 = digest;
        fileInfo.likelyText = looksTextual(header);

        result.summary.countsByFamily[family] += 1;
        result.summary.totalBytes += fileInfo.size;
        result.files.push_back(fileInfo);
    }

    result.ok = !result.files.empty();
    if (!result.ok) {
        result.diagnostics.push_back({Diagnostic::Severity::Warning,
                                      "No data files found",
                                      dataDirectory,
                                      0});
    }
    return result;
}

std::string dataFileFamilyName(DataFileFamily family)
{
    switch (family) {
    case DataFileFamily::AircraftDatabase:
        return "aircraft_database";
    case DataFileFamily::NeuralPrecalc:
        return "neural_precalc";
    case DataFileFamily::ComplementaryPerformance:
        return "complementary_performance";
    case DataFileFamily::ConfigurationDeviationList:
        return "configuration_deviation_list";
    case DataFileFamily::LandingFailure:
        return "landing_failure";
    case DataFileFamily::Limits:
        return "limits";
    case DataFileFamily::AccessDatabase:
        return "access_database";
    case DataFileFamily::PerformanceTable:
        return "performance_table";
    case DataFileFamily::TextSupport:
        return "text_support";
    case DataFileFamily::Unknown:
        break;
    }
    return "unknown";
}

} // namespace scap
