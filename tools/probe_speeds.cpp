// Evaluate the speed groups of a bank for a case while overriding the V2/Vs
// ratio (code 9) and weight, to test whether a given group reproduces the
// golden V2/VR (in knots) once the *solved* ratio is fed back in.
#include "scap/PrecalcNetwork.h"
#include "scap/ScapInputParser.h"
#include "scap/ScapTypes.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>

using namespace scap;

static double bv(const ScapCase &c, const std::string &blk, int idx, double def)
{
    auto it = c.numericBlocks.find(blk);
    if (it == c.numericBlocks.end()) return def;
    auto jt = it->second.find(idx);
    return jt == it->second.end() ? def : jt->second;
}

int main(int argc, char **argv)
{
    if (argc < 5) { std::fprintf(stderr, "usage: %s <case.IN> <bank.pre> <weight> <v2vs>\n", argv[0]); return 2; }
    const std::string inPath = argv[1], bankPath = argv[2];
    const double w = std::atof(argv[3]);
    const double v2vs = std::atof(argv[4]);

    ScapInputParser parser;
    const auto parsed = parser.parseFile(inPath);
    if (!parsed.ok || parsed.input.cases.empty()) return 1;
    const ScapCase &c = parsed.input.cases.front();

    PrecalcNetworkLoader loader;
    const auto loaded = loader.loadFile(bankPath);
    if (!loaded.ok) return 1;
    const PrecalcBank &bank = loaded.bank;

    std::unordered_map<int, double> in;
    in[2] = bv(c, "CONF", 1, 4.0);
    in[3] = bv(c, "XMET", 1, 15.0);
    in[4] = bv(c, "RWYD", 1, 0.0) * 0.3048;
    in[5] = bv(c, "XMET", 2, 0.0);
    in[6] = bv(c, "RWYD", 6, 0.0) / 100.0;
    in[7] = w;
    in[8] = bv(c, "POPT", 4, 1.0);
    in[9] = v2vs;
    in[14] = 1.0; in[16] = 1.0;
    in[29] = bv(c, "POPT", 28, 1.13) - 1.0;
    in[11] = bv(c, "XMET", 2, 0.0);
    in[12] = 0.0; in[30] = 1.0; in[31] = 1.0; in[32] = 0.0;
    if (const char *c30 = std::getenv("CODE30")) in[30] = std::atof(c30);
    if (const char *c2 = std::getenv("CODE2")) in[2] = std::atof(c2);

    std::printf("case=%s w=%.0f v2vs=%.4f\n", inPath.c_str(), w, v2vs);
    std::printf("%-6s  kind  raw       kt\n", "code");
    for (const PrecalcGroup &g : bank.groups) {
        bool ok = false;
        const double v = bank.evaluateGroup(g.code, in, &ok);
        const int kind = static_cast<int>(g.outputKind());
        std::printf("%-6d  %-4d  %8.3f  %7.2f\n", g.code, kind, v, v / 0.514444);
    }

    // Optional: sweep weight for one group (SWEEP=<code>).
    if (const char *sw = std::getenv("SWEEP")) {
        const int code = std::atoi(sw);
        std::printf("\n-- weight sweep for group %d --\n", code);
        for (double wq = 55000.0; wq <= 90000.0; wq += 2500.0) {
            auto q = in;
            q[7] = wq;
            bool ok = false;
            const double v = bank.evaluateGroup(code, q, &ok);
            std::printf("  w=%7.0f -> %7.3f m/s  %7.2f kt (ok=%d)\n", wq, v, v / 0.514444, ok ? 1 : 0);
        }
    }
    return 0;
}
