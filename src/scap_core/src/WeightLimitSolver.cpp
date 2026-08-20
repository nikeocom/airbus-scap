#include "scap/WeightLimitSolver.h"

#include <cmath>
#include <limits>

namespace scap {
namespace {

double solveRoot(const WeightRootProblem &problem)
{
    if (!problem.valueAtWeight)
        return std::numeric_limits<double>::quiet_NaN();

    double lower = problem.lowerWeightKg;
    double upper = problem.upperWeightKg;
    if (!(upper > lower))
        return std::numeric_limits<double>::quiet_NaN();

    const double lowerValue = problem.valueAtWeight(lower);
    const double upperValue = problem.valueAtWeight(upper);
    if (!std::isfinite(lowerValue) || !std::isfinite(upperValue))
        return std::numeric_limits<double>::quiet_NaN();

    double lowerResidual = lowerValue - problem.targetValue;
    double upperResidual = upperValue - problem.targetValue;
    if (lowerResidual == 0.0)
        return lower;
    if (upperResidual == 0.0)
        return upper;

    // No interior root: the limit sits outside the bank weight range. A flat
    // callback is not a real constraint (keep NaN). Otherwise report the
    // bounding weight so a non-limiting group does not erase QNH/wind:
    //   increasing quantity (distance): feasible while value <= target
    //   decreasing quantity (gradient): feasible while value >= target
    if (std::signbit(lowerResidual) == std::signbit(upperResidual)) {
        if (std::fabs(upperValue - lowerValue)
            <= 1.0e-9 * (1.0 + std::fabs(problem.targetValue))) {
            return std::numeric_limits<double>::quiet_NaN();
        }
        // Distance groups increase with weight. A headwind can keep TOD/ASD
        // shorter than the declared length even at the bank ceiling; that is
        // "not field-limited", not "fall back to a wind-blind heuristic".
        // Gradient groups stay NaN so a missing sign-change does not invent a
        // climb limit that then sneaks past the 80 kg agreement gate.
        if (upperValue > lowerValue) {
            if (upperValue <= problem.targetValue)
                return upper;
            if (lowerValue >= problem.targetValue)
                return lower;
        }
        return std::numeric_limits<double>::quiet_NaN();
    }

    const double tolerance = std::max(problem.weightToleranceKg, 1.0e-6);
    for (int iteration = 0; iteration < 100 && upper - lower > tolerance;
         ++iteration) {
        double candidate = (lower * upperResidual - upper * lowerResidual)
            / (upperResidual - lowerResidual);
        const double margin = 0.05 * (upper - lower);
        if (!std::isfinite(candidate)
            || candidate <= lower + margin
            || candidate >= upper - margin) {
            candidate = 0.5 * (lower + upper);
        }

        const double residual =
            problem.valueAtWeight(candidate) - problem.targetValue;
        if (!std::isfinite(residual))
            return std::numeric_limits<double>::quiet_NaN();
        if (residual == 0.0)
            return candidate;
        if (std::signbit(residual) == std::signbit(lowerResidual)) {
            lower = candidate;
            lowerResidual = residual;
        } else {
            upper = candidate;
            upperResidual = residual;
        }
    }
    return 0.5 * (lower + upper);
}

} // namespace

double WeightLimitSolver::solve(const WeightRootProblem &problem) const
{
    return solveRoot(problem);
}

} // namespace scap
