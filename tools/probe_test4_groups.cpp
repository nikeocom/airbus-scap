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

void withGradient(const PrecalcBank &bank, std::unordered_map<int, double> &in)
{
    bool ok = false;
    const double gradient = bank.evaluateGroup(22, in, &ok);
    in[29] = ok ? gradient : 0.024;
}

void report(const PrecalcBank &bank, const Case &c)
{
    std::unordered_map<int, double> in = inputsFor(c, c.weightKg, c.v1VrRatio);
    withGradient(bank, in);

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
        const double ours = bank.evaluateGroup(r.code, in, &ok);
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
        withGradient(bank, in);
        bool ok = false;
        const double asd = bank.evaluateGroup(17, in, &ok);
        std::printf("    V1/VR %.3f -> %10.3f%s\n", ratio, asd,
                    std::fabs(ratio - c.v1VrRatio) < 0.011 ? "   <- the original's ratio" : "");
    }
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
                        2300.980, 2622.559, 2172.883, 2190.206, 2961.191, 2867.688};
    const Case test4 = {"TEST_4", 960.0, 1463.0, 44.0, -15.0, -1.0, 4.0, 1678.0,
                        49740.32, 1.2071048, 0.96894759,
                        1354.581, 1354.601, 1233.738, 1284.961, 2499.351, 2280.832};

    report(bank, test1);
    report(bank, test4);
    sweepV1Vr(bank, test4);
    return 0;
}
