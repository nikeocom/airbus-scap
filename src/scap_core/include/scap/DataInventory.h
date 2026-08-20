#pragma once

#include "scap/ScapTypes.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace scap {

enum class DataFileFamily {
    Unknown,
    AircraftDatabase,
    NeuralPrecalc,
    ComplementaryPerformance,
    ConfigurationDeviationList,
    LandingFailure,
    Limits,
    AccessDatabase,
    PerformanceTable,
    TextSupport,
};

struct DataFileInfo {
    std::string path;
    std::string fileName;
    std::string extension;
    DataFileFamily family = DataFileFamily::Unknown;
    std::int64_t size = 0;
    std::string header;
    std::string sha256;
    bool likelyText = false;
};

struct DataInventorySummary {
    std::map<DataFileFamily, int> countsByFamily;
    std::int64_t totalBytes = 0;
};

class DataInventory {
public:
    struct ScanResult {
        std::vector<DataFileInfo> files;
        DataInventorySummary summary;
        std::vector<Diagnostic> diagnostics;
        bool ok = false;
    };

    ScanResult scanDirectory(const std::string &dataDirectory) const;
};

std::string dataFileFamilyName(DataFileFamily family);

} // namespace scap
