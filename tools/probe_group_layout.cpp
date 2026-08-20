// Print the raw in-file layout of one precalc group: the order of parent
// (nin inputs) and refinement (nin+1 inputs) networks, plus each network's box
// on the axes that actually differ. This shows how the cascade is nested.
#include "scap/PrecalcNetwork.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace scap;

int main(int argc, char **argv)
{
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <bank.pre> <groupCode> [maxRows]\n", argv[0]);
        return 2;
    }
    const int groupCode = std::atoi(argv[2]);
    const int maxRows = argc >= 4 ? std::atoi(argv[3]) : 60;

    PrecalcNetworkLoader loader;
    const auto loaded = loader.loadFile(argv[1]);
    if (!loaded.ok) {
        std::fprintf(stderr, "load failed\n");
        return 1;
    }
    const PrecalcBank &bank = loaded.bank;
    const PrecalcGroup *g = bank.groupByCode(groupCode);
    if (!g) {
        std::fprintf(stderr, "group %d not found\n", groupCode);
        return 1;
    }

    const int nin = static_cast<int>(g->inputCodes.size());
    std::printf("group %d: %d nets from index %d, inputCodes(%d)={",
                g->code, g->networkCount, g->firstNetworkIndex, nin);
    for (int code : g->inputCodes)
        std::printf("%d ", code);
    std::printf("}\n\nraw metadata records:\n");
    for (const std::vector<int> &rec : g->rawAxisRecords) {
        std::printf("  [%2zu]", rec.size());
        for (int v : rec)
            std::printf(" %d", v);
        std::printf("\n");
    }
    std::printf("\n");

    const int begin = g->firstNetworkIndex;
    const int end = begin + g->networkCount;

    std::printf("%-6s %-5s %-6s %-9s", "idx", "nin", "tol", "outRange");
    for (int i = 0; i < nin; ++i)
        std::printf(" %14s", ("c" + std::to_string(g->inputCodes.at(i))).c_str());
    std::printf(" %18s\n", "extra(parent-out)");

    int shown = 0;
    for (int n = begin; n < end && shown < maxRows; ++n, ++shown) {
        const NeuralNetwork &net = bank.networks.at(static_cast<std::size_t>(n));
        const int count = static_cast<int>(net.inputRanges.size());
        std::printf("%-6d %-5d %-6.2f [%4.0f..%4.0f]",
                    n - begin, count, net.tolerance,
                    net.outputRange.first, net.outputRange.second);
        for (int i = 0; i < nin; ++i) {
            if (i < count) {
                const auto r = net.inputRanges.at(static_cast<std::size_t>(i));
                std::printf(" %6.4g..%-7.4g", r.first, r.second);
            } else {
                std::printf(" %14s", "-");
            }
        }
        if (count > nin) {
            const auto r = net.inputRanges.at(static_cast<std::size_t>(nin));
            std::printf(" %8.4g..%-8.4g", r.first, r.second);
        }
        std::printf("\n");
    }
    if (shown < g->networkCount)
        std::printf("... %d more\n", g->networkCount - shown);
    return 0;
}
