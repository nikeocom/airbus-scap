#include "scap/WeightLimitSolver.h"

#include <algorithm>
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
    // judged on the trial itself, not on the bracket.
    const double weightTolerance = std::max(problem.weightToleranceKg, 1.0e-6);
    double previous = std::numeric_limits<double>::quiet_NaN();
    for (int iteration = 0; iteration < 100; ++iteration) {
        const double candidate = (lower * upperResidual - upper * lowerResidual)
            / (upperResidual - lowerResidual);
        if (!std::isfinite(candidate))
            return std::numeric_limits<double>::quiet_NaN();
        // A step this small cannot move the answer, so keep the trial whose
        // residual is known rather than reporting an unevaluated weight.
        if (std::isfinite(previous)
            && std::fabs(candidate - previous) <= weightTolerance) {
            return previous;
        }

        const double residual =
            problem.valueAtWeight(candidate) - problem.targetValue;
        if (!std::isfinite(residual))
            return std::numeric_limits<double>::quiet_NaN();
        if (std::fabs(residual) <= problem.valueTolerance)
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

WeightStep selectWeightStep(const double *marginsPerConstraint,
                            const double *marginRatePerKg,
                            int constraintCount)
{
    // dwcata_ refuses a winner past this and leaves the sentinel standing.
    constexpr double kBindingStepCeilingKg = 1.0e9;

    WeightStep step;
    if (marginsPerConstraint == nullptr || marginRatePerKg == nullptr)
        return step;

    for (int index = 0; index < constraintCount; ++index) {
        const double rate = marginRatePerKg[index];
        if (!(rate > 0.0))
            continue;
        const double candidate = -marginsPerConstraint[index] / rate;
        if (!std::isfinite(candidate) || !(candidate < step.deltaKg))
            continue;
        step.deltaKg = candidate;
        step.limitationCode = index + 1;
    }

    if (step.deltaKg > kBindingStepCeilingKg) {
        step.deltaKg = NoSolutionSentinel;
        step.limitationCode = 0;
    }
    return step;
}

CasntaWeightProbe casntaWeightProbe(float weightKg, float afmMaxKg)
{
    // casnta_+0x2d4: flds statta_[1]; flds W; fcom; jae → W-DUW / -1.0
    CasntaWeightProbe probe;
    probe.deltaKg = CasntaWeightProbeKg;
    if (!(weightKg >= afmMaxKg)) {
        const float remainingKg = afmMaxKg - weightKg;
        if (!(probe.deltaKg < remainingKg))
            probe.deltaKg = remainingKg;
        probe.trialWeightKg = weightKg + probe.deltaKg;
        probe.rateSign = 1.0f;
        return probe;
    }
    probe.trialWeightKg = weightKg - probe.deltaKg;
    probe.rateSign = -1.0f;
    return probe;
}

float feastInitialWeightKg(float rangeLoKg, float rangeHiKg,
                           float clampLoKg, float clampHiKg)
{
    // fadds of the two AFM-range slots, fdivs by the 2.0 at GOT-0x2dac,
    // then fcom against statta_[1] and statta_[0] with ja / jb.
    float mid = static_cast<float>(rangeLoKg + rangeHiKg) / FeastHalf;
    if (!(clampHiKg > mid))
        mid = clampHiKg;
    if (!(clampLoKg < mid))
        mid = clampLoKg;
    return mid;
}

float feastInitialStepScaleKg(float weightKg, float afmMinKg)
{
    // +0x24f: fsubs statta_[0], fdivs GOT-0x2dac.
    return (weightKg - afmMinKg) / FeastHalf;
}

float feastDampedNewtonKg(float newtonKg, float weightKg, float afmMaxKg,
                          float stepScaleKg, int iteration)
{
    // +0x739: min(dW, Wmax-W) when remaining is not greater than dW.
    const float roomUpKg = afmMaxKg - weightKg;
    if (!(roomUpKg > newtonKg))
        newtonKg = roomUpKg;
    // +0x739..+0x759: 2*cc*(MAXNBI-iter)/MAXNBI, then min with dW.
    const float horizon = static_cast<float>(FeastDampHorizon);
    const float remainingIters = static_cast<float>(FeastDampHorizon - iteration);
    const float horizonCapKg = (stepScaleKg + stepScaleKg) * remainingIters / horizon;
    if (!(horizonCapKg > newtonKg))
        newtonKg = horizonCapKg;
    return newtonKg;
}

bool feastKeepIterating(float stepScaleKg, int outerCount)
{
    // +0x17c0 jb stop if 0xcc < WEPRE; else continue while esi != NBITMA.
    if (!(stepScaleKg >= FeastWeightPrecisionKg))
        return false;
    return outerCount != FeastMaxOuterCount;
}

float stictaRelaxedNewtonKg(float newtonKg, float weightKg, float afmMaxKg)
{
    // +0xafa: flds 0.95; fmuls dW; then min with statta_[1]-W.
    newtonKg *= StictaNewtonRelax;
    const float roomUpKg = afmMaxKg - weightKg;
    if (!(roomUpKg > newtonKg))
        newtonKg = roomUpKg;
    return newtonKg;
}

bool stictaNewtonConverged(float newtonKg, float afmRangeKg, float fraction)
{
    // fcomp  fraction*(abrata_[1]-abrata_[0])  against dW; jae / not-jb stop.
    const float limitKg = afmRangeKg * fraction;
    const float stepKg = newtonKg >= 0.0f ? newtonKg : -newtonKg;
    return !(limitKg < stepKg);
}

float balotaCappedNewtonKg(float newtonKg, float weightKg, float afmMaxKg)
{
    // +0x1275 / +0x3406: flds statta_[1]; fsubs W; min with dW.
    const float roomUpKg = afmMaxKg - weightKg;
    if (!(roomUpKg > newtonKg))
        newtonKg = roomUpKg;
    return newtonKg;
}

bool balotaNewtonIsFine(float newtonKg, float afmRangeKg)
{
    // +0x128e jb to tapota_ when 0.001*range < dW; +0x343d ja away when
    // 0.001*range > dW. Same predicate as sticta_'s fine stop.
    return stictaNewtonConverged(newtonKg, afmRangeKg, BalotaFineStopFraction);
}

float balotaThreeQuarterNewtonKg(float newtonKg)
{
    // +0x344a: fmuls 3.0; fdivs 4.0 into 0x12c before tocata_.
    return newtonKg * BalotaThreeQuarterNumerator / BalotaThreeQuarterDenominator;
}

float balotaFicotaToleranceKg()
{
    // +0x1d7c: flds WEPRE; fdivs 10.0; fstps 0x198; that cell is ficota_'s
    // tolerance argument when methta_[0] != 2.
    return BalotaWeightPrecisionKg / BalotaFicotaTen;
}

bool balotaKeepIterating(int outerCount)
{
    // +0x24c2: cmpl MAXNBI, 0xe4(%esp); jle continue.
    return outerCount <= BalotaMaxOuterCount;
}

KStepBounds dkcotaStepBounds(float marginMove)
{
    // +0x41 fcom against 0.0 picks the pair of divisors; both branches then
    // do fdivr followed by fadd of the 1e-4 offset.
    KStepBounds bounds;
    if (marginMove > 0.0f) {
        bounds.upward = marginMove / DkcotaWithDivisor + DkcotaStepOffset;
        bounds.downward = marginMove / DkcotaAgainstDivisor + DkcotaStepOffset;
    } else {
        bounds.upward = marginMove / -DkcotaAgainstDivisor + DkcotaStepOffset;
        bounds.downward = marginMove / -DkcotaWithDivisor + DkcotaStepOffset;
    }
    return bounds;
}

float dkcotaClampStep(float stepK, KStepBounds bounds)
{
    const float cap = stepK > 0.0f ? bounds.upward : bounds.downward;
    if (std::fabs(stepK) <= cap)
        return stepK;
    return stepK > 0.0f ? cap : -cap;
}

float mokktaApplyResidual(float residualK,
                          const float *ratePerK,
                          float *marginsPerConstraint,
                          int constraintCount)
{
    if (residualK == 0.0f || ratePerK == nullptr || marginsPerConstraint == nullptr)
        return 0.0f;

    // Which half of the constraint set can bind is decided by the direction of
    // travel, so the gate, the seed and the sense of the test all flip.
    const bool positive = residualK > 0.0f;
    const float gate = positive ? -MokktaRateGate : MokktaRateGate;
    float bound = positive ? -MokktaRatioSeed : MokktaRatioSeed;
    for (int i = 0; i < constraintCount; ++i) {
        const float rate = ratePerK[i];
        if (positive ? !(rate < gate) : !(rate > gate))
            continue;
        const float candidate = -marginsPerConstraint[i] / rate;
        if (positive ? candidate > bound : candidate < bound)
            bound = candidate;
    }

    // +0x262 / +0xd2 clamp against the 0.0 still held in %st, and +0x26d /
    // +0xdd leaves without touching anything when that clamp bites.
    bound = positive ? std::min(bound, 0.0f) : std::max(bound, 0.0f);
    if (bound == 0.0f)
        return 0.0f;

    const float applied = positive ? std::max(bound, -residualK)
                                   : std::min(bound, -residualK);
    for (int i = 0; i < constraintCount; ++i)
        marginsPerConstraint[i] += applied * ratePerK[i];
    return applied;
}

float refptaKTrial(float baseK,
                   float residualK,
                   KStepBounds bounds,
                   const float *ratePerK,
                   float *marginsPerConstraint,
                   int constraintCount)
{
    // The cap comes first: dkcota_ runs at balota_+0x2b76, before the call that
    // reaches mokkta_, so the ratio test never sees the raw residual.
    const float seeded = dkcotaClampStep(residualK, bounds);
    const float applied = mokktaApplyResidual(seeded, ratePerK, marginsPerConstraint,
                                              constraintCount);
    return baseK + seeded + applied;
}

} // namespace scap
