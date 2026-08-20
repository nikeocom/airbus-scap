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

    // No sign change: the physical limit is outside the bank weight range.
    if (std::signbit(lowerResidual) == std::signbit(upperResidual))
        return std::numeric_limits<double>::quiet_NaN();

    // biroot_ interpolates between whichever endpoints currently bracket the
    // target and never falls back to bisection, so one side typically stays
    // put and the bracket width does not shrink. Convergence is therefore
    // judged on the step, not on the bracket.
    const double tolerance = std::max(problem.weightToleranceKg, 1.0e-6);
    double previous = lower;
    for (int iteration = 0; iteration < 100; ++iteration) {
        const double candidate = (lower * upperResidual - upper * lowerResidual)
            / (upperResidual - lowerResidual);
        if (!std::isfinite(candidate))
            return std::numeric_limits<double>::quiet_NaN();
        if (std::fabs(candidate - previous) <= tolerance)
            return candidate;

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
        previous = candidate;
    }
    return previous;
}

} // namespace

double WeightLimitSolver::solve(const WeightRootProblem &problem) const
{
    return solveRoot(problem);
}

} // namespace scap
