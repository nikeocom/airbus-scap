// Probe mxbeta-like ratio = group35(W) / V1(W) using the engine aero VR model.
#include "scap/AeroLabelTable.h"
#include "scap/PrecalcNetwork.h"
#include "scap/ScapInputParser.h"
#include "scap/ScapTypes.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>

using namespace scap;

static double bv(const ScapCase &c, const std::string &blk, int idx, double def)
{
    auto it = c.numericBlocks.find(blk);
    if (it == c.numericBlocks.end())
        return def;
    auto jt = it->second.find(idx);
    return jt == it->second.end() ? def : jt->second;
}

static double compressCasToMach(double casMs, double pressureAltitudeFt)
{
    constexpr double p0 = 101325.0;
    constexpr double gamma = 1.4;
    constexpr double R = 287.05287;
    const double a0 = std::sqrt(gamma * R * 288.15);
    const double hM = pressureAltitudeFt * 0.3048;
    const double p = p0 * std::pow(1.0 - 0.0065 * hM / 288.15, 5.25588);
    const double qc = p0 * (std::pow(1.0 + 0.2 * (casMs / a0) * (casMs / a0), 3.5) - 1.0);
    return std::sqrt(5.0 * (std::pow(qc / p + 1.0, 1.0 / 3.5) - 1.0));
}

int main(int argc, char **argv)
{
    if (argc < 5) {
        std::fprintf(stderr, "usage: %s <case.IN> <bank.pre> <aero.tod> <v1vr>\n", argv[0]);
        return 2;
    }
    const auto parsed = ScapInputParser().parseFile(argv[1]);
    if (!parsed.ok || parsed.input.cases.empty())
        return 1;
    const ScapCase &c = parsed.input.cases.front();
    const auto bank = PrecalcNetworkLoader().loadFile(argv[2]);
    const auto aero = AeroLabelTable::loadFile(argv[3]);
    if (!bank.ok || !aero.ok)
        return 1;

    const double v1vr = std::atof(argv[4]);
    const double elev = bv(c, "RWYD", 1, 0.0);
    const double qnh = bv(c, "XMET", 5, 1013.25);
    const double paFt = elev + 145366.45 * (1.0 - std::pow(qnh / 1013.25, 0.190284));
    const double paM = paFt * 0.3048;
    const double oat = bv(c, "XMET", 1, 15.0);
    const double isa = oat - (15.0 - 0.0065 * paM);
    const double temp = oat;
    const auto cfgIt = c.stringFields.find("FDCFGI");
    const std::string cfg = cfgIt == c.stringFields.end() ? std::string() : cfgIt->second;
    const double conf = cfg.find("1+F") != std::string::npos
        ? 2.0
        : (cfg.find("CONF 2") != std::string::npos ? 3.0 : bv(c, "CONF", 1, 4.0));
    const double v2vs = bv(c, "POPT", 8, 1.13);
    const double obs = bv(c, "OBSD", 1, 0.0);

    std::unordered_map<int, double> in;
    in[2] = conf;
    in[3] = isa;
    in[4] = paM;
    in[5] = -bv(c, "XMET", 2, 0.0) * 0.514444;
    in[6] = bv(c, "RWYD", 6, 0.0) / 100.0;
    in[8] = v1vr;
    in[9] = v2vs;
    in[14] = std::max(1.0, bv(c, "CONF", 5, 0.0));
    in[16] = std::clamp(3.0 - bv(c, "CONF", 4, 2.0), 1.0, 2.0);
    in[29] = bv(c, "POPT", 28, 1.13) - 1.0;
    in[11] = bv(c, "XMET", 2, 0.0);
    in[12] = 0.0;
    in[30] = bv(c, "POPT", 51, 1.0);
    in[31] = 1.0;
    in[32] = 0.0;

    std::printf("v1vr=%.4f conf=%.0f isa=%.2f pa=%.1fm\n", v1vr, conf, isa, paM);
    for (double w = 37000.0; w <= 90000.0 + 1; w += 5000.0) {
        in[7] = w;
        bool ok = false;
        const double g35 = bank.bank.evaluateGroup(35, in, &ok);
        double wing = aero.table.wingAreaM2();
        if (wing <= 0.0)
            wing = 122.6;
        const double vs = aero.table.stallSpeedCas(cfg, w, wing, elev);
        const double isaTemp = 15.0 - 1.98 * (elev / 1000.0);
        const double dIsa = temp - isaTemp;
        const double mach = compressCasToMach(vs * v2vs, elev);
        const double fni = aero.table.netThrustPerEngineN(dIsa, elev, mach);
        const double tp = (2.0 * fni) / (w * 9.80665);
        const double dvr = aero.table.deltaVrKt(v2vs, elev, tp);
        double vr = vs / 0.514444 + dvr;
        const double vmca = aero.table.minControlSpeedCas(1.0, elev, dIsa);
        if (vmca > 0.0)
            vr = std::max(vr, 1.05 * vmca);
        const double v1 = vr * 0.514444 * v1vr;
        const double ratio = (ok && v1 > 0.0) ? g35 / v1 : 0.0;
        std::printf("W=%7.0f g35=%6.2fkt vr=%6.2fkt ratio=%.5f\n",
                    w, g35 / 0.514444, vr, ratio);
    }
    return 0;
}
