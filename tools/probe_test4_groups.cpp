// Scratch diagnostic: evaluate the precalc groups that carry the take-off
// distances and set them beside the values traced out of the original at the
// same weight. TEST_1 acts as the control, since the engine already reproduces
// that case; TEST_4 is the one that misses.
//
// Also sweeps the V1/VR input, which the engine currently pins to the declared
// maximum rather than the ratio the original settles on.
//
// Not part of the shipped build.
#include "scap/Atmosphere.h"
#include "scap/PrecalcNetwork.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <vector>

using namespace scap;

namespace {

struct Case {
    const char *name;
    double qnhHpa;
    double elevationFt;
    double oatC;
    double headwindKt;   // XMET(2), negative for a tailwind
    double slopePercent;
    double configCode;
    double obstacleM;
    double weightKg;
    double v2VsRatio;
    double v1VrRatio;
    // What the original stored at that weight, from a traced run.
    double tocAllEngine, tocEngineOut;   // codes 11, 12
    double torAllEngine, torEngineOut;   // codes 13, 14
    double asdEngineOut, asdAllEngine;   // codes 17, 18
    int conditionCode;                   // from POPT(14): 0 -> 1, 1 -> 2
};

std::unordered_map<int, double> inputsFor(const Case &c, double weightKg, double v1Vr)
{
    const double pressureAltM = pressureAltitudeM(c.qnhHpa * 100.0, c.elevationFt * 0.3048);
    std::unordered_map<int, double> in;
    in[2] = c.configCode;
    in[3] = c.oatC - (15.0 - 0.0065 * pressureAltM);
    in[4] = pressureAltM;
    in[5] = -c.headwindKt * 0.514444;
    in[6] = c.slopePercent / 100.0;
    in[7] = weightKg;
    in[8] = v1Vr;
    in[9] = c.v2VsRatio;
    in[11] = c.obstacleM;
    in[12] = c.obstacleM;
    in[14] = 1.0;
    in[16] = 2.0;
    in[30] = 1.0;
    in[31] = 1.0;
    in[32] = 0.0;
    return in;
}

// POPT(14) names the runway state, and the engine turns it into the condition
// code that picks a group's block of networks: 0 -> 1, 1 -> 2. Evaluating
// TEST_4's wet case against the dry block understates its distances by a third.
int blockFor(const PrecalcBank &bank, int groupCode, int conditionCode)
{
    const PrecalcGroup *group = bank.groupByCode(groupCode);
    if (group == nullptr || conditionCode <= 0)
        return 0;
    const int block = group->blockForConditionCode(conditionCode);
    return block >= 0 ? block : 0;
}

void withGradient(const PrecalcBank &bank, std::unordered_map<int, double> &in, int conditionCode)
{
    bool ok = false;
    const double gradient = bank.evaluateGroup(22, in, &ok, NeuralActivation::SoftSign,
                                               blockFor(bank, 22, conditionCode));
    in[29] = ok ? gradient : 0.024;
}

void report(const PrecalcBank &bank, const Case &c)
{
    std::unordered_map<int, double> in = inputsFor(c, c.weightKg, c.v1VrRatio);
    withGradient(bank, in, c.conditionCode);

    const struct {
        int code;
        double traced;
        const char *what;
    } rows[] = {
        {11, c.tocAllEngine, "TOD all engine"}, {12, c.tocEngineOut, "TOD engine out"},
        {13, c.torAllEngine, "TOR all engine"}, {14, c.torEngineOut, "TOR engine out"},
        {17, c.asdEngineOut, "ASD engine out"}, {18, c.asdAllEngine, "ASD all engine"},
    };

    std::printf("\n=== %s at %.2f kg, V2/VS %.5f, V1/VR %.5f ===\n",
                c.name, c.weightKg, c.v2VsRatio, c.v1VrRatio);
    std::printf("%5s  %-16s %11s %11s %11s %8s\n",
                "code", "quantity", "original", "ours", "difference", "off by");
    for (const auto &r : rows) {
        bool ok = false;
        const double ours = bank.evaluateGroup(r.code, in, &ok, NeuralActivation::SoftSign,
                                               blockFor(bank, r.code, c.conditionCode));
        if (!ok) {
            std::printf("%5d  %-16s %11.3f %11s\n", r.code, r.what, r.traced, "absent");
            continue;
        }
        std::printf("%5d  %-16s %11.3f %11.3f %+11.3f %7.2f%%\n", r.code, r.what, r.traced,
                    ours, ours - r.traced, 100.0 * (ours - r.traced) / r.traced);
    }
}

void sweepV1Vr(const PrecalcBank &bank, const Case &c)
{
    std::printf("\n  how the accelerate-stop distance responds to V1/VR (%s):\n", c.name);
    for (double ratio = 0.84; ratio <= 1.0001; ratio += 0.02) {
        std::unordered_map<int, double> in = inputsFor(c, c.weightKg, ratio);
        withGradient(bank, in, c.conditionCode);
        bool ok = false;
        const double asd = bank.evaluateGroup(17, in, &ok, NeuralActivation::SoftSign,
                                              blockFor(bank, 17, c.conditionCode));
        std::printf("    V1/VR %.3f -> %10.3f%s\n", ratio, asd,
                    std::fabs(ratio - c.v1VrRatio) < 0.011 ? "   <- the original's ratio" : "");
    }
}

double groupAt(const PrecalcBank &bank, const Case &c, int code, double weightKg, double v1Vr)
{
    std::unordered_map<int, double> in = inputsFor(c, weightKg, v1Vr);
    withGradient(bank, in, c.conditionCode);
    bool ok = false;
    const double value = bank.evaluateGroup(code, in, &ok, NeuralActivation::SoftSign,
                                            blockFor(bank, code, c.conditionCode));
    return ok ? value : std::nan("");
}

// The ratio at which a group's output reaches a declared distance, by bisection
// over the deck's V1/VR window. Accelerate-stop grows with the ratio and the
// take-off distances shrink, so `rising` says which way to step.
double ratioAtDistance(const PrecalcBank &bank, const Case &c, int code, double weightKg,
                       double declared, bool rising)
{
    double lo = 0.84;
    double hi = 1.0;
    const double atLo = groupAt(bank, c, code, weightKg, lo);
    const double atHi = groupAt(bank, c, code, weightKg, hi);
    if (std::isnan(atLo) || std::isnan(atHi))
        return std::nan("");
    if ((declared - atLo) * (declared - atHi) > 0.0)
        return declared > std::max(atLo, atHi) ? (rising ? hi : lo) : (rising ? lo : hi);
    for (int step = 0; step < 60; ++step) {
        const double mid = 0.5 * (lo + hi);
        const bool below = groupAt(bank, c, code, weightKg, mid) < declared;
        if (below == rising)
            lo = mid;
        else
            hi = mid;
    }
    return 0.5 * (lo + hi);
}

// If the printed pair is the band of feasible ratios, then at the reported
// weight the accelerate-stop ceiling and the take-off distance floor should sit
// on top of each other, at the printed ratio.
void bandAcrossWeight(const PrecalcBank &bank, const Case &c, double asda, double toda,
                      double tora)
{
    std::printf("\n  where the feasible V1/VR band closes (%s, ASDA %.0f, TODA %.0f, TORA %.0f):\n",
                c.name, asda, toda, tora);
    std::printf("    %10s %12s %12s %12s %10s\n", "weight", "ASD ceiling", "TOD floor",
                "TOR floor", "band");
    for (double weight = c.weightKg - 6000.0; weight <= c.weightKg + 6000.1; weight += 1000.0) {
        const double ceiling = ratioAtDistance(bank, c, 17, weight, asda, true);
        const double todFloor = ratioAtDistance(bank, c, 12, weight, toda, false);
        const double torFloor = ratioAtDistance(bank, c, 14, weight, tora, false);
        const double floor = std::max(todFloor, torFloor);
        std::printf("    %10.1f %12.5f %12.5f %12.5f %10.5f%s\n", weight, ceiling, todFloor,
                    torFloor, ceiling - floor,
                    std::fabs(weight - c.weightKg) < 500.0 ? "   <- reported weight" : "");
    }
    std::printf("    the report prints %.5f at %.1f kg\n", c.v1VrRatio, c.weightKg);
}

double weightAtDistance(const PrecalcBank &bank, const Case &c, int code, double v1Vr,
                        double declared)
{
    double lo = 37000.0;
    double hi = 90000.0;
    for (int step = 0; step < 60; ++step) {
        const double mid = 0.5 * (lo + hi);
        if (groupAt(bank, c, code, mid, v1Vr) < declared)
            lo = mid;
        else
            hi = mid;
    }
    return 0.5 * (lo + hi);
}

// The original runs siopta_ four times on TEST_4, starting from K1MAX, and the
// last two agree. If the printed ratio is the accelerate-stop ceiling and the
// printed weight is where that distance reaches ASDA, then alternating the two
// solves should walk the same path and stop in the same place.
void fixedPoint(const PrecalcBank &bank, const Case &c, double asda)
{
    std::printf("\n  alternating the two solves from K1MAX (%s, ASDA %.0f):\n", c.name, asda);
    double ratio = 1.0;
    for (int pass = 1; pass <= 6; ++pass) {
        const double weight = weightAtDistance(bank, c, 17, ratio, asda);
        const double next = ratioAtDistance(bank, c, 17, weight, asda, true);
        std::printf("    pass %d  K1 %.6f -> weight %9.1f -> K1 %.6f\n", pass, ratio, weight, next);
        if (std::fabs(next - ratio) < 1e-6)
            break;
        ratio = next;
    }
    std::printf("    the report has %.6f at %.1f kg\n", c.v1VrRatio, c.weightKg);
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <bank.pre>\n", argv[0]);
        return 2;
    }
    PrecalcNetworkLoader loader;
    const auto loaded = loader.loadFile(argv[1]);
    if (!loaded.ok) {
        std::fprintf(stderr, "load failed\n");
        return 1;
    }
    const PrecalcBank &bank = loaded.bank;

    const Case test1 = {"TEST_1", 1019.0, 621.0, 15.0, -2.0, -0.030, 2.0, 1785.0,
                        78755.359, 1.1755266, 1.0,
                        2300.980, 2622.559, 2172.883, 2190.206, 2961.191, 2867.688, 1};
    const Case test4 = {"TEST_4", 960.0, 1463.0, 44.0, -15.0, -1.0, 4.0, 1678.0,
                        49740.32, 1.2071048, 0.96894759,
                        1354.581, 1354.601, 1233.738, 1284.961, 2499.351, 2280.832, 2};

    report(bank, test1);
    report(bank, test4);
    sweepV1Vr(bank, test4);
    // TEST_4 declares RWYD(3) 2220 TORA, RWYD(4) 2500 ASDA, RWYD(5) 2220 TODA.
    bandAcrossWeight(bank, test4, 2500.0, 2220.0, 2220.0);
    // TEST_1 under DLL declares 3700 TORA and 4100 TODA, with ASDA 4100.
    bandAcrossWeight(bank, test1, 4100.0, 4100.0, 3700.0);
    fixedPoint(bank, test4, 2500.0);
    fixedPoint(bank, test1, 4100.0);
    return 0;
}
