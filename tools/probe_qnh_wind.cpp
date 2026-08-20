// One-off: how groups 12/17/21/22 respond to QNH and wind at TEST_1 geometry.
#include "scap/PrecalcNetwork.h"
#include "scap/WeightLimitSolver.h"

#include <cmath>
#include <cstdio>
#include <unordered_map>

using namespace scap;

static std::unordered_map<int, double> inputs(double oatC, double elevFt, double qnh,
                                              double xmet2Kt, double weightKg, double v2vs)
{
    const double paFt = elevFt + 145366.45 * (1.0 - std::pow(qnh / 1013.25, 0.190284));
    const double paM = paFt * 0.3048;
    const double isaDev = oatC - (15.0 - 0.0065 * paM);
    std::unordered_map<int, double> in;
    in[2] = 2.0;
    in[3] = isaDev;
    in[4] = paM;
    in[5] = -xmet2Kt * 0.514444;
    in[6] = -0.0003;
    in[7] = weightKg;
    in[8] = 1.0;
    in[9] = v2vs;
    in[14] = 1.0;
    in[16] = 2.0;
    in[29] = 0.0259;
    return in;
}

static double solveGroup(const PrecalcBank &bank, int group, double target,
                         double oatC, double elevFt, double qnh, double xmet2Kt, double v2vs)
{
    WeightRootProblem p;
    p.lowerWeightKg = 37000;
    p.upperWeightKg = 90000;
    p.targetValue = target;
    p.valueAtWeight = [&](double w) {
        bool ok = false;
        const double v = bank.evaluateGroup(group, inputs(oatC, elevFt, qnh, xmet2Kt, w, v2vs), &ok);
        return ok ? v : std::numeric_limits<double>::quiet_NaN();
    };
    return WeightLimitSolver().solve(p);
}

int main()
{
    PrecalcNetworkLoader loader;
    const auto loaded = loader.loadFile("Data/xe214g02.pre");
    if (!loaded.ok) {
        std::fprintf(stderr, "load failed\n");
        return 1;
    }
    const PrecalcBank &bank = loaded.bank;
    const double elev = 621.0;
    const double oat = 15.0;
    const double wFix = 84829.0;
    const double v2vs = 1.1755;

    std::printf("== group output at W=%.0f vs QNH (wind=-2) ==\n", wFix);
    std::printf("%6s %8s %8s %8s %8s %8s %8s\n", "QNH", "PA_m", "ISA", "g12", "g17", "g21", "g22");
    for (double qnh : {960.0, 990.0, 1013.0, 1019.0, 1030.0, 1058.0}) {
        auto in = inputs(oat, elev, qnh, -2.0, wFix, v2vs);
        bool ok = false;
        const double g12 = bank.evaluateGroup(12, in, &ok);
        const double g17 = bank.evaluateGroup(17, in, &ok);
        const double g21 = bank.evaluateGroup(21, in, &ok);
        const double g22 = bank.evaluateGroup(22, in, &ok);
        std::printf("%6.0f %8.2f %8.3f %8.1f %8.1f %8.4f %8.4f\n",
                    qnh, in[4], in[3], g12, g17, g21, g22);
    }

    std::printf("\n== solved weight vs QNH (g12->4100, g17->3700) ==\n");
    std::printf("%6s %10s %10s\n", "QNH", "W12", "W17");
    for (double qnh : {960.0, 990.0, 1013.0, 1019.0, 1030.0, 1058.0}) {
        const double w12 = solveGroup(bank, 12, 4100.0, oat, elev, qnh, -2.0, v2vs);
        const double w17 = solveGroup(bank, 17, 3700.0, oat, elev, qnh, -2.0, v2vs);
        std::printf("%6.0f %10.1f %10.1f\n", qnh, w12, w17);
    }

    std::printf("\n== group output at W=%.0f vs XMET2 (QNH=1019) ==\n", wFix);
    std::printf("%8s %8s %8s %8s %8s %8s\n", "XMET2", "c5_ms", "g12", "g17", "g21", "g22");
    for (double wind : {15.0, 7.0, 0.0, -2.0, -7.0, -15.0}) {
        auto in = inputs(oat, elev, 1019.0, wind, wFix, v2vs);
        bool ok = false;
        const double g12 = bank.evaluateGroup(12, in, &ok);
        const double g17 = bank.evaluateGroup(17, in, &ok);
        const double g21 = bank.evaluateGroup(21, in, &ok);
        const double g22 = bank.evaluateGroup(22, in, &ok);
        std::printf("%8.1f %8.3f %8.1f %8.1f %8.4f %8.4f\n",
                    wind, in[5], g12, g17, g21, g22);
    }

    std::printf("\n== solved weight vs XMET2 ==\n");
    std::printf("%8s %10s %10s\n", "XMET2", "W12", "W17");
    for (double wind : {15.0, 7.0, 0.0, -2.0, -7.0, -15.0}) {
        const double w12 = solveGroup(bank, 12, 4100.0, oat, elev, 1019.0, wind, v2vs);
        const double w17 = solveGroup(bank, 17, 3700.0, oat, elev, 1019.0, wind, v2vs);
        std::printf("%8.1f %10.1f %10.1f\n", wind, w12, w17);
    }

    // TEST_4-like: T=44, wind=-15, QNH 960 vs 1013. Unknown runway; reuse TEST_1 geometry.
    std::printf("\n== hot+tailwind QNH (T=44, XMET2=-15, TEST_1 geometry) ==\n");
    for (double qnh : {960.0, 1013.0}) {
        const double w12 = solveGroup(bank, 12, 4100.0, 44.0, elev, qnh, -15.0, v2vs);
        const double w17 = solveGroup(bank, 17, 3700.0, 44.0, elev, qnh, -15.0, v2vs);
        auto in = inputs(44.0, elev, qnh, -15.0, wFix, v2vs);
        std::printf("QNH=%.0f ISA=%.2f PA=%.1f W12=%.1f W17=%.1f\n", qnh, in[3], in[4], w12, w17);
    }
    return 0;
}
