// Hypothesis tester for the neural forward-pass decoding. For the first network
// of a chosen group, try combinations of {input normalization, output-layer
// activation, weight-matrix orientation, bias position} and report the output
// swing along the take-off-weight axis. The correct decoding should produce a
// smooth, monotonic, large-amplitude response spanning the network output
// range (a trained regression net is not saturated across its own domain).
#include "scap/PrecalcNetwork.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <vector>

using namespace scap;

struct Cfg {
    int norm;      // 0: [0,1], 1: [-1,1]
    int outAct;    // 0: same as hidden, 1: linear (identity) then denorm
    int layout;    // 0: output-major (per out: nin weights), 1: input-major (per in: nout weights)
    int bias;      // 0: bias after weights (last), 1: bias before weights (first) per neuron/layer
    int act;       // 1 logistic, 2 arctan, 3 softsign
};

static double activation(int a, double x)
{
    switch (a) {
    case 1: return 1.0 / (1.0 + std::exp(-x));
    case 2: return (std::atan(x * M_PI / 4.0) / (M_PI / 2.0) + 1.0) / 2.0;
    case 3: return (x / (std::fabs(x) + 2.0) + 1.0) / 2.0;
    }
    return x;
}

static double evalCfg(const NeuralNetwork &net, std::vector<double> phys, const Cfg &c)
{
    const int nin = net.inputCount();
    std::vector<double> a(static_cast<std::size_t>(nin));
    for (int i = 0; i < nin; ++i) {
        const double lo = net.inputRanges[static_cast<std::size_t>(i)].first;
        const double hi = net.inputRanges[static_cast<std::size_t>(i)].second;
        double t = (hi == lo) ? 0.0 : (phys[static_cast<std::size_t>(i)] - lo) / (hi - lo);
        if (c.norm == 1) t = 2.0 * t - 1.0;
        a[static_cast<std::size_t>(i)] = t;
    }

    long long pos = 0;
    const int L = static_cast<int>(net.topology.size());
    for (int layer = 0; layer + 1 < L; ++layer) {
        const int ni = net.topology[static_cast<std::size_t>(layer)];
        const int no = net.topology[static_cast<std::size_t>(layer + 1)];
        const bool lastLayer = (layer + 2 == L);
        std::vector<double> next(static_cast<std::size_t>(no), 0.0);

        if (c.layout == 0) {
            // output-major: for each output neuron: ni weights (+bias)
            for (int j = 0; j < no; ++j) {
                double sum = 0.0;
                if (c.bias == 1) sum += net.weights[static_cast<std::size_t>(pos++)];
                for (int k = 0; k < ni; ++k)
                    sum += static_cast<double>(net.weights[static_cast<std::size_t>(pos++)]) * a[static_cast<std::size_t>(k)];
                if (c.bias == 0) sum += net.weights[static_cast<std::size_t>(pos++)];
                next[static_cast<std::size_t>(j)] = sum;
            }
        } else {
            // input-major: for each input: no weights; then a row of no biases
            std::vector<double> sum(static_cast<std::size_t>(no), 0.0);
            if (c.bias == 1)
                for (int j = 0; j < no; ++j) sum[static_cast<std::size_t>(j)] += net.weights[static_cast<std::size_t>(pos++)];
            for (int k = 0; k < ni; ++k)
                for (int j = 0; j < no; ++j)
                    sum[static_cast<std::size_t>(j)] += static_cast<double>(net.weights[static_cast<std::size_t>(pos++)]) * a[static_cast<std::size_t>(k)];
            if (c.bias == 0)
                for (int j = 0; j < no; ++j) sum[static_cast<std::size_t>(j)] += net.weights[static_cast<std::size_t>(pos++)];
            next = sum;
        }

        for (int j = 0; j < no; ++j) {
            if (lastLayer && c.outAct == 1)
                ; // linear
            else
                next[static_cast<std::size_t>(j)] = activation(c.act, next[static_cast<std::size_t>(j)]);
        }
        a = next;
    }

    const double y = a.empty() ? 0.0 : a.front();
    if (c.outAct == 1)
        return y; // linear output is already physical-ish; report raw
    return net.outputRange.first + y * (net.outputRange.second - net.outputRange.first);
}

int main(int argc, char **argv)
{
    if (argc < 3) { std::fprintf(stderr, "usage: %s <bank.pre> <groupCode>\n", argv[0]); return 2; }
    const std::string path = argv[1];
    const int groupCode = std::atoi(argv[2]);

    PrecalcNetworkLoader loader;
    const auto loaded = loader.loadFile(path);
    if (!loaded.ok) { std::fprintf(stderr, "load failed\n"); return 1; }
    const PrecalcBank &bank = loaded.bank;
    const PrecalcGroup *g = bank.groupByCode(groupCode);
    if (!g) { std::fprintf(stderr, "group %d not found\n", groupCode); return 1; }

    const NeuralNetwork &net = bank.networks[static_cast<std::size_t>(g->firstNetworkIndex)];
    std::printf("net topo={");
    for (int t : net.topology) std::printf("%d ", t);
    std::printf("} inputCodes(group)={");
    for (int c : g->inputCodes) std::printf("%d ", c);
    std::printf("} outRange=[%.1f..%.1f] nin=%d\n\n", net.outputRange.first, net.outputRange.second, net.inputCount());

    std::unordered_map<int, double> base;
    base[2]=4; base[3]=15; base[4]=621; base[5]=-2; base[6]=-0.030; base[7]=75000;
    base[8]=1; base[9]=1.13; base[14]=1; base[16]=1; base[29]=0.13; base[11]=-2;
    base[12]=0; base[30]=1; base[31]=1; base[32]=0;

    // Determine group weight axis. Group inputCodes may be shorter than nin; map
    // by position using the group codes, fallback to code 7 search.
    int weightAxis = -1;
    for (int i = 0; i < net.inputCount() && i < static_cast<int>(g->inputCodes.size()); ++i)
        if (g->inputCodes[static_cast<std::size_t>(i)] == 7) weightAxis = i;
    if (weightAxis < 0) weightAxis = 1;

    std::vector<double> phys(static_cast<std::size_t>(net.inputCount()), 0.0);
    for (int i = 0; i < net.inputCount(); ++i) {
        int code = i < static_cast<int>(g->inputCodes.size()) ? g->inputCodes[static_cast<std::size_t>(i)] : -1;
        phys[static_cast<std::size_t>(i)] = code >= 0 && base.count(code) ? base[code] : 0.5 * (net.inputRanges[static_cast<std::size_t>(i)].first + net.inputRanges[static_cast<std::size_t>(i)].second);
    }

    std::printf("%-42s | out@lightW  out@heavyW   swing  monotonic\n", "config(norm,outAct,layout,bias,act)");
    for (int norm = 0; norm <= 1; ++norm)
    for (int outAct = 0; outAct <= 1; ++outAct)
    for (int layout = 0; layout <= 1; ++layout)
    for (int bias = 0; bias <= 1; ++bias)
    for (int act = 1; act <= 3; ++act) {
        Cfg c{norm, outAct, layout, bias, act};
        double prev = 0.0, vmin = 1e18, vmax = -1e18;
        bool mono = true; int dir = 0;
        double vlight = 0, vheavy = 0;
        const double wlo = net.inputRanges[static_cast<std::size_t>(weightAxis)].first;
        const double whi = net.inputRanges[static_cast<std::size_t>(weightAxis)].second;
        for (int s = 0; s <= 10; ++s) {
            auto p = phys;
            const double w = wlo + (whi - wlo) * s / 10.0;
            p[static_cast<std::size_t>(weightAxis)] = w;
            const double v = evalCfg(net, p, c);
            if (s == 0) vlight = v;
            if (s == 10) vheavy = v;
            vmin = std::min(vmin, v); vmax = std::max(vmax, v);
            if (s > 0) {
                const int d = v > prev + 1e-9 ? 1 : (v < prev - 1e-9 ? -1 : 0);
                if (d != 0) { if (dir == 0) dir = d; else if (d != dir) mono = false; }
            }
            prev = v;
        }
        char name[64];
        std::snprintf(name, sizeof(name), "norm=%d out%s layout=%s bias=%s act=%d",
                      norm, outAct ? "LIN" : "sig", layout ? "IN " : "OUT", bias ? "1st" : "lst", act);
        std::printf("%-42s | %9.2f %9.2f %8.2f  %s\n", name, vlight, vheavy, vmax - vmin, mono ? "yes" : "no");
    }
    return 0;
}
