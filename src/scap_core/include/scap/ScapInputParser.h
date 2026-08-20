#pragma once

#include "scap/ScapTypes.h"

#include <string>

namespace scap {

class ScapInputParser {
public:
    struct ParseResult {
        ScapInput input;
        std::vector<Diagnostic> diagnostics;
        bool ok = false;
    };

    ParseResult parseFile(const std::string &filePath) const;
    ParseResult parseText(const std::string &text, const std::string &source = {}) const;
};

} // namespace scap
