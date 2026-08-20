// Compare our PrecalcBank::evaluateGroup against the ORIGINAL perfne_ on the
// exact (group, weight, V1/VR, V2/Vs) points the real library asked for.
//
// Feed it oracle/run/perfne.log produced by oracle/harness_perfne32; the log is
// ground truth, so any deviation here is a bug in our cascade evaluation rather
// than in the surrounding solver.
#include "scap/PrecalcNetwork.h"
#include "scap/ScapInputParser.h"
#include "scap/ScapTypes.h"
#include "scap/Str.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

using namespace scap;

namespace {

double bv(const ScapCase &c, const std::string &blk, int idx, double def)
{
    auto it = c.numericBlocks.find(blk);
    if (it == c.numericBlocks.end())
        return def;
    auto jt = it->second.find(idx);
    return jt == it->second.end() ? def : jt->second;
}

// Mirror of ScapEngine::buildPrecalcInputs, with the speed ratios overridden by
// the values the original library actually passed.
std::unordered_map<int, double> buildInputs(const ScapCase &c, double w,
                                            double v1vr, double v2vs)
{
    const double elevationFt = bv(c, "RWYD", 1, 0.0);
    const double qnhHpa = bv(c, "XMET", 5, 1013.25);
    const double pressureAltitudeFt =
        elevationFt + 145366.45 * (1.0 - std::pow(qnhHpa / 1013.25, 0.190284));
    const double pressureAltitudeM = pressureAltitudeFt * 0.3048;
    const double oatC = bv(c, "XMET", 1, 15.0);
    const double isaDeviationC = oatC - (15.0 - 0.0065 * pressureAltitudeM);
    const auto configIt = c.stringFields.find("FDCFGI");
    const std::string config =
        configIt == c.stringFields.end() ? std::string() : configIt->second;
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
    in[8] = v1vr;
    in[9] = v2vs;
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

float hexToFloat(const std::string &word)
{
    const unsigned int bits =
        static_cast<unsigned int>(std::strtoul(word.c_str(), nullptr, 16));
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

struct TraceRow {
    int group;
    double weight;
    double v1vr;
    double v2vs;
    double expected;
};

// Pull "key=value" out of a log line; hex words are 8 characters.
std::string field(const std::string &line, const char *key)
{
    const std::size_t at = line.find(key);
    if (at == std::string::npos)
        return {};
    const std::size_t start = at + std::strlen(key);
    const std::size_t end = line.find(' ', start);
    return line.substr(start, end == std::string::npos ? std::string::npos : end - start);
}

struct Stats {
    int count = 0;
    double maxAbsRel = 0.0;
    double sumAbsRel = 0.0;
    double worstExpected = 0.0;
    double worstActual = 0.0;
    double worstWeight = 0.0;
};

} // namespace

int main(int argc, char **argv)
{
    if (argc < 4) {
        std::fprintf(stderr,
                     "usage: %s <case.IN> <bank.pre> <perfne.log> [group]\n",
                     argv[0]);
        return 2;
    }
    const int onlyGroup = argc >= 5 ? std::atoi(argv[4]) : 0;

    ScapInputParser parser;
    const auto parsed = parser.parseFile(argv[1]);
    if (!parsed.ok || parsed.input.cases.empty()) {
        std::fprintf(stderr, "failed to parse %s\n", argv[1]);
        return 1;
    }
    const ScapCase &c = parsed.input.cases.front();

    PrecalcNetworkLoader loader;
    const auto loaded = loader.loadFile(argv[2]);
    if (!loaded.ok) {
        std::fprintf(stderr, "failed to load %s\n", argv[2]);
        return 1;
    }
    const PrecalcBank &bank = loaded.bank;

    std::ifstream log(argv[3]);
    if (!log) {
        std::fprintf(stderr, "failed to open %s\n", argv[3]);
        return 1;
    }

    std::vector<TraceRow> rows;
    std::string line;
    while (std::getline(log, line)) {
        if (line.find("group=") == std::string::npos)
            continue;
        TraceRow row;
        row.group = std::atoi(field(line, "group=").c_str());
        row.weight = hexToFloat(field(line, "a2="));
        row.v1vr = hexToFloat(field(line, "a3="));
        row.v2vs = hexToFloat(field(line, "a4="));
        row.expected = hexToFloat(field(line, "out="));
        // Early calls happen before the speed ratios are initialised.
        if (row.v1vr <= 0.0 || row.v2vs <= 0.0)
            continue;
        if (onlyGroup != 0 && row.group != onlyGroup)
            continue;
        rows.push_back(row);
    }

    if (onlyGroup != 0) {
        std::printf("%-11s %-8s %-8s %14s %14s %10s\n",
                    "weight", "v1vr", "v2vs", "oracle", "ours", "rel%");
    }

    std::map<int, Stats> stats;
    for (const TraceRow &row : rows) {
        bool ok = false;
        const double actual = bank.evaluateGroup(
            row.group, buildInputs(c, row.weight, row.v1vr, row.v2vs), &ok);
        if (!ok)
            continue;
        const double scale = std::max(1e-9, std::fabs(row.expected));
        const double relative = std::fabs(actual - row.expected) / scale * 100.0;
        Stats &s = stats[row.group];
        ++s.count;
        s.sumAbsRel += relative;
        if (relative > s.maxAbsRel) {
            s.maxAbsRel = relative;
            s.worstExpected = row.expected;
            s.worstActual = actual;
            s.worstWeight = row.weight;
        }
        if (onlyGroup != 0) {
            std::printf("%11.2f %8.4f %8.4f %14.6f %14.6f %9.2f%%\n",
                        row.weight, row.v1vr, row.v2vs, row.expected, actual, relative);
        }
    }

    if (onlyGroup == 0) {
        std::printf("%-6s %6s %10s %10s %14s %14s %12s\n",
                    "group", "pts", "mean%", "max%", "oracle@worst", "ours@worst", "weight");
        for (const auto &[group, s] : stats) {
            std::printf("%-6d %6d %9.2f%% %9.2f%% %14.5f %14.5f %12.1f\n",
                        group, s.count, s.sumAbsRel / s.count, s.maxAbsRel,
                        s.worstExpected, s.worstActual, s.worstWeight);
        }
    }
    return 0;
}
