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

// The value the original library stores for "no answer here". It initialises
// the weight step below, and the obstacle solve returns it at every trial when
// the bracket holds no solution.
inline constexpr double NoSolutionSentinel = 1.0e10;

struct WeightStep {
    double deltaKg = NoSolutionSentinel;
    // 1-based position of the constraint that binds first, 0 when none does.
    // The original reports this as the limitation code.
    int limitationCode = 0;
};

// Pick the change in weight that first makes one of the active constraints
// bind, the way the original OCTOPUS dwcata_ routine does. Each constraint
// contributes its margin at the current weight and the rate at which that
// margin changes with weight, which casnta_ measures by re-evaluating
// CasntaWeightProbeKg away (shrunk only by remaining room to AFM max).
// Constraints whose margin does not grow with weight take no part, matching
// dwcata_'s strict test against zero, and a winner beyond 1e9 kg counts as
// nothing binding.
WeightStep selectWeightStep(const double *marginsPerConstraint,
                            const double *marginRatePerKg,
                            int constraintCount);

// casnta_$DUW / $DUK1 / $DUK2 at 0x6a6ccc / 0x6a6cc8 / 0x6a6cc4, loaded
// together at casnta_+0x27c. The K1/K2 probes are not shrunk.
inline constexpr float CasntaWeightProbeKg = 200.0f;
inline constexpr float CasntaK1Probe = 0.001f;
inline constexpr float CasntaK2Probe = 0.001f;

// Finite-difference weight probe casnta_+0x2d4 writes into 0x74 / 0xc / 0x6c
// (%esp) before the first svripe_/latata_ triple. Below AFM max the step is
// min(DUW, Wmax-W) upward with rateSign +1; at or above AFM max it is DUW
// downward with rateSign -1.
struct CasntaWeightProbe {
    float deltaKg = CasntaWeightProbeKg;
    float trialWeightKg = 0.0f;
    float rateSign = 1.0f;
};

CasntaWeightProbe casntaWeightProbe(float weightKg, float afmMaxKg);

// feasta_+0x8b: (rangeLo + rangeHi) / 2 in single precision, then clamp to
// statta_[0] / statta_[1]. Replay of the TEST_1 opening trial: 37000 and
// 90000 → 63500, which is the first weight in that feasta_ loop.
float feastInitialWeightKg(float rangeLoKg, float rangeHiKg,
                           float clampLoKg, float clampHiKg);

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
