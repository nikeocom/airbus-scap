#include "scap/ScapTypes.h"

#include <cmath>

namespace scap {

std::string caseTypeName(CaseType type)
{
    switch (type) {
    case CaseType::Takeoff:
        return "TAKEOFF";
    case CaseType::Landing:
        return "LANDING";
    case CaseType::Unknown:
        break;
    }
    return "UNKNOWN";
}

CaseType caseTypeFromCode(int code)
{
    if (code == 1) {
        return CaseType::Takeoff;
    }
    if (code == 2) {
        return CaseType::Landing;
    }
    return CaseType::Unknown;
}

bool isSentinel(double value)
{
    return std::fabs(value - NotApplicableSentinel) < 1.0e14
        || std::fabs(value - LargeWeightSentinel) < 1.0e-3;
}

} // namespace scap
