#pragma once

#include "scap/ScapTypes.h"

#include <string>

namespace scap {

class ScapEngine {
public:
    struct RunOptions {
        std::string dataDirectory;
    };

    struct RunResult {
        ScapResult result;
        std::vector<Diagnostic> diagnostics;
        bool ok = false;
    };

    RunResult run(const ScapInput &input, const RunOptions &options = {}) const;
};

} // namespace scap
