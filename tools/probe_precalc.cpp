// Scratch diagnostic: load a precalc bank, pick a group, and study how the
// group output and the underlying network selection respond to the take-off
// weight input (code 7). Not part of the shipped build.
#include "scap/PrecalcNetwork.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <vector>

using namespace scap;

int main(int argc, char **argv)
{
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <bank.pre> <groupCode>\n", argv[0]);
        return 2;
    }
    const std::string path = argv[1];
    const int groupCode = std::atoi(argv[2]);

    PrecalcNetworkLoader loader;
    const auto loaded = loader.loadFile(path);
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

    std::printf("group code=%d nets=%d first=%d inputCodes={", g->code, g->networkCount, g->firstNetworkIndex);
    for (int c : g->inputCodes) std::printf("%d ", c);
    std::printf("} out=[%.2f..%.2f]\n", g->outputRange.first, g->outputRange.second);

    // Base query for TEST_1 conditions.
    std::unordered_map<int, double> base;
    base[2] = 4.0;      // config
    base[3] = 15.0;     // OAT
    base[4] = 621.0;    // pressure altitude
    base[5] = -2.0;     // wind
    base[6] = -0.030;   // slope
    base[7] = 75000.0;  // weight
    base[8] = 1.0;      // V1/VR
    base[9] = 1.13;     // V2/Vs
    base[14] = 1.0;
    base[16] = 1.0;
    base[29] = 0.13;
    base[11] = -2.0;
    base[12] = 0.0;
    base[30] = 1.0;
    base[31] = 1.0;
    base[32] = 0.0;

    // 1) Sweep the weight and print group output (adaptive selector).
    std::printf("\n-- group output vs weight --\n");
    for (double w = 37000.0; w <= 90000.0; w += 5000.0) {
        auto q = base;
        q[7] = w;
        bool ok = false;
        const double v = bank.evaluateGroup(groupCode, q, &ok);
        std::printf("  w=%7.0f -> %.3f (ok=%d)\n", w, v, ok ? 1 : 0);
    }

    // 2) Find which axis of the group's networks is the weight axis, then for a
    // single network directly evaluate it while sweeping weight, to isolate the
    // forward pass from the selection.
    int weightAxis = -1;
    for (std::size_t i = 0; i < g->inputCodes.size(); ++i)
        if (g->inputCodes[i] == 7) weightAxis = static_cast<int>(i);
    std::printf("\nweightAxis=%d\n", weightAxis);

    // Topology histogram across the group's networks.
    std::printf("\n-- topology histogram (input count -> #nets) --\n");
    std::unordered_map<int, int> ninHist;
    const int begin = g->firstNetworkIndex;
    const int end = begin + g->networkCount;
    for (int n = begin; n < end; ++n)
        ninHist[bank.networks[static_cast<std::size_t>(n)].inputCount()]++;
    for (auto &kv : ninHist)
        std::printf("  nin=%d : %d nets\n", kv.first, kv.second);

    // Raw weight magnitude stats for the first network in the group.
    {
        const NeuralNetwork &net0 = bank.networks[static_cast<std::size_t>(begin)];
        double amin = 1e18, amax = -1e18, asum = 0.0;
        for (float w : net0.weights) {
            const double a = std::fabs(static_cast<double>(w));
            amin = std::min(amin, a);
            amax = std::max(amax, a);
            asum += a;
        }
        std::printf("\nnet #%d weights: count=%zu |w| min=%.4g max=%.4g mean=%.4g  weightCount()=%lld topo={",
                    begin, net0.weights.size(), amin, amax, asum / (net0.weights.empty() ? 1 : net0.weights.size()),
                    net0.weightCount());
        for (int t : net0.topology) std::printf("%d ", t);
        std::printf("}\n  first 12 weights:");
        for (std::size_t i = 0; i < net0.weights.size() && i < 12; ++i)
            std::printf(" %.4g", net0.weights[i]);
        std::printf("\n  last 12 weights:");
        const std::size_t s = net0.weights.size() > 12 ? net0.weights.size() - 12 : 0;
        for (std::size_t i = s; i < net0.weights.size(); ++i)
            std::printf(" %.4g", net0.weights[i]);
        std::printf("\n");
    }

    // For network #885 (first, 9-input), sweep EACH axis independently over its
    // own range and report output swing. Flat everywhere => weight-stream/parse
    // bug; large swing on some axis => forward pass is alive.
    const NeuralNetwork &net = bank.networks[static_cast<std::size_t>(begin)];
    std::printf("\n-- per-axis sensitivity of net #%d (activation SoftSign) --\n", begin);
    for (int act = 1; act <= 3; ++act) {
        const NeuralActivation a = static_cast<NeuralActivation>(act);
        const char *an = act == 1 ? "Logistic" : act == 2 ? "ArcTan" : "SoftSign";
        std::printf("  activation=%s\n", an);
        std::vector<double> phys(g->inputCodes.size());
        for (std::size_t i = 0; i < g->inputCodes.size(); ++i)
            phys[i] = base[g->inputCodes[i]];
        for (int axis = 0; axis < net.inputCount(); ++axis) {
            const double lo = net.inputRanges[static_cast<std::size_t>(axis)].first;
            const double hi = net.inputRanges[static_cast<std::size_t>(axis)].second;
            double vmin = 1e18, vmax = -1e18;
            auto p = phys;
            for (int s = 0; s <= 10; ++s) {
                p[static_cast<std::size_t>(axis)] = lo + (hi - lo) * s / 10.0;
                const double v = net.evaluate(p, a);
                vmin = std::min(vmin, v);
                vmax = std::max(vmax, v);
            }
            std::printf("    axis %d (code %d) range[%.3g..%.3g] -> out swing [%.2f..%.2f] (%.2f)\n",
                        axis, g->inputCodes[static_cast<std::size_t>(axis)], lo, hi, vmin, vmax, vmax - vmin);
        }
    }
    return 0;
}
