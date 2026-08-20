// Locate the parsed .pre network whose first weights match an exe1ne_ dump.
#include "scap/PrecalcNetwork.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

int main(int argc, char **argv)
{
    if (argc == 3) {
        scap::PrecalcNetworkLoader loader;
        const auto loaded = loader.loadFile(argv[1]);
        if (!loaded.ok)
            return 1;
        const int index = std::atoi(argv[2]);
        const auto &net = loaded.bank.networks.at(static_cast<std::size_t>(index));
        std::printf("network=%d id=%d topology=", index, net.id);
        for (int n : net.topology)
            std::printf("%d,", n);
        std::printf(" output=[%.9g,%.9g]\ninputs:\n",
                    net.outputRange.first, net.outputRange.second);
        for (std::size_t i = 0; i < net.inputRanges.size(); ++i)
            std::printf("  %zu [%.9g..%.9g]\n", i,
                        net.inputRanges[i].first, net.inputRanges[i].second);
        return 0;
    }
    if (argc < 5) {
        std::fprintf(stderr, "usage: %s <bank.pre> <network-index> | <bank.pre> <w0> <w1> <w2>\n", argv[0]);
        return 2;
    }
    scap::PrecalcNetworkLoader loader;
    const auto loaded = loader.loadFile(argv[1]);
    if (!loaded.ok)
        return 1;
    const double wanted[3] = {std::atof(argv[2]), std::atof(argv[3]), std::atof(argv[4])};
    for (std::size_t ni = 0; ni < loaded.bank.networks.size(); ++ni) {
        const auto &net = loaded.bank.networks[ni];
        if (net.weights.size() < 3)
            continue;
        bool match = true;
        for (int i = 0; i < 3; ++i)
            match = match && std::fabs(net.weights[static_cast<std::size_t>(i)] - wanted[i]) < 1e-5;
        if (!match)
            continue;
        int groupCode = -1;
        for (const auto &group : loaded.bank.groups)
            if (static_cast<int>(ni) >= group.firstNetworkIndex
                && static_cast<int>(ni) < group.firstNetworkIndex + group.networkCount)
                groupCode = group.code;
        std::printf("network=%zu id=%d group=%d topology=", ni, net.id, groupCode);
        for (int n : net.topology)
            std::printf("%d,", n);
        std::printf(" output=[%.9g,%.9g] tolerance=%.9g\n",
                    net.outputRange.first, net.outputRange.second, net.tolerance);
        if (net.inputCount() == 8) {
            const double captured[8] = {
                -0.9999258518218994, 1.0, -0.03287196904420853,
                -0.5319138169288635, -0.02857142686843872,
                1.0, -1.0, -1.0};
            std::vector<double> physical(8);
            for (int i = 0; i < 8; ++i) {
                const auto range = net.inputRanges[static_cast<std::size_t>(i)];
                physical[static_cast<std::size_t>(i)] =
                    range.first + 0.5 * (captured[i] + 1.0) * (range.second - range.first);
            }
            const double physicalOutput = net.evaluate(physical, scap::NeuralActivation::SoftSign);
            const double normalizedOutput =
                2.0 * (physicalOutput - net.outputRange.first)
                    / (net.outputRange.second - net.outputRange.first) - 1.0;
            std::printf("captured-input eval: physical=%.9g normalized=%.9g (oracle normalized=0.659204125)\n",
                        physicalOutput, normalizedOutput);
        }
    }
    return 0;
}
