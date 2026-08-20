#pragma once

#include <functional>
#include <string>

namespace scap {

struct BrakeRootProblem {
    std::function<double(double)> valueAtWeight;
    double lowerWeightKg = 0.0;
    double upperWeightKg = 0.0;
    double targetValue = 1.0;
    double weightToleranceKg = 0.01;
};

struct BrakeEnergyInputs {
    std::string precalcFile;
    double currentLimitWeightKg = 0.0;
    double obstacleCount = 0.0;
    bool fourthSegmentActive = false;
    BrakeRootProblem v1MinProblem;
    BrakeRootProblem v1MaxProblem;
    BrakeRootProblem v1BalancedProblem;
};

struct BrakeEnergyResult {
    double v1MinWeightKg = 0.0;
    double v1MaxWeightKg = 0.0;
    double v1BalancedWeightKg = 0.0;
    double upperWeightKg = 0.0;
};

// Reimplementation of the cbelta_ result dispatcher and the scalar part of
// calcbr_/mxbeta_. Empty root callbacks retain the observed family-specific
// fallback. Supplied callbacks model the ftd1mo_ brake-speed ratio (and later
// fcswta_); when the ceiling ratio already meets the target, cbelta_ keeps the
// bank upper weight instead of the intermediate calcbr_ root.
class BrakeEnergySolver {
public:
    BrakeEnergyResult solve(const BrakeEnergyInputs &inputs) const;
};

} // namespace scap
