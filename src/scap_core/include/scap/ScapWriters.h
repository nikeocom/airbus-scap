#pragma once

#include "scap/ScapTypes.h"

#include <string>

namespace scap {

class ScapInputWriter {
public:
    std::string writeTextInput(const ScapInput &input) const;
    std::string writeXmlInput(const ScapInput &input) const;
};

class ScapOutputWriter {
public:
    std::string writeTextOutput(const ScapResult &result) const;
    std::string writeXmlOutput(const ScapResult &result) const;
};

} // namespace scap
