#pragma once

#include "scap/ConfigParser.h"

namespace scap {

class ConfigValidator {
public:
    std::vector<Diagnostic> validate(const ScapConfig &config) const;
};

} // namespace scap
