// Map captured exe1ne_ calls back to parsed .pre networks and validate the
// standalone C++ forward pass against every captured original invocation.
#include "scap/PrecalcNetwork.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

namespace {

uint32_t bits(float value)
{
    uint32_t result;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}

std::string key(uint32_t a, uint32_t b, uint32_t c, int ni, int h1, int h2, int no)
{
    char buffer[128];
    std::snprintf(buffer, sizeof(buffer), "%08x,%08x,%08x:%d,%d,%d,%d",
                  a, b, c, ni, h1, h2, no);
    return buffer;
}

double floatFromBits(uint32_t value)
{
    float result;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc != 3) {
        std::fprintf(stderr, "usage: %s <bank.pre> <exe1ne.log>\n", argv[0]);
        return 2;
    }
    scap::PrecalcNetworkLoader loader;
    const auto loaded = loader.loadFile(argv[1]);
    if (!loaded.ok)
        return 1;

    std::map<std::string, std::vector<int>> bySignature;
    for (std::size_t i = 0; i < loaded.bank.networks.size(); ++i) {
        const auto &net = loaded.bank.networks[i];
        if (net.weights.size() < 3 || net.topology.size() != 4)
            continue;
        bySignature[key(bits(net.weights[0]), bits(net.weights[1]), bits(net.weights[2]),
                        net.topology[0], net.topology[1], net.topology[2], net.topology[3])]
            .push_back(static_cast<int>(i));
    }

    std::vector<int> networkGroup(loaded.bank.networks.size(), -1);
    for (const auto &group : loaded.bank.groups)
        for (int n = group.firstNetworkIndex;
             n < group.firstNetworkIndex + group.networkCount
                 && n < static_cast<int>(networkGroup.size());
             ++n)
            networkGroup[static_cast<std::size_t>(n)] = group.code;

    std::ifstream stream(argv[2]);
    std::string line;
    int calls = 0, matched = 0, ambiguous = 0;
    double maxError = 0.0;
    std::map<int, int> groupCounts;
    std::map<std::pair<int, int>, int> networkCounts;
    std::vector<std::pair<int, int>> sequence;
    std::map<int, std::vector<std::pair<double, double>>> inputExtents;
    std::map<int, std::pair<double, double>> outputExtents;
    while (std::getline(stream, line)) {
        int call, ni, h1, h2, no;
        unsigned w0, w1, w2, outBits;
        if (std::sscanf(line.c_str(),
                        "call=%d w=%x,%x,%x topo=%d,%d,%d,%d",
                        &call, &w0, &w1, &w2, &ni, &h1, &h2, &no) != 8)
            continue;
        ++calls;
        const auto it = bySignature.find(key(w0, w1, w2, ni, h1, h2, no));
        if (it == bySignature.end())
            continue;
        if (it->second.size() != 1) {
            ++ambiguous;
            continue;
        }
        const int networkIndex = it->second.front();
        const auto &net = loaded.bank.networks.at(static_cast<std::size_t>(networkIndex));
        const int groupCode = networkGroup.at(static_cast<std::size_t>(networkIndex));
        ++matched;
        ++groupCounts[groupCode];
        ++networkCounts[{groupCode, networkIndex}];
        if (sequence.empty() || sequence.back() != std::make_pair(groupCode, networkIndex))
            sequence.push_back({groupCode, networkIndex});

        const std::size_t inPos = line.find(" in=");
        const std::size_t outPos = line.find(" out=");
        if (inPos == std::string::npos || outPos == std::string::npos)
            continue;
        std::vector<double> physical;
        std::stringstream inputs(line.substr(inPos + 4, outPos - inPos - 4));
        std::string token;
        for (int i = 0; i < ni && std::getline(inputs, token, ','); ++i) {
            const uint32_t raw = static_cast<uint32_t>(std::stoul(token, nullptr, 16));
            const double normalized = floatFromBits(raw);
            const auto range = net.inputRanges.at(static_cast<std::size_t>(i));
            physical.push_back(range.first + 0.5 * (normalized + 1.0) * (range.second - range.first));
        }
        if (static_cast<int>(physical.size()) != ni)
            continue;
        if (std::sscanf(line.c_str() + outPos, " out=%x", &outBits) != 1)
            continue;
        const double oracle = floatFromBits(outBits);
        const double value = net.evaluate(physical, scap::NeuralActivation::SoftSign);
        const double cpp = 2.0 * (value - net.outputRange.first)
            / (net.outputRange.second - net.outputRange.first) - 1.0;
        maxError = std::max(maxError, std::fabs(cpp - oracle));
        auto &extents = inputExtents[groupCode];
        if (extents.empty())
            extents.assign(physical.size(),
                           {std::numeric_limits<double>::max(),
                            std::numeric_limits<double>::lowest()});
        for (std::size_t i = 0; i < physical.size(); ++i) {
            extents[i].first = std::min(extents[i].first, physical[i]);
            extents[i].second = std::max(extents[i].second, physical[i]);
        }
        const double oraclePhysical = net.outputRange.first
            + 0.5 * (oracle + 1.0) * (net.outputRange.second - net.outputRange.first);
        auto oit = outputExtents.find(groupCode);
        if (oit == outputExtents.end())
            outputExtents[groupCode] = {oraclePhysical, oraclePhysical};
        else {
            oit->second.first = std::min(oit->second.first, oraclePhysical);
            oit->second.second = std::max(oit->second.second, oraclePhysical);
        }
    }

    std::printf("calls=%d matched=%d ambiguous=%d max_forward_error=%.9g\n",
                calls, matched, ambiguous, maxError);
    std::printf("groups:\n");
    for (const auto &[group, count] : groupCounts) {
        int distinct = 0;
        for (const auto &[groupNetwork, ignored] : networkCounts) {
            (void)ignored;
            if (groupNetwork.first == group)
                ++distinct;
        }
        std::printf("  group=%d calls=%d distinct_networks=%d\n",
                    group, count, distinct);
        const scap::PrecalcGroup *meta = loaded.bank.groupByCode(group);
        const auto ext = inputExtents.find(group);
        if (meta != nullptr && ext != inputExtents.end()) {
            std::printf("    inputs:");
            for (std::size_t i = 0;
                 i < meta->inputCodes.size() && i < ext->second.size(); ++i)
                std::printf(" %d=[%.7g..%.7g]", meta->inputCodes[i],
                            ext->second[i].first, ext->second[i].second);
            const auto out = outputExtents.at(group);
            std::printf(" output=[%.7g..%.7g]\n", out.first, out.second);
        }
        std::printf("    networks:");
        for (const auto &[groupNetwork, networkCount] : networkCounts)
            if (groupNetwork.first == group)
                std::printf(" %d(x%d)", groupNetwork.second, networkCount);
        std::printf("\n");
    }
    std::printf("\nsequence transitions (first 120):\n");
    for (std::size_t i = 0; i < sequence.size() && i < 120; ++i)
        std::printf("  %zu group=%d network=%d count=%d\n", i,
                    sequence[i].first, sequence[i].second,
                    networkCounts[sequence[i]]);
    return 0;
}
