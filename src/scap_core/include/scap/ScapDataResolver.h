#pragma once

#include "scap/DataFormatParser.h"
#include "scap/ScapTypes.h"

#include <string>
#include <vector>

namespace scap {

struct ResolvedDataFile {
    std::string role;
    std::string requestedPath;
    std::string resolvedPath;
    DataFileFamily family = DataFileFamily::Unknown;
    ParsedDataFormat parsedFormat;
};

struct ScapDataBundle {
    std::vector<ResolvedDataFile> files;
};

class ScapDataResolver {
public:
    struct ResolveResult {
        ScapDataBundle bundle;
        std::vector<Diagnostic> diagnostics;
        bool ok = false;
    };

    ResolveResult resolve(const ScapInput &input, const std::string &dataDirectory) const;
};

} // namespace scap
