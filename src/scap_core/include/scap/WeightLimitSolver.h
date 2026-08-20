#pragma once

#include <cmath>
#include <cstdlib>
#include <functional>
#include <limits>

namespace scap {

struct WeightRootProblem {
    // Returns the neural/physical residual quantity at a trial weight
    // (distance, gradient, speed, …). Must be finite inside the bracket.
    std::function<double(double)> valueAtWeight;
    double lowerWeightKg = 37000.0;
    double upperWeightKg = 90000.0;
    double targetValue = 0.0;
    double weightToleranceKg = 0.01;
};

// Root-solve a precalc group quantity versus a physical target by bisecting
// (regula falsi with bisection fallback) on take-off weight. Returns NaN when
// the callback is missing or the bracket is invalid. When the residual does
// not change sign, returns the feasible bound (upper if the constraint is
// still satisfied at the ceiling, lower if it is already violated at the
// floor) so a non-limiting group does not erase QNH/wind from the result.
class WeightLimitSolver {
public:
    double solve(const WeightRootProblem &problem) const;
};

inline bool isFiniteWeight(double weightKg)
{
    return std::isfinite(weightKg) && weightKg > 0.0;
}

// Prefer a neural candidate when it is finite and close enough to the
// heuristic fallback; otherwise keep the heuristic. The candidate must satisfy
// both the relative bound (vs max(|heuristic|, 1 kg)) and the absolute bound.
inline double preferNeuralWeight(double neuralKg,
                                 double heuristicKg,
                                 double relativeTolerance = 0.05,
                                 double absoluteToleranceKg = 500.0)
{
    if (!isFiniteWeight(neuralKg))
        return heuristicKg;
    if (!isFiniteWeight(heuristicKg))
        return neuralKg;
    // Diagnostic switch: the agreement gate below anchors every limit to the
    // heuristic when the bank solve disagrees by more than the tolerances.
    // SCAP_TRUST_NEURAL=1 reports the raw solve for calibration runs.
    const char *trustNeural = std::getenv("SCAP_TRUST_NEURAL");
    if (trustNeural != nullptr && *trustNeural != '\0')
        return neuralKg;
    const double errorKg = std::fabs(neuralKg - heuristicKg);
    const double scale = std::max(std::fabs(heuristicKg), 1.0);
    if (errorKg <= relativeTolerance * scale
        && errorKg <= absoluteToleranceKg) {
        return neuralKg;
    }
    return heuristicKg;
}

} // namespace scap
