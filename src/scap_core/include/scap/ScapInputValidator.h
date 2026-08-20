#pragma once

#include "scap/ScapInputDictionary.h"

namespace scap {

class ScapInputValidator {
public:
    std::vector<Diagnostic> validate(const std::vector<ScapInputField> &fields) const;
};

} // namespace scap
