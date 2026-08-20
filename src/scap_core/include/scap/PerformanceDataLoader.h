#pragma once

#include "scap/DataInventory.h"

#include <string>

namespace scap {

struct LoadedDataFile {
    DataFileInfo info;
    std::string payload;
};

class PerformanceDataLoader {
public:
    struct LoadResult {
        LoadedDataFile file;
        std::vector<Diagnostic> diagnostics;
        bool ok = false;
    };

    LoadResult loadFile(const std::string &path) const;
};

} // namespace scap
