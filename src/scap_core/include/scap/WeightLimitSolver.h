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
    // biroot_$PRECIX: convergence on the step in weight.
    double weightToleranceKg = 1.0;
    // biroot_$PRECIY: convergence on how close the quantity is to the target.
    // This is what actually ends the original's iterations; it is in the units
    // of the quantity being solved, so it belongs to the caller.
    double valueTolerance = 0.0;
};

// Solve quantity(weight) == targetValue the way the original OCTOPUS biroot_
// routine does with METHOD = 2: plain false position between the two bracket
// endpoints, with no bisection safeguard. The answer is always a weight the
// residual was actually evaluated at — the traced runs stop as soon as a trial
// lands within valueTolerance of the target and report that trial. Returns NaN
// when the callback is missing, the bracket is invalid, or the residual does
// not change sign at the endpoints.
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
