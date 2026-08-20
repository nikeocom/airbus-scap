// Test whether the golden field-length-limited weights are explained by a
// physical balanced-field relation driven by the real EDAS thrust / CLmax
// tables, instead of the fitted elevation polynomial in ScapEngine.
//
// Reduced-form hypothesis:
//   W_field = C * sqrt( L_eff * rho * CLmax * F_net_total )
// If the structure is right, C is nearly constant across the reference cases.
#include "scap/AeroLabelTable.h"

#include <cmath>
#include <cstdio>

using namespace scap;

namespace {

constexpr double kFeetToMetres = 0.3048;
constexpr double kKnotsToMetresPerSecond = 0.514444;
constexpr double kGravity = 9.80665;
constexpr double kRho0 = 1.225;
constexpr double kWingAreaM2 = 122.6;

double pressureAltitudeFt(double elevationFt, double qnhHpa)
{
    return elevationFt + 145366.45 * (1.0 - std::pow(qnhHpa / 1013.25, 0.190284));
}

double densityKgM3(double pressureAltitudeFtValue, double oatC)
{
    const double hM = pressureAltitudeFtValue * kFeetToMetres;
    const double pressurePa = 101325.0 * std::pow(1.0 - 0.0065 * hM / 288.15, 5.25588);
    return pressurePa / (287.05287 * (oatC + 273.15));
}

double machFromCasMs(double casMs, double pressureAltitudeFtValue)
{
    const double a0 = std::sqrt(1.4 * 287.05287 * 288.15);
    const double hM = pressureAltitudeFtValue * kFeetToMetres;
    const double p = 101325.0 * std::pow(1.0 - 0.0065 * hM / 288.15, 5.25588);
    const double qc = 101325.0 * (std::pow(1.0 + 0.2 * (casMs / a0) * (casMs / a0), 3.5) - 1.0);
    return std::sqrt(5.0 * (std::pow(qc / p + 1.0, 1.0 / 3.5) - 1.0));
}

struct Case {
    const char *name;
    double runwayLengthM;
    double elevationFt;
    double qnhHpa;
    double oatC;
    double headwindKt;
    double slopePercent;
    const char *config;
    double goldenFieldWeightKg;
};

} // namespace

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "Data/ae214g02.tod";
    auto loaded = AeroLabelTable::loadFile(path);
    if (!loaded.ok) {
        std::printf("failed to load %s\n", path);
        return 1;
    }
    const AeroLabelTable &table = loaded.table;

    const Case cases[] = {
        {"TEST_1", 3700.0, 621.0, 1019.0, 15.0, -2.0, -0.030, "CONF 1+F", 84828.906},
        {"TEST_2", 3220.0, 4941.0, 1001.0, -5.0, 4.0, 0.560, "CONF 1+F", 81079.781},
        {"TEST_3", 2220.0, -75.0, 990.0, -23.0, 4.0, -0.320, "CONF 2", 79127.711},
    };

    std::printf("%-7s %8s %8s %7s %8s %9s %10s %10s\n",
                "case", "PA_ft", "rho", "CLmax", "Fnet_kN", "golden_W", "C_plain", "C_wind");
    for (const Case &c : cases) {
        const double paFt = pressureAltitudeFt(c.elevationFt, c.qnhHpa);
        const double rho = densityKgM3(paFt, c.oatC);
        const double isaTempC = 15.0 - 1.98 * (paFt / 1000.0);
        const double deltaIsa = c.oatC - isaTempC;

        // Stall speed at the golden weight gives the Mach for the CLmax and
        // thrust lookups; iterate because CLmax itself depends on Mach.
        double vsMs = table.stallSpeedCas(c.config, c.goldenFieldWeightKg,
                                          kWingAreaM2, paFt);
        const double clMax = 2.0 * c.goldenFieldWeightKg * kGravity
            / (kRho0 * kWingAreaM2 * vsMs * vsMs);
        const double mach = machFromCasMs(vsMs * 1.13, paFt);
        const double fNet = table.netThrustPerEngineN(deltaIsa, paFt, mach);

        // Regulatory wind accountability: 50 % of headwind, 150 % of tailwind.
        const double windCreditKt =
            c.headwindKt >= 0.0 ? 0.5 * c.headwindKt : 1.5 * c.headwindKt;
        const double vLiftoffMs = vsMs * 1.13;
        const double effectiveLength =
            c.runwayLengthM
            * std::pow(1.0 + windCreditKt * kKnotsToMetresPerSecond / vLiftoffMs, 2.0);

        const double base = rho * clMax * (2.0 * fNet);
        const double cPlain = c.goldenFieldWeightKg / std::sqrt(c.runwayLengthM * base);
        const double cWind = c.goldenFieldWeightKg / std::sqrt(effectiveLength * base);

        std::printf("%-7s %8.1f %8.4f %7.3f %8.2f %9.1f %10.5f %10.5f\n",
                    c.name, paFt, rho, clMax, fNet / 1000.0,
                    c.goldenFieldWeightKg, cPlain, cWind);
    }
    return 0;
}
