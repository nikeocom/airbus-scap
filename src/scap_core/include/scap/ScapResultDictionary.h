#pragma once

#include "scap/ScapTypes.h"

#include <string>
#include <vector>

namespace scap {

struct ScapResultField {
    std::string section;
    int index = 0;
    double value = 0.0;
    std::string unit;
    std::string description;
};

class ScapResultDictionary {
public:
    std::vector<ScapResultField> describe(const ScapResult &result) const;
};

} // namespace scap
