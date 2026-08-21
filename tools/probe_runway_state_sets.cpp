// Scratch diagnostic: the accelerate-stop groups in some precalc banks carry
// two complete sets of networks. This asks which set reproduces the value the
// original stored, for each fixture, so the rule that picks a set can be
// checked rather than assumed.
//
// Not part of the shipped build.
#include "scap/Atmosphere.h"
#include "scap/PrecalcNetwork.h"

#include <cstdio>
#include <unordered_map>

using namespace scap;

namespace {

struct Case {
    const char *name;
    double runwayState;   // POPT(14)
    double qnhHpa, elevationFt, oatC, headwindKt, slopePercent;
    double configCode, packsInput, antiIceInput, obstacleM;
    double weightKg, v2VsRatio, v1VrRatio;
    double asdEngineOut, asdAllEngine;   // what the original stored, codes 17 and 18
    double asdaM;                        // RWYD(4)
};

std::unordered_map<int, double> inputsFor(const Case &c)
{
    const double pressureAltM = pressureAltitudeM(c.qnhHpa * 100.0, c.elevationFt * 0.3048);
    std::unordered_map<int, double> in;
    in[2] = c.configCode;
    in[3] = c.oatC - (15.0 - 0.0065 * pressureAltM);
    in[4] = pressureAltM;
    in[5] = -c.headwindKt * 0.514444;
    in[6] = c.slopePercent / 100.0;
    in[7] = c.weightKg;
    in[8] = c.v1VrRatio;
    in[9] = c.v2VsRatio;
    in[11] = c.obstacleM;
    in[12] = c.obstacleM;
    in[14] = c.antiIceInput;
    in[16] = c.packsInput;
    in[30] = 1.0;
    in[31] = 1.0;
    in[32] = 0.0;
    return in;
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

    const Case cases[] = {
        {"TEST_1", 0, 1019, 621, 15, -2, -0.030, 2.0, 2.0, 1.0, 1785,
         78755.359, 1.1755266, 1.0, 2961.191, 2867.688, 3700},
        {"TEST_2", 1, 1001, 4941, -5, 4, 0.560, 2.0, 1.0, 3.0, 364,
         74012.47, 1.1432450, 0.98444802, 3185.752, 2995.368, 3220},
        {"TEST_3", 5, 990, -75, -23, 4, -0.320, 3.0, 1.0, 3.0, 1364,
         76566.55, 1.1650100, 0.85977739, 2219.900, 2057.109, 2220},
        {"TEST_4", 1, 960, 1463, 44, -15, -1.0, 4.0, 2.0, 1.0, 1678,
         49740.32, 1.2071048, 0.96894759, 2495.345, 2277.021, 2500},
    };

    const PrecalcGroup *group = bank.groupByCode(17);
    std::printf("group 17 carries %d set(s) of %d networks\n\n",
                group ? group->setCount : 0, group ? group->networksPerSet() : 0);

    std::printf("%-8s %6s %6s %10s %10s %10s %10s\n",
                "case", "POPT14", "code", "original", "set 0", "set 1", "declared");
    for (const Case &c : cases) {
        std::unordered_map<int, double> in = inputsFor(c);
        bool ok = false;
        const double gradient = bank.evaluateGroup(22, in, &ok);
        in[29] = ok ? gradient : 0.024;

        for (const int code : {17, 18}) {
            const double original = code == 17 ? c.asdEngineOut : c.asdAllEngine;
            bool ok0 = false;
            bool ok1 = false;
            const double set0 = bank.evaluateGroup(code, in, &ok0, NeuralActivation::SoftSign, 0);
            const double set1 = bank.evaluateGroup(code, in, &ok1, NeuralActivation::SoftSign, 1);
            std::printf("%-8s %6.0f %6d %10.3f %10.3f %10.3f %10.0f",
                        code == 17 ? c.name : "", code == 17 ? c.runwayState : 0.0 / 0.0,
                        code, original, set0, set1, code == 17 ? c.asdaM : 0.0 / 0.0);
            const double miss0 = 100.0 * (set0 - original) / original;
            const double miss1 = 100.0 * (set1 - original) / original;
            std::printf("   set0 %+7.2f%%  set1 %+7.2f%%   closer: %s\n", miss0, miss1,
                        std::abs(miss0) <= std::abs(miss1) ? "set 0" : "set 1");
        }
    }
    return 0;
}
