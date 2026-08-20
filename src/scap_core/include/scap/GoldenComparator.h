#pragma once

#include "scap/ScapTypes.h"

#include <string>
#include <vector>

namespace scap {

struct ComparisonIssue {
    std::string path;
    std::string message;
    double expected = 0.0;
    double actual = 0.0;
};

struct ComparisonResult {
    std::vector<ComparisonIssue> issues;
    int comparedValues = 0;

    bool passed() const { return issues.empty(); }
};

class GoldenComparator {
public:
    explicit GoldenComparator(double tolerance = 1.0e-5);

    ComparisonResult compare(const ScapResult &expected, const ScapResult &actual) const;

private:
    double m_tolerance;
};

} // namespace scap
