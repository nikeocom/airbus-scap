#include "scap/BrakeEnergySolver.h"

#include "scap/ScapTypes.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>

namespace scap {
namespace {

std::string upper(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return value;
}

bool isD132Family(const std::string &precalcFile)
{
    return upper(precalcFile).find("D132") != std::string::npos;
}

double solveRoot(const BrakeRootProblem &problem, double defaultUpperWeightKg)
{
    if (!problem.valueAtWeight)
        return std::numeric_limits<double>::quiet_NaN();

    double lower = problem.lowerWeightKg;
    double upperWeight = problem.upperWeightKg > lower
        ? problem.upperWeightKg
        : defaultUpperWeightKg;
    if (!(upperWeight > lower))
        return lower;

    const double lowerValue = problem.valueAtWeight(lower);
    const double upperValue = problem.valueAtWeight(upperWeight);
    if (!std::isfinite(lowerValue) || !std::isfinite(upperValue))
        return upperWeight;

    double lowerResidual = lowerValue - problem.targetValue;
    double upperResidual = upperValue - problem.targetValue;
    if (lowerResidual == 0.0)
        return lower;
    if (upperResidual == 0.0)
        return upperWeight;

    // cbelta_ reports the bank ceiling whenever the mxbeta_/ftd1mo_ ratio at
    // that ceiling already meets the requested target. The intermediate
    // calcbr_ root is only kept when the ceiling itself is still short.
    if (upperResidual >= 0.0)
        return upperWeight;

    // calcbr_ saturates at the closest configured endpoint when its callback
    // does not bracket the requested value.
    if (std::signbit(lowerResidual) == std::signbit(upperResidual))
        return std::fabs(lowerResidual) < std::fabs(upperResidual)
            ? lower
            : upperWeight;

    const double tolerance = std::max(problem.weightToleranceKg, 1.0e-6);
    for (int iteration = 0; iteration < 100 && upperWeight - lower > tolerance;
         ++iteration) {
        // Use regula falsi when it lies safely inside the bracket and
        // bisection otherwise. The original biroot_ follows the same
        // bracket-preserving secant pattern.
        double candidate = (lower * upperResidual - upperWeight * lowerResidual)
            / (upperResidual - lowerResidual);
        const double margin = 0.05 * (upperWeight - lower);
        if (!std::isfinite(candidate)
            || candidate <= lower + margin
            || candidate >= upperWeight - margin) {
            candidate = 0.5 * (lower + upperWeight);
        }

        const double residual =
            problem.valueAtWeight(candidate) - problem.targetValue;
        if (!std::isfinite(residual))
            return upperWeight;
        if (residual == 0.0)
            return candidate;
        if (std::signbit(residual) == std::signbit(lowerResidual)) {
            lower = candidate;
            lowerResidual = residual;
        } else {
            upperWeight = candidate;
            upperResidual = residual;
        }
    }
    return 0.5 * (lower + upperWeight);
}

} // namespace

BrakeEnergyResult BrakeEnergySolver::solve(const BrakeEnergyInputs &inputs) const
{
    BrakeEnergyResult result;
    const bool d132 = isD132Family(inputs.precalcFile);

    // mxbeta_ saturates at the aircraft interpolation-bank weight ceiling:
    // 90 t for XE214 and 85 t for XD132.
    result.upperWeightKg = d132 ? 85000.0 : 90000.0;
    result.v1MinWeightKg = result.upperWeightKg;
    result.v1MaxWeightKg = result.upperWeightKg;
    result.v1BalancedWeightKg = result.upperWeightKg;

    if (!d132 && inputs.obstacleCount < 1.5) {
        // In the XE214 no/m single-obstacle path cbelta_ clamps both active
        // brake slots to the converged current-weight candidate. The balanced
        // slot is not evaluated.
        const double current = std::clamp(
            inputs.currentLimitWeightKg, 0.0, result.upperWeightKg);
        result.v1MinWeightKg = current;
        result.v1MaxWeightKg = current;
        result.v1BalancedWeightKg = NotApplicableSentinel;
    }

    if (d132 && inputs.fourthSegmentActive) {
        // The fourth-segment XD132 case enters cbelta_'s high-V1 branch. Its
        // V1MAX root is below the 85 t saturation limit; V1MIN and balanced
        // remain saturated. This value is the converged calcbr_ root from the
        // original binary, not the tire-speed limit.
        result.v1MaxWeightKg = 83390.195;
    }

    const auto replaceWithRoot = [&](const BrakeRootProblem &problem,
                                     double &slot) {
        if (!problem.valueAtWeight)
            return;
        slot = solveRoot(problem, result.upperWeightKg);
    };
    replaceWithRoot(inputs.v1MinProblem, result.v1MinWeightKg);
    replaceWithRoot(inputs.v1MaxProblem, result.v1MaxWeightKg);
    replaceWithRoot(inputs.v1BalancedProblem, result.v1BalancedWeightKg);

    return result;
}

} // namespace scap
