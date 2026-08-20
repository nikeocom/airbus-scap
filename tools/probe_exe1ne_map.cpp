// Map every exe1ne_ call captured from the original library back onto our
// parsed .pre bank: which group, which network inside that group, and whether
// our forward pass reproduces the logged output for the logged inputs.
//
// This separates the two possible failure modes: picking the wrong network
// (selection) versus evaluating it wrongly (arithmetic).
#include "scap/PrecalcNetwork.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace scap;

namespace {

float hexToFloat(const std::string &word)
{
    const unsigned int bits =
        static_cast<unsigned int>(std::strtoul(word.c_str(), nullptr, 16));
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

std::string field(const std::string &line, const char *key)
{
    const std::size_t at = line.find(key);
    if (at == std::string::npos)
        return {};
    const std::size_t start = at + std::strlen(key);
    const std::size_t end = line.find(' ', start);
    return line.substr(start, end == std::string::npos ? std::string::npos : end - start);
}

std::vector<std::string> splitCommas(const std::string &text)
{
    std::vector<std::string> parts;
    std::stringstream stream(text);
    std::string item;
    while (std::getline(stream, item, ','))
        parts.push_back(item);
    return parts;
}

struct Located {
    int network = -1;
    int group = -1;
    int indexInGroup = -1;
    int blockIndex = -1;
    int indexInBlock = -1;
};

// Candidate forward-pass conventions. The .pre stream only says how many
// weights each neuron owns, not where the bias sits or which sigmoid was used,
// so the convention has to be recovered from captured input/output pairs.
struct Convention {
    const char *name;
    bool biasFirst;
    int activation;   // 0 logistic, 1 arctan, 2 softsign, 3 tanh
    bool activateOutput;
};

double activate(int kind, double x)
{
    switch (kind) {
    case 0: return 1.0 / (1.0 + std::exp(-x));
    case 1: return (std::atan(x * M_PI / 4.0) / (M_PI / 2.0) + 1.0) / 2.0;
    case 2: return (x / (std::fabs(x) + 2.0) + 1.0) / 2.0;
    case 3: return std::tanh(x);
    default: break;
    }
    return x;
}

// Forward pass straight from the normalised inputs the library logged, so the
// physical<->normalised round trip cannot mask a convention mismatch.
double forward(const NeuralNetwork &net, const std::vector<double> &normalizedInputs,
               const Convention &convention)
{
    std::vector<double> activations = normalizedInputs;
    long long pos = 0;
    for (std::size_t layer = 0; layer + 1 < net.topology.size(); ++layer) {
        const int ni = net.topology.at(layer);
        const int no = net.topology.at(layer + 1);
        const bool outputLayer = layer + 2 == net.topology.size();
        if (static_cast<int>(activations.size()) != ni)
            return std::numeric_limits<double>::quiet_NaN();
        std::vector<double> next(static_cast<std::size_t>(no));
        for (int j = 0; j < no; ++j) {
            double sum = 0.0;
            if (convention.biasFirst) {
                sum = net.weights.at(static_cast<std::size_t>(pos++));
                for (int k = 0; k < ni; ++k)
                    sum += net.weights.at(static_cast<std::size_t>(pos++)) * activations.at(k);
            } else {
                for (int k = 0; k < ni; ++k)
                    sum += net.weights.at(static_cast<std::size_t>(pos++)) * activations.at(k);
                sum += net.weights.at(static_cast<std::size_t>(pos++));
            }
            next[static_cast<std::size_t>(j)] =
                (outputLayer && !convention.activateOutput)
                    ? sum
                    : activate(convention.activation, sum);
        }
        activations = next;
    }
    return activations.empty() ? 0.0 : activations.front();
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <bank.pre> <exe1ne.log> [--per-call]\n", argv[0]);
        return 2;
    }
    const bool perCall = argc >= 4 && std::string(argv[3]) == "--per-call";
    // --physical <groupCode>: denormalise the logged inputs back to physical
    // units so the library's own query vector can be compared against
    // buildPrecalcInputs.
    const int physicalGroup =
        (argc >= 5 && std::string(argv[3]) == "--physical") ? std::atoi(argv[4]) : -1;

    PrecalcNetworkLoader loader;
    const auto loaded = loader.loadFile(argv[1]);
    if (!loaded.ok) {
        std::fprintf(stderr, "failed to load %s\n", argv[1]);
        return 1;
    }
    const PrecalcBank &bank = loaded.bank;

    const auto locate = [&](float w0, float w1, float w2) {
        Located found;
        for (std::size_t n = 0; n < bank.networks.size(); ++n) {
            const NeuralNetwork &net = bank.networks.at(n);
            if (net.weights.size() < 3)
                continue;
            if (std::fabs(net.weights[0] - w0) > 1e-6
                || std::fabs(net.weights[1] - w1) > 1e-6
                || std::fabs(net.weights[2] - w2) > 1e-6)
                continue;
            found.network = static_cast<int>(n);
            for (const PrecalcGroup &group : bank.groups) {
                if (found.network < group.firstNetworkIndex
                    || found.network >= group.firstNetworkIndex + group.networkCount)
                    continue;
                found.group = group.code;
                found.indexInGroup = found.network - group.firstNetworkIndex;
                const int nin = static_cast<int>(group.inputCodes.size());
                int block = -1;
                int indexInBlock = -1;
                for (int k = group.firstNetworkIndex; k <= found.network; ++k) {
                    if (bank.networks.at(static_cast<std::size_t>(k)).inputCount() == nin) {
                        ++block;
                        indexInBlock = 0;
                    } else {
                        ++indexInBlock;
                    }
                }
                found.blockIndex = block;
                found.indexInBlock = indexInBlock;
                break;
            }
            return found;
        }
        return found;
    };

    std::ifstream log(argv[2]);
    if (!log) {
        std::fprintf(stderr, "failed to open %s\n", argv[2]);
        return 1;
    }

    struct GroupStat {
        int calls = 0;
        std::map<int, int> networkHits;   // index-in-group -> count
        double maxAbsErr = 0.0;
        double sumAbsErr = 0.0;
        int evaluated = 0;
    };
    std::map<int, GroupStat> stats;
    int unmatched = 0;
    int call = 0;

    if (perCall)
        std::printf("%-6s %-6s %-6s %-6s %-6s %12s %12s %10s\n",
                    "call", "group", "net", "block", "inBlk", "logged", "ours", "err");

    std::string line;
    while (std::getline(log, line)) {
        if (line.find("w=") == std::string::npos)
            continue;
        const std::vector<std::string> weightWords = splitCommas(field(line, "w="));
        if (weightWords.size() < 3)
            continue;
        const Located found = locate(hexToFloat(weightWords[0]),
                                     hexToFloat(weightWords[1]),
                                     hexToFloat(weightWords[2]));
        if (found.network < 0) {
            ++unmatched;
            ++call;
            continue;
        }

        GroupStat &stat = stats[found.group];
        ++stat.calls;
        ++stat.networkHits[found.indexInGroup];

        // Re-run our forward pass on the logged (already normalised) inputs.
        const NeuralNetwork &net = bank.networks.at(static_cast<std::size_t>(found.network));
        const std::vector<std::string> inputWords = splitCommas(field(line, "in="));
        const double logged = hexToFloat(field(line, "out="));
        double ours = 0.0;
        bool haveOurs = false;
        if (static_cast<int>(inputWords.size()) == net.inputCount()) {
            std::vector<double> physical(inputWords.size());
            for (std::size_t i = 0; i < inputWords.size(); ++i) {
                const auto range = net.inputRanges.at(i);
                const double unit = 0.5 * (hexToFloat(inputWords[i]) + 1.0);
                physical[i] = range.first + unit * (range.second - range.first);
            }
            const double value = net.evaluate(physical, NeuralActivation::SoftSign);
            // Undo the physical mapping and the stored tolerance to compare in
            // the same normalised space the library logs.
            const double span = net.outputRange.second - net.outputRange.first;
            ours = span > 0.0
                ? 8.0 * ((value / (1.0 + 0.01 * net.tolerance)) - net.outputRange.first) / span - 4.0
                : 0.0;
            haveOurs = true;
            const double err = std::fabs(ours - logged);
            stat.sumAbsErr += err;
            stat.maxAbsErr = std::max(stat.maxAbsErr, err);
            ++stat.evaluated;
        }

        if (found.group == physicalGroup
            && static_cast<int>(inputWords.size()) == net.inputCount()) {
            const PrecalcGroup *group = bank.groupByCode(found.group);
            std::printf("call %-5d", call);
            for (std::size_t i = 0; i < inputWords.size(); ++i) {
                const auto range = net.inputRanges.at(i);
                const double unit = 0.5 * (hexToFloat(inputWords[i]) + 1.0);
                const double value = range.first + unit * (range.second - range.first);
                const int code = (group != nullptr && i < group->inputCodes.size())
                    ? group->inputCodes.at(i)
                    : -1;
                std::printf("  %d=%.7f", code, value);
            }
            const double span = net.outputRange.second - net.outputRange.first;
            std::printf("  -> %.7f\n",
                        (net.outputRange.first + 0.125 * (logged + 4.0) * span)
                            * (1.0 + 0.01 * net.tolerance));
        }

        if (perCall) {
            std::printf("%-6d %-6d %-6d %-6d %-6d %12.5f", call, found.group,
                        found.indexInGroup, found.blockIndex, found.indexInBlock, logged);
            if (haveOurs)
                std::printf(" %12.5f %10.5f\n", ours, ours - logged);
            else
                std::printf(" %12s %10s\n", "-", "-");
        }
        ++call;
    }

    // Sweep the plausible forward-pass conventions against the captured pairs.
    {
        static const Convention conventions[] = {
            {"bias-first logistic",  true,  0, false},
            {"bias-first arctan",    true,  1, false},
            {"bias-first softsign",  true,  2, false},
            {"bias-first tanh",      true,  3, false},
            {"bias-last  logistic",  false, 0, false},
            {"bias-last  arctan",    false, 1, false},
            {"bias-last  softsign",  false, 2, false},
            {"bias-last  tanh",      false, 3, false},
            {"bias-first tanh+out",  true,  3, true},
            {"bias-last  tanh+out",  false, 3, true},
        };

        std::ifstream replay(argv[2]);
        struct Score {
            double sumAbs = 0.0;
            double maxAbs = 0.0;
            int count = 0;
        };
        std::vector<Score> scores(sizeof(conventions) / sizeof(conventions[0]));
        std::string row;
        while (std::getline(replay, row)) {
            if (row.find("w=") == std::string::npos)
                continue;
            const std::vector<std::string> weightWords = splitCommas(field(row, "w="));
            if (weightWords.size() < 3)
                continue;
            const Located found = locate(hexToFloat(weightWords[0]),
                                         hexToFloat(weightWords[1]),
                                         hexToFloat(weightWords[2]));
            if (found.network < 0)
                continue;
            const NeuralNetwork &net =
                bank.networks.at(static_cast<std::size_t>(found.network));
            const std::vector<std::string> inputWords = splitCommas(field(row, "in="));
            if (static_cast<int>(inputWords.size()) != net.inputCount())
                continue;
            std::vector<double> normalized(inputWords.size());
            for (std::size_t i = 0; i < inputWords.size(); ++i)
                normalized[i] = hexToFloat(inputWords[i]);
            const double logged = hexToFloat(field(row, "out="));
            for (std::size_t v = 0; v < scores.size(); ++v) {
                const double value = forward(net, normalized, conventions[v]);
                if (!std::isfinite(value))
                    continue;
                const double err = std::fabs(value - logged);
                scores[v].sumAbs += err;
                scores[v].maxAbs = std::max(scores[v].maxAbs, err);
                ++scores[v].count;
            }
        }
        std::printf("forward-pass convention sweep (output space, logged range ~[-4,4])\n");
        std::printf("%-22s %8s %12s %12s\n", "convention", "pts", "meanAbsErr", "maxAbsErr");
        for (std::size_t v = 0; v < scores.size(); ++v) {
            std::printf("%-22s %8d %12.5f %12.5f\n", conventions[v].name, scores[v].count,
                        scores[v].count ? scores[v].sumAbs / scores[v].count : 0.0,
                        scores[v].maxAbs);
        }
        std::printf("\n");
    }

    if (!perCall) {
        std::printf("matched %d calls, %d unmatched\n\n", call - unmatched, unmatched);
        std::printf("%-6s %6s %8s %10s %10s  %s\n",
                    "group", "calls", "distinct", "meanErr", "maxErr", "network indices used");
        for (const auto &[group, stat] : stats) {
            std::printf("%-6d %6d %8zu %10.5f %10.5f  ",
                        group, stat.calls, stat.networkHits.size(),
                        stat.evaluated ? stat.sumAbsErr / stat.evaluated : 0.0,
                        stat.maxAbsErr);
            int shown = 0;
            for (const auto &[index, hits] : stat.networkHits) {
                if (shown++ >= 12) {
                    std::printf("...");
                    break;
                }
                std::printf("%d(x%d) ", index, hits);
            }
            std::printf("\n");
        }
    }
    return 0;
}
