#pragma once

#include "scap/ScapTypes.h"

#include <string>

namespace scap {

class ScapXmlParser {
public:
    struct ParseResult {
        ScapInput input;
        std::vector<Diagnostic> diagnostics;
        bool ok = false;
    };

    ParseResult parseFile(const std::string &filePath) const;
    ParseResult parseText(const std::string &xml, const std::string &source = {}) const;
};

} // namespace scap
