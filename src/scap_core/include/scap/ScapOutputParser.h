#pragma once

#include "scap/ScapTypes.h"

#include <string>

namespace scap {

class ScapOutputParser {
public:
    struct ParseResult {
        ScapResult result;
        std::vector<Diagnostic> diagnostics;
        bool ok = false;
    };

    ParseResult parseTextOutputFile(const std::string &filePath) const;
    ParseResult parseTextOutput(const std::string &text, const std::string &source = {}) const;
    ParseResult parseXmlOutputFile(const std::string &filePath) const;
    ParseResult parseXmlOutput(const std::string &xml, const std::string &source = {}) const;
};

} // namespace scap
