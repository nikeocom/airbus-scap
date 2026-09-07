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

// How close one constraint sits to its bound, the way molita_ measures it. The
// priority walk needs this per position and the obstacle scan needs it too, so
// it lives here rather than inside either.
double closeness(double margin, double bound, int position)
{
    if (std::fabs(bound) < SmallestUsableBound) {
        return std::fabs(position == 11 ? toSingle(margin * ScaleAtPosition11)
                                        : toSingle(margin / FallbackDivisor));
    }
    if (position == 39 || position == 41)
        return std::fabs(toSingle(margin / FallbackDivisor));
    return std::fabs(toSingle(margin / bound));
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
    for (int position = 1; position <= last; ++position)
        relative[position - 1] = closeness(margins[position - 1], bounds[position - 1], position);
    return relative;
}

int obstacleSeed(const double *margins, const double *bounds, int constraintCount)
{
    if (margins == nullptr || bounds == nullptr)
        return 0;

    int tightest = 0;
    double best = 0.0;
    for (int position = FirstObstacleConstraint; position <= constraintCount; ++position) {
        const double margin = margins[position - 1];
        const double bound = bounds[position - 1];
        // The band is as long as the deck has obstacles; the rest is untouched.
        if (margin == 0.0 && bound == 0.0)
            continue;
        const double value = closeness(margin, bound, position);
        if (tightest == 0 || value < best) {
            tightest = position;
            best = value;
        }
    }
    return tightest != 0 && best < CloseThreshold ? tightest : 0;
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

int reportedLimitationCode(int constraint)
{
    // Read out of the block the original addresses through GOT slot 0x34c4 at
    // offset 0x4e0, which is where scapta_ indexes it by constraint position.
    // Position 0 is unused, as the vector is 1-based.
    static const int printedCode[] = {
        0,  0,  0,  2,  21, 10, 10, 13, 13, 30, 0,  14, 15, 6,
        5,  12, 12, 9,  3,  20, 22, 23, 17, 18, 27, 16, 0,  0,
        0,  99, 99, 31, 31, 31, 29, 32, 33, 34, 37, 35, 38, 36,
        53, 52, 19,
    };
    constexpr int count = static_cast<int>(sizeof printedCode / sizeof *printedCode);

    if (constraint < 1)
        return 0;
    if (constraint >= FirstObstacleConstraint)
        return 19;
    if (constraint >= count)
        return 0;
    return printedCode[constraint];
}

TakeoffWeightReport reportTakeoffWeights(float lastPass1Kg,
                                         int lastPass1Constraint,
                                         float firstPass2Kg)
{
    // Replay of siop4.trace against TEST_1–3's earlier siopta_ tables:
    // the last pass-1 filing is MTOW on every deck; the first pass-2 is
    // the complementary structural limit. Copying MTOW onto FLLW or OBS
    // follows the printed code of that last pass-1 slot.
    TakeoffWeightReport report;
    report.mtowKg = lastPass1Kg;
    report.fieldLengthLimitedKg = firstPass2Kg;
    report.obstacleLimitedKg = firstPass2Kg;
    const int printed = reportedLimitationCode(lastPass1Constraint);
    if (printed == 6)
        report.fieldLengthLimitedKg = lastPass1Kg;
    else if (printed == 19)
        report.obstacleLimitedKg = lastPass1Kg;
    return report;
}

float obstacleClearanceExtraMetres(float screenHeightFt)
{
    // incota_ subtracts Z15FT from the screen height gshepe_ returned, takes
    // fabs, and compares to 1e-8. On a 15 ft screen that difference is zero
    // and M20FT is loaded; otherwise the extra is the neighbouring zero
    // literal. POPT(9) is in feet, gshepe_ hands metres, 0.3048 is the factor
    // that makes 15 ft bit-identical to Z15FT in single precision.
    const float screenM = toSingle(screenHeightFt * 0.3048f);
    if (std::fabs(screenM - ScreenHeight15FtMetres) < ScreenHeightCompareEps)
        return ScreenHeight20FtMetres;
    return 0.0f;
}

float obstacleClearanceBoundMetres(float screenHeightFt, float primaryM)
{
    // incota_ fadds extra onto obstta_+0x25c, fsts that at calcta_+0xac,
    // then adds the PRECHK strip. The slope term that sits between those
    // two stores is idle when calcta_+0x1c0 is 0, as on TEST_1 / TEST_4.
    const float extraPlusBase =
        toSingle(obstacleClearanceExtraMetres(screenHeightFt) + primaryM);
    return toSingle(extraPlusBase + ObstaclePrecheckMetres);
}

int obstacleClearanceIndobs(float clearanceHeightFt)
{
    // sidtsa_ converts POPT(10) through cofsun_(3, …) and equasa_ against
    // the integers 15 and 35. The decks store those two values in feet, so
    // the compare is on the whole-foot number, not on a metre conversion.
    const int feet = static_cast<int>(std::lround(clearanceHeightFt));
    if (feet == 15)
        return ObstacleClearanceIndobs15Ft;
    if (feet == 35)
        return ObstacleClearanceIndobs35Ft;
    return 0;
}

ObstacleHeightPair obstacleHeightPair(int pairSelector, int indobs)
{
    // gemrre_ copies MARTAB(4,6) or MARTAB(5,7). After setrre_ those slots
    // are 35/50 ft or 15/30 ft in metres. INDOBS 2/3 then overwrites the
    // primary through cotsun_ and restores the same delta onto the secondary.
    ObstacleHeightPair pair;
    if (pairSelector == 1) {
        pair.primaryM = ScreenHeight35FtMetres;
        pair.secondaryM = ScreenHeight50FtMetres;
    } else {
        pair.primaryM = ScreenHeight15FtMetres;
        pair.secondaryM = ScreenHeight30FtMetres;
    }
    if (indobs != ObstacleClearanceIndobs15Ft &&
        indobs != ObstacleClearanceIndobs35Ft)
        return pair;

    const float delta = toSingle(pair.secondaryM - pair.primaryM);
    pair.primaryM = (indobs == ObstacleClearanceIndobs35Ft)
                        ? ScreenHeight35FtMetres
                        : ScreenHeight15FtMetres;
    pair.secondaryM = toSingle(delta + pair.primaryM);
    return pair;
}

} // namespace scap
