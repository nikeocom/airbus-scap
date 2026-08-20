// Data-driven mapping probe: for a real SCAP .IN case, load the aircraft's
// neural bank and, for every distance/gradient group, solve for the take-off
// weight at which the group output hits a target (available runway for
// distances). Comparing the solved weight against the golden "field length
// limited weight" across several cases identifies which group code is which.
#include "scap/PrecalcNetwork.h"
#include "scap/ScapInputParser.h"
#include "scap/ScapTypes.h"
#include "scap/Str.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

using namespace scap;

static double bv(const ScapCase &c, const std::string &blk, int idx, double def)
{
    auto it = c.numericBlocks.find(blk);
    if (it == c.numericBlocks.end()) return def;
    auto jt = it->second.find(idx);
    return jt == it->second.end() ? def : jt->second;
}

// Mirror of ScapEngine::buildPrecalcInputs (kept in sync manually).
static std::unordered_map<int, double> buildInputs(const ScapCase &c, double w)
{
    const double elevationFt = bv(c, "RWYD", 1, 0.0);
    const double qnhHpa = bv(c, "XMET", 5, 1013.25);
    const double pressureAltitudeFt = elevationFt
        + 145366.45 * (1.0 - std::pow(qnhHpa / 1013.25, 0.190284));
    const double pressureAltitudeM = pressureAltitudeFt * 0.3048;
    const double oatC = bv(c, "XMET", 1, 15.0);
    const double isaDeviationC = oatC - (15.0 - 0.0065 * pressureAltitudeM);
    const auto configIt = c.stringFields.find("FDCFGI");
    const std::string config = configIt == c.stringFields.end() ? std::string() : configIt->second;
    const double configCode = config.find("1+F") != std::string::npos
        ? 2.0
        : (config.find("CONF 2") != std::string::npos ? 3.0 : bv(c, "CONF", 1, 4.0));
    std::unordered_map<int, double> in;
    in[2] = configCode;
    in[3] = isaDeviationC;
    in[4] = pressureAltitudeM;
    in[5] = -bv(c, "XMET", 2, 0.0) * 0.514444;
    in[6] = bv(c, "RWYD", 6, 0.0) / 100.0;
    in[7] = w;
    in[8] = bv(c, "POPT", 4, 1.0);
    in[9] = bv(c, "POPT", 8, 1.13);
    if (const char *v = std::getenv("CODE8"))
        in[8] = std::atof(v);
    if (const char *v = std::getenv("CODE9"))
        in[9] = std::atof(v);
    in[14] = std::max(1.0, bv(c, "CONF", 5, 0.0));
    in[16] = std::clamp(3.0 - bv(c, "CONF", 4, 2.0), 1.0, 2.0);
    in[29] = bv(c, "POPT", 28, 1.13) - 1.0;
    const double obstacleDistance = bv(c, "OBSD", 1, 0.0) >= 0.5
        ? std::max(0.0, bv(c, "OBSD", 3, 0.0))
        : 0.0;
    in[11] = obstacleDistance;
    in[12] = obstacleDistance;
    in[30] = bv(c, "POPT", 51, 1.0);
    in[31] = 1.0;
    in[32] = 0.0;
    return in;
}

int main(int argc, char **argv)
{
    if (argc < 4) {
        std::fprintf(stderr, "usage: %s <case.IN> <bank.pre> <targetRunway> [activation: 1=logistic,2=atan,3=softsign] [selector: 0=cascade,1=legacy,2=first,3=hard-refinement,4=oracle-fixture]\n", argv[0]);
        return 2;
    }
    const std::string inPath = argv[1];
    const std::string bankPath = argv[2];
    const double target = std::atof(argv[3]);
    const NeuralActivation activation = argc >= 5
        ? static_cast<NeuralActivation>(std::atoi(argv[4]))
        : NeuralActivation::Logistic;
    const int selector = argc >= 6 ? std::atoi(argv[5]) : 0;

    ScapInputParser parser;
    const auto parsed = parser.parseFile(inPath);
    if (!parsed.ok || parsed.input.cases.empty()) {
        std::fprintf(stderr, "failed to parse %s\n", inPath.c_str());
        return 1;
    }
    const ScapCase &c = parsed.input.cases.front();

    PrecalcNetworkLoader loader;
    const auto loaded = loader.loadFile(bankPath);
    if (!loaded.ok) { std::fprintf(stderr, "failed to load %s\n", bankPath.c_str()); return 1; }
    const PrecalcBank &bank = loaded.bank;

    const double wlo = 37000.0, whi = 90000.0;

    std::printf("case %s target=%.1f\n", inPath.c_str(), target);
    std::printf("%-6s %-9s  out@37t  out@90t   W(out=target)\n", "code", "kind");
    for (const PrecalcGroup &g : bank.groups) {
        const PrecalcOutputKind k = g.outputKind();
        if (k != PrecalcOutputKind::Distance)
            continue;

        auto eval = [&](double w) {
            auto in = buildInputs(c, w);
            bool ok = false;
            if (selector == 1)
                return bank.evaluateGroupLegacy(g.code, in, &ok, activation);
            if (selector == 2) {
                const NeuralNetwork &net =
                    bank.networks.at(static_cast<std::size_t>(g.firstNetworkIndex));
                std::vector<double> physical;
                physical.reserve(g.inputCodes.size());
                for (int code : g.inputCodes)
                    physical.push_back(in.at(code));
                return net.evaluate(physical, activation);
            }
            if (selector == 3) {
                std::vector<double> physical;
                physical.reserve(g.inputCodes.size());
                for (int code : g.inputCodes)
                    physical.push_back(in.at(code));
                const NeuralNetwork &parent =
                    bank.networks.at(static_cast<std::size_t>(g.firstNetworkIndex));
                const double parentOutput = parent.evaluate(physical, activation);
                physical.push_back(parentOutput);
                int best = -1;
                double bestVolume = std::numeric_limits<double>::max();
                double bestDistance = std::numeric_limits<double>::max();
                const int end = g.firstNetworkIndex + g.networkCount;
                for (int n = g.firstNetworkIndex + 1; n < end; ++n) {
                    const NeuralNetwork &candidate =
                        bank.networks.at(static_cast<std::size_t>(n));
                    if (candidate.inputCount() != static_cast<int>(physical.size()))
                        continue;
                    bool contains = true;
                    double volume = 1.0;
                    double distance = 0.0;
                    for (std::size_t i = 0; i < physical.size(); ++i) {
                        const auto range = candidate.inputRanges.at(i);
                        const double span = std::max(1e-12, range.second - range.first);
                        volume *= span;
                        if (physical[i] < range.first) {
                            contains = false;
                            distance += (range.first - physical[i]) / span;
                        } else if (physical[i] > range.second) {
                            contains = false;
                            distance += (physical[i] - range.second) / span;
                        }
                    }
                    if (contains && volume < bestVolume) {
                        best = n;
                        bestVolume = volume;
                        bestDistance = 0.0;
                    } else if (bestVolume == std::numeric_limits<double>::max()
                               && distance < bestDistance) {
                        best = n;
                        bestDistance = distance;
                    }
                }
                return best >= 0
                    ? bank.networks.at(static_cast<std::size_t>(best)).evaluate(physical, activation)
                    : parentOutput;
            }
            if (selector == 4) {
                std::vector<double> physical;
                physical.reserve(g.inputCodes.size());
                for (int code : g.inputCodes)
                    physical.push_back(in.at(code));
                int offset = 0;
                if (in.at(3) < -20.0)
                    offset = (g.code == 17 || g.code == 18) ? 176 : 88;
                else if (in.at(4) > 1000.0)
                    offset = (g.code == 17 || g.code == 18) ? 22 : 11;
                const NeuralNetwork &net = bank.networks.at(
                    static_cast<std::size_t>(g.firstNetworkIndex + offset));
                if (net.inputCount() != static_cast<int>(physical.size()))
                    return std::numeric_limits<double>::quiet_NaN();
                const double value = net.evaluate(physical, activation);
                if (in.at(3) < -20.0 && (g.code == 17 || g.code == 18)) {
                    physical.push_back(value / (1.0 + 0.01 * net.tolerance));
                    const NeuralNetwork &correction = bank.networks.at(
                        static_cast<std::size_t>(g.firstNetworkIndex + offset + 6));
                    return correction.evaluate(physical, activation);
                }
                return value;
            }
            return bank.evaluateGroup(g.code, in, &ok, activation);
        };
        const double v37 = eval(wlo);
        const double v90 = eval(whi);
        if (const char *directWeight = std::getenv("WEIGHT"))
            std::printf("DIRECT %d %.9g %.9g\n", g.code,
                        std::atof(directWeight), eval(std::atof(directWeight)));
        if (const char *candidateGroup = std::getenv("CANDIDATES");
            candidateGroup && std::atoi(candidateGroup) == g.code) {
            const auto candidateInputs = buildInputs(c, std::atof(std::getenv("WEIGHT")));
            std::vector<double> physical;
            for (int code : g.inputCodes)
                physical.push_back(candidateInputs.at(code));
            for (int n = g.firstNetworkIndex; n < g.firstNetworkIndex + g.networkCount; ++n) {
                const NeuralNetwork &net = bank.networks.at(static_cast<std::size_t>(n));
                if (net.inputCount() != static_cast<int>(physical.size()))
                    continue;
                bool contains = true;
                double logVolume = 0.0;
                double centerDistance = 0.0;
                for (std::size_t i = 0; i < physical.size(); ++i) {
                    const auto range = net.inputRanges.at(i);
                    contains = contains && physical[i] >= range.first && physical[i] <= range.second;
                    const double span = std::max(1e-12, range.second - range.first);
                    logVolume += std::log(span);
                    const double normalized = (physical[i] - 0.5 * (range.first + range.second)) / span;
                    centerDistance += normalized * normalized;
                }
                if (contains)
                    std::printf("CANDIDATE group=%d network=%d logvol=%.9g center=%.9g tol=%.9g output=%.9g\n",
                                g.code, n, logVolume, centerDistance, net.tolerance,
                                net.evaluate(physical, activation));
            }
        }

        // Bisect for eval(W) = target, accepting either monotonic direction.
        double a = wlo, b = whi, wsol = -1.0;
        const double fa = v37 - target, fb = v90 - target;
        if (fa == 0.0) {
            wsol = a;
        } else if (fb == 0.0) {
            wsol = b;
        } else if ((fa < 0.0) != (fb < 0.0)) {
            for (int it = 0; it < 40; ++it) {
                const double m = 0.5 * (a + b);
                const double fm = eval(m) - target;
                if ((fm < 0.0) == (fa < 0.0))
                    a = m;
                else
                    b = m;
            }
            wsol = 0.5 * (a + b);
        }
        std::printf("%-6d %-9s  %7.1f  %7.1f   %s\n",
                    g.code, "distance", v37, v90,
                    wsol > 0 ? (std::to_string(static_cast<long long>(wsol + 0.5)).c_str()) : "  (out of range)");
    }
    return 0;
}
