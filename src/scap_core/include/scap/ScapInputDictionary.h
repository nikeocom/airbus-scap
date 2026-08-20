#pragma once

#include "scap/DataFormatParser.h"
#include "scap/ScapTypes.h"

#include <string>
#include <vector>

namespace scap {

struct ScapInputField {
    std::string block;
    int index = 0;
    std::string mnemonic;
    std::string labelCode;
    std::string description;
    std::string limDescription;
    std::string fieldType;
    std::vector<LimEnumValue> enumValues;
    std::vector<LimNumericRange> numericRanges;
    bool hasValue = false;
    double value = 0.0;
};

class ScapInputDictionary {
public:
    std::vector<ScapInputField> build(const ScapCase &scapCase, const LimHeader *lim = nullptr) const;
};

} // namespace scap
