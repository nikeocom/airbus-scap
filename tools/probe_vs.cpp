// Validate the EDAS .tod parser + FCZMAX-based Vs against golden stall speeds.
#include "scap/AeroLabelTable.h"

#include <cmath>
#include <cstdio>

using namespace scap;

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "Data/ae214g02.tod";
    auto loaded = AeroLabelTable::loadFile(path);
    std::printf("parsed labels: %zu ok=%d\n", loaded.table.size(), loaded.ok ? 1 : 0);
    const AeroLabel *cz = loaded.table.label("FCZMAX");
    if (!cz) { std::printf("FCZMAX not found\n"); return 1; }
    std::printf("FCZMAX title='%s' vars=%zu isoCurves=%zu\n",
                cz->title.c_str(), cz->variableNames.size(), cz->isoCurves.size());
    for (const auto &c : cz->isoCurves)
        std::printf("  iso=%.1f points=%zu (M0->CL=%.3f)\n", c.isoValue, c.points.size(),
                    c.points.empty() ? 0.0 : c.points.front().second);

    const double rho0 = 1.225, g = 9.80665, S = 122.6;
    struct C { const char *n; double W, vs, iso, T; };
    C cases[] = {
        {"T1", 78755, 135.06, 1810, 15.0},
        {"T2", 74012, 131.85, 1810, -5.0},
        {"T3", 76566, 125.24, 2220, -23.0},
        {"T3'", 76566, 125.24, 2215, -23.0},
        {"T2'", 74012, 131.85, 2215, -5.0},
    };
    std::printf("\ncase  iso   CLmax   Vs_pred  golden   d\n");
    for (const C &c : cases) {
        const double a = std::sqrt(1.4 * 287.05 * (c.T + 273.15));
        double CL = 2.2, vs = 0.0, M = 0.0;
        for (int it = 0; it < 40; ++it) {
            vs = std::sqrt(2 * c.W * g / (rho0 * S * CL));
            M = vs / a;
            double y = CL;
            cz->evaluate(c.iso, M, &y);
            CL = y;
        }
        const double vs_kt = vs / 0.514444;
        std::printf("%-4s %5.0f  %.3f  %7.2f  %6.2f  %+.2f\n",
                    c.n, c.iso, CL, vs_kt, c.vs, vs_kt - c.vs);
    }
    return 0;
}
