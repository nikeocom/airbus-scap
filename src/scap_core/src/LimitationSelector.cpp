#include "scap/LimitationSelector.h"

#include <cmath>

namespace scap {

const int LimitationPriorityOrder[35] = {
    5,  6,  15, 16, 13, 14, 3,  18, 4,  19, 17, 7,  8,  9,  35, 36, 37, 38,
    40, 39, 41, 43, 42, 11, 12, 23, 25, 22, 24, 31, 32, 33, 34, 30, 29,
};

namespace {

// All five constants below are the single-precision values the original holds
// in its literal pool next to molita_.
constexpr float SmallestUsableBound = 1.0e-4f;
constexpr float FallbackDivisor = 10.0f;
constexpr float ScaleAtPosition11 = 50.0f;
constexpr float ActiveThreshold = 0.001f;
constexpr float CloseThreshold = 0.01f;

constexpr int ListCapacity = 10;

float toSingle(double value)
{
    return static_cast<float>(value);
}

} // namespace

std::vector<double> relativeMargins(const double *margins,
                                    const double *bounds,
                                    int constraintCount)
{
    std::vector<double> relative(constraintCount > 0 ? constraintCount : 0, 0.0);
    if (margins == nullptr || bounds == nullptr)
        return relative;

    const int last = constraintCount < RankedConstraintCount ? constraintCount
                                                             : RankedConstraintCount;
    for (int position = 1; position <= last; ++position) {
        const double margin = margins[position - 1];
        const double bound = bounds[position - 1];
        double value = 0.0;
        if (std::fabs(bound) < SmallestUsableBound) {
            value = position == 11 ? toSingle(margin * ScaleAtPosition11)
                                   : toSingle(margin / FallbackDivisor);
        } else if (position == 39 || position == 41) {
            value = toSingle(margin / FallbackDivisor);
        } else {
            value = toSingle(margin / bound);
        }
        relative[position - 1] = std::fabs(value);
    }
    return relative;
}

LimitationLists selectLimitations(const std::vector<double> &relativeMargin,
                                  int seedFromScan)
{
    LimitationLists lists;
    if (seedFromScan > 0)
        lists.active.push_back(seedFromScan);

    for (int position : LimitationPriorityOrder) {
        if (position < 1 || position > static_cast<int>(relativeMargin.size()))
            continue;
        const double closeness = relativeMargin[position - 1];
        if (closeness < ActiveThreshold) {
            if (static_cast<int>(lists.active.size()) < ListCapacity)
                lists.active.push_back(position);
            else if (static_cast<int>(lists.close.size()) < ListCapacity)
                lists.close.push_back(position);
        } else if (closeness < CloseThreshold
                   && static_cast<int>(lists.close.size()) < ListCapacity) {
            lists.close.push_back(position);
        }
    }
    return lists;
}

} // namespace scap
