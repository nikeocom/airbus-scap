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

// GOT−0x2dac, used at feasta_+0x8b (AFM midpoint) and +0x24f / +0x6da
// (step scale and the 2*cc horizon cap). Not a 2 kg Newton floor.
inline constexpr float FeastHalf = 2.0f;
// feasta_$WEPRE at 0x6a6ca0. The +0x17c0 loop stops once 0xcc is below this.
inline constexpr float FeastWeightPrecisionKg = 100.0f;
// feasta_$MAXNBI: immediate $0xa and the 10.0 at GOT−0x2dbc in the cap.
inline constexpr int FeastDampHorizon = 10;
// feasta_$NBITMA at 0x6a6ca8. Outer counter in 0x30(%esp) stops here.
inline constexpr int FeastMaxOuterCount = 15;

// feasta_+0x8b: (rangeLo + rangeHi) / FeastHalf in single precision, then
// clamp to statta_[0] / statta_[1]. Replay of the TEST_1 opening trial:
// 37000 and 90000 → 63500, which is the first weight in that feasta_ loop.
float feastInitialWeightKg(float rangeLoKg, float rangeHiKg,
                           float clampLoKg, float clampHiKg);

// feasta_+0x24f: (weight − Wmin) / 2, the starting value of 0xcc(%esp).
float feastInitialStepScaleKg(float weightKg, float afmMinKg);

// Caps dwcata_'s step the way +0x6da does before W is advanced: remaining
// room to AFM max, then 2*stepScale*(horizon−iter)/horizon. Does not apply
// the unread fdivr through the c8/c4 envelope.
float feastDampedNewtonKg(float newtonKg, float weightKg, float afmMaxKg,
                          float stepScaleKg, int iteration);

// +0x17c0: keep going while 0xcc >= WEPRE and the outer counter is not
// NBITMA. outerCount is the value 0x30(%esp) holds after the addl $1 at
// +0x2eb.
bool feastKeepIterating(float stepScaleKg, int outerCount);

// sticta_+0xafa / +0xdbc: dwcata_ step is multiplied by GOT−0x2ce8 (0.95)
// then capped at remaining room to statta_[1]. Inner loop stops when the
// (relaxed) step is no larger than 0.001 of the abrata_ span, or after
// sticta_$MAXNBI (10) trial tocata_ calls. The earlier +0x3de site skips
// the 0.95 and uses 0.006 of the span instead.
inline constexpr float StictaNewtonRelax = 0.95f;
inline constexpr float StictaFineStopFraction = 0.001f;
inline constexpr float StictaCoarseStopFraction = 0.006f;
inline constexpr int StictaMaxInnerSteps = 10;

float stictaRelaxedNewtonKg(float newtonKg, float weightKg, float afmMaxKg);
bool stictaNewtonConverged(float newtonKg, float afmRangeKg, float fraction);

// balota_+0x126a / +0x33f7 after dwcata_: cap at remaining room to
// statta_[1], then test against 0.001 of the abrata_ span (GOT−0x30c8,
// same fraction as sticta_'s fine stop). A coarse step stays on the
// outer march; a fine one enters close-in. The second site then scales
// the surviving (coarse) step by 3/4 (GOT−0x30cc / GOT−0x30d0).
inline constexpr float BalotaFineStopFraction = 0.001f;
inline constexpr float BalotaThreeQuarterNumerator = 3.0f;
inline constexpr float BalotaThreeQuarterDenominator = 4.0f;
// GOT−0x30f0, same 0.95 as sticta_ but a different literal pool. Applied
// when methta_[0]==2; not an AFM-room cap of its own.
inline constexpr float BalotaNewtonRelax = 0.95f;
// balota_$WEPRE at 0x6a6b00. Divided by the 10.0 at GOT−0x3098 and handed
// to ficota_ when methta_[0] is not 2.
inline constexpr float BalotaWeightPrecisionKg = 100.0f;
inline constexpr float BalotaFicotaTen = 10.0f;
// balota_$MAXNBI at 0x6a6af8. Outer counter in 0xe4(%esp); jle keeps going.
inline constexpr int BalotaMaxOuterCount = 40;

float balotaCappedNewtonKg(float newtonKg, float weightKg, float afmMaxKg);
bool balotaNewtonIsFine(float newtonKg, float afmRangeKg);
float balotaThreeQuarterNewtonKg(float newtonKg);
float balotaFicotaToleranceKg();
bool balotaKeepIterating(int outerCount);

// dkcota_ at 0x2e19d8, called once per balota_ inner iteration at +0x2b76.
// Threshold 0.0 and offset 1e-4 at GOT−0x21b4 / −0x21b8; the divisors 4, 2,
// −2 and −4 at GOT−0x21c4 / −0x21c8 / −0x21bc / −0x21c0. Unlike dk1ta_, this
// is the limiter the fixtures actually run.
inline constexpr float DkcotaStepOffset = 1.0e-4f;
inline constexpr float DkcotaAgainstDivisor = 2.0f;
inline constexpr float DkcotaWithDivisor = 4.0f;

// Largest K move permitted in each direction. Both are positive.
struct KStepBounds {
    float upward = DkcotaStepOffset;
    float downward = DkcotaStepOffset;
};

// Size the trust region from how far a constraint margin moved on the previous
// iteration — lik2ta_'s two margin arguments, differenced. There is twice as
// much room against that move's sign as with it, which is what lets the K
// search reverse but not run away.
KStepBounds dkcotaStepBounds(float marginMove);

// Apply the bound the step's own direction selects.
float dkcotaClampStep(float stepK, KStepBounds bounds);

// mokkta_ at 0x2e072c, reached from balota_ through refpta_ once per inner
// iteration. It runs twice per call, once for each K, over a margin vector the
// two halves share — the second sees what the first left behind.
//
// Rate gate and ratio seed come from GOT−0x2228 / −0x2224 for a positive
// residual and GOT−0x2230 / −0x222c for a negative one. The 0.0 at
// GOT−0x2220 is pushed once and stays on the x87 stack for both halves.
inline constexpr float MokktaRateGate = 1.0e-10f;
inline constexpr float MokktaRatioSeed = 1.0e10f;

// Take a ratio test over the constraints and remove as much of a K residual as
// they allow, marching the margins along their sensitivities in place.
//
// The change returned always *opposes* residualK: the argument is an amount to
// undo, not a move to make, which is why dkcota_ caps it beforehand. Returns
// zero and leaves the margins alone when the ratio test finds no room.
// constraintCount is block[0x1c], which the original re-reads on entry and
// which is not the same on every call.
float mokktaApplyResidual(float residualK,
                          const float *ratePerK,
                          float *marginsPerConstraint,
                          int constraintCount);

// One K through balota_'s inner step, as refpta_ composes it at balota_+0x1ad9.
// refpta_ takes 21 arguments, of which slots 9-12 are dkcota_'s caps grouped by
// direction and 18-21 the same four grouped by variable; it seeds the
// accumulator with the clamped residual and lets mokkta_ eat into it.
//
// baseK is the K the outer step started from, not the last trial. It resets to
// K1MAX between passes, which is the whole reason the printed K1 run comes out
// non-monotone. Reproduces nine of the ten traced trials on TEST_4 for both K1
// and K2; the tenth is the first call, whose accumulator the original does not
// seed from the residual.
float refptaKTrial(float baseK,
                   float residualK,
                   KStepBounds bounds,
                   const float *ratePerK,
                   float *marginsPerConstraint,
                   int constraintCount);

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
