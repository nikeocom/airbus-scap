#include "scap/GoldenComparator.h"

#include "scap/Str.h"

#include <algorithm>
#include <cmath>

namespace scap {

GoldenComparator::GoldenComparator(double tolerance)
    : m_tolerance(tolerance)
{
}

ComparisonResult GoldenComparator::compare(const ScapResult &expected, const ScapResult &actual) const
{
    ComparisonResult result;

    const int mainCount = std::min(static_cast<int>(expected.mainResults.size()), static_cast<int>(actual.mainResults.size()));
    for (int i = 0; i < mainCount; ++i) {
        ++result.comparedValues;
        const double expectedValue = expected.mainResults.at(static_cast<std::size_t>(i)).value;
        const double actualValue = actual.mainResults.at(static_cast<std::size_t>(i)).value;
        if (std::fabs(expectedValue - actualValue) > m_tolerance && !(isSentinel(expectedValue) && isSentinel(actualValue))) {
            result.issues.push_back({"mainResults[" + str::number(i) + "]",
                                     expected.mainResults.at(static_cast<std::size_t>(i)).label,
                                     expectedValue,
                                     actualValue});
        }
    }

    for (const auto &[name, expectedSection] : expected.sections) {
        const auto actualIt = actual.sections.find(name);
        if (actualIt == actual.sections.end()) {
            result.issues.push_back({name, "Missing result section", 0.0, 0.0});
            continue;
        }

        const std::vector<double> &expectedValues = expectedSection.values;
        const std::vector<double> &actualValues = actualIt->second.values;
        const int count = std::min(static_cast<int>(expectedValues.size()), static_cast<int>(actualValues.size()));
        for (int i = 0; i < count; ++i) {
            ++result.comparedValues;
            if (std::fabs(expectedValues.at(static_cast<std::size_t>(i)) - actualValues.at(static_cast<std::size_t>(i))) > m_tolerance
                && !(isSentinel(expectedValues.at(static_cast<std::size_t>(i))) && isSentinel(actualValues.at(static_cast<std::size_t>(i))))) {
                result.issues.push_back({name + "[" + str::number(i + 1) + "]",
                                         "Value mismatch",
                                         expectedValues.at(static_cast<std::size_t>(i)),
                                         actualValues.at(static_cast<std::size_t>(i))});
            }
        }

        if (expectedValues.size() != actualValues.size()) {
            result.issues.push_back({name,
                                     "Section length mismatch",
                                     static_cast<double>(expectedValues.size()),
                                     static_cast<double>(actualValues.size())});
        }
    }

    return result;
}

} // namespace scap
