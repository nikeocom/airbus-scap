// Scratch diagnostic: hunt for the Vmcg the traced constraint slots imply.
//
// On TEST_4 siopta_$TABOPT slot 17 holds -54.3893 m/s against a limit of
// -54.3842, which reads as Vef against Vmcg, so Vmcg is 54.3842 m/s
// (105.714 kt). Slots 7 and 8 name a Vmca of 107.82 kt, which FPVMCA supplies.
// Vmcg has no .tod label, so this asks whether the precalc bank carries it, by
// evaluating every group at TEST_4's converged point and reporting whatever
// lands near the wanted speed.
//
// Not part of the shipped build.
#include "scap/Atmosphere.h"
#include "scap/PrecalcNetwork.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_map>
#include <vector>

using namespace scap;

namespace {

constexpr double kWantedVmcgMs = 54.3842;
constexpr double kKnots = 1.0 / 0.514444;

int blockFor(const PrecalcBank &bank, int groupCode, int conditionCode)
{
    const PrecalcGroup *group = bank.groupByCode(groupCode);
    if (group == nullptr || conditionCode <= 0)
        return 0;
    const int block = group->blockForConditionCode(conditionCode);
    return block >= 0 ? block : 0;
}

// TEST_4 at its converged point: 49739.844 kg, V1/VR 0.96894759, V2/Vs 1.2071048.
std::unordered_map<int, double> test4Inputs(const PrecalcBank &bank, double weightKg)
{
    const double pressureAltM = pressureAltitudeM(960.0 * 100.0, 1463.0 * 0.3048);
    std::unordered_map<int, double> in;
    in[2] = 4.0;                                     // CONF 4
    in[3] = 44.0 - (15.0 - 0.0065 * pressureAltM);   // ISA deviation
    in[4] = pressureAltM;
    in[5] = 15.0 * 0.514444;                         // XMET(2) -15 is a tailwind
    in[6] = -0.01;                                   // slope
    in[7] = weightKg;
    in[8] = 0.96894759;
    in[9] = 1.2071048;
    in[11] = 1678.0;
    in[12] = 1678.0;
    in[14] = 1.0;
    in[16] = 2.0;
    in[30] = 1.0;
    in[31] = 1.0;
    in[32] = 0.0;
    bool ok = false;
    const double gradient = bank.evaluateGroup(22, in, &ok, NeuralActivation::SoftSign,
                                               blockFor(bank, 22, 2));
    in[29] = ok ? gradient : 0.024;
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

    std::printf("looking for %.4f m/s (%.3f kt) at TEST_4's converged point\n\n", kWantedVmcgMs,
                kWantedVmcgMs * kKnots);

    const std::unordered_map<int, double> in = test4Inputs(bank, 49739.844);
    std::printf("%6s %12s %12s %11s\n", "group", "m/s", "knots", "miss vs Vmcg");
    std::vector<std::pair<double, int>> ranked;
    for (const PrecalcGroup &group : bank.groups) {
        if (group.outputKind() != PrecalcOutputKind::Speed)
            continue;
        bool ok = false;
        const double value = bank.evaluateGroup(group.code, in, &ok, NeuralActivation::SoftSign,
                                                blockFor(bank, group.code, 2));
        if (!ok)
            continue;
        std::printf("%6d %12.4f %12.3f %+11.4f\n", group.code, value, value * kKnots,
                    value - kWantedVmcgMs);
        ranked.push_back({std::fabs(value - kWantedVmcgMs), group.code});
    }
    std::sort(ranked.begin(), ranked.end());
    if (!ranked.empty())
        std::printf("\nclosest group is %d, off by %.4f m/s\n", ranked.front().second,
                    ranked.front().first);

    // Vmcg should barely move with weight, unlike every take-off speed. Sweeping
    // it separates a genuine control speed from a weight-driven one.
    std::printf("\nhow each speed group moves over 20 tonnes of weight:\n");
    std::printf("%6s %12s %12s %12s\n", "group", "at 45 t", "at 65 t", "change");
    for (const PrecalcGroup &group : bank.groups) {
        if (group.outputKind() != PrecalcOutputKind::Speed)
            continue;
        bool okLow = false;
        bool okHigh = false;
        const auto low = test4Inputs(bank, 45000.0);
        const auto high = test4Inputs(bank, 65000.0);
        const double atLow = bank.evaluateGroup(group.code, low, &okLow,
                                                NeuralActivation::SoftSign,
                                                blockFor(bank, group.code, 2));
        const double atHigh = bank.evaluateGroup(group.code, high, &okHigh,
                                                 NeuralActivation::SoftSign,
                                                 blockFor(bank, group.code, 2));
        if (!okLow || !okHigh)
            continue;
        std::printf("%6d %12.4f %12.4f %+12.4f%s\n", group.code, atLow, atHigh, atHigh - atLow,
                    std::fabs(atHigh - atLow) < 0.5 ? "   <- barely moves" : "");
    }
    return 0;
}
