// Decide how the original perfne_ combines a group's networks.
//
// The .pre metadata splits a group into N equal blocks; inside a block the
// first network is the "parent" (nin inputs) and the rest are refinements
// (nin+1 inputs) whose extra input is fed a previous output. This probe
// evaluates several candidate combination rules at a given weight so they can
// be compared against the values captured from the real library.
#include "scap/PrecalcNetwork.h"
#include "scap/ScapInputParser.h"
#include "scap/ScapTypes.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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

std::unordered_map<int, double> buildInputs(const ScapCase &c, double w,
                                            double v1vr, double v2vs)
{
    const double elevationFt = bv(c, "RWYD", 1, 0.0);
    const double qnhHpa = bv(c, "XMET", 5, 1013.25);
    const double paFt =
        elevationFt + 145366.45 * (1.0 - std::pow(qnhHpa / 1013.25, 0.190284));
    const double paM = paFt * 0.3048;
    const double oatC = bv(c, "XMET", 1, 15.0);
    const auto configIt = c.stringFields.find("FDCFGI");
    const std::string config =
        configIt == c.stringFields.end() ? std::string() : configIt->second;
    const double configCode = config.find("1+F") != std::string::npos
        ? 2.0
        : (config.find("CONF 2") != std::string::npos ? 3.0 : bv(c, "CONF", 1, 4.0));

    std::unordered_map<int, double> in;
    in[2] = configCode;
    in[3] = oatC - (15.0 - 0.0065 * paM);
    in[4] = paM;
    in[5] = -bv(c, "XMET", 2, 0.0) * 0.514444;
    in[6] = bv(c, "RWYD", 6, 0.0) / 100.0;
    in[7] = w;
    in[8] = v1vr;
    in[9] = v2vs;
    in[14] = std::max(1.0, bv(c, "CONF", 5, 0.0));
    in[16] = std::clamp(3.0 - bv(c, "CONF", 4, 2.0), 1.0, 2.0);
    in[29] = bv(c, "POPT", 28, 1.13) - 1.0;
    const double obstacle = bv(c, "OBSD", 1, 0.0) >= 0.5
        ? std::max(0.0, bv(c, "OBSD", 3, 0.0))
        : 0.0;
    in[11] = obstacle;
    in[12] = obstacle;
    in[30] = bv(c, "POPT", 51, 1.0);
    in[31] = 1.0;
    in[32] = 0.0;
    return in;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 5) {
        std::fprintf(stderr,
                     "usage: %s <case.IN> <bank.pre> <groupCode> <weight>"
                     " [v1vr] [v2vs] [oracle]\n",
                     argv[0]);
        return 2;
    }
    const int groupCode = std::atoi(argv[3]);
    const double weight = std::atof(argv[4]);
    const double v1vr = argc >= 6 ? std::atof(argv[5]) : 1.0;
    const double v2vs = argc >= 7 ? std::atof(argv[6]) : 1.13;
    const double oracle = argc >= 8 ? std::atof(argv[7]) : 0.0;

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
    const PrecalcGroup *g = bank.groupByCode(groupCode);
    if (!g) {
        std::fprintf(stderr, "group %d not found\n", groupCode);
        return 1;
    }

    const auto in = buildInputs(c, weight, v1vr, v2vs);
    std::vector<double> physical;
    for (int code : g->inputCodes)
        physical.push_back(in.at(code));
    const int nin = static_cast<int>(physical.size());

    const int begin = g->firstNetworkIndex;
    // Blocks are equal-sized runs that each start with an nin-input parent.
    std::vector<int> blockStarts;
    for (int n = begin; n < begin + g->networkCount; ++n) {
        if (bank.networks.at(static_cast<std::size_t>(n)).inputCount() == nin)
            blockStarts.push_back(n);
    }
    std::printf("group %d: %d nets, %zu blocks, weight=%.1f v1vr=%.4f v2vs=%.4f\n",
                groupCode, g->networkCount, blockStarts.size(), weight, v1vr, v2vs);
    if (oracle != 0.0)
        std::printf("oracle = %.5f\n", oracle);
    std::printf("\n%-7s %-7s %12s %12s %12s %12s\n",
                "block", "nets", "parent", "seq-refine", "pick-child", "mean-child");

    double sumParent = 0.0, sumSeq = 0.0, sumPick = 0.0;
    int blocks = 0;
    for (std::size_t b = 0; b < blockStarts.size(); ++b) {
        const int start = blockStarts.at(b);
        const int stop = (b + 1 < blockStarts.size())
            ? blockStarts.at(b + 1)
            : begin + g->networkCount;

        const NeuralNetwork &parent = bank.networks.at(static_cast<std::size_t>(start));
        const double parentValue = parent.evaluate(physical, NeuralActivation::Logistic);

        // (a) apply every refinement in file order, chaining the output
        double sequential = parentValue;
        // (b) use only the refinement whose extra-input band contains the parent
        double picked = parentValue;
        double pickWidth = std::numeric_limits<double>::max();
        // (c) average of all refinements fed the parent output
        double childSum = 0.0;
        int childCount = 0;
        for (int n = start + 1; n < stop; ++n) {
            const NeuralNetwork &child = bank.networks.at(static_cast<std::size_t>(n));
            if (child.inputCount() != nin + 1)
                continue;
            std::vector<double> q = physical;
            q.push_back(sequential);
            sequential = child.evaluate(q, NeuralActivation::Logistic);

            std::vector<double> qp = physical;
            qp.push_back(parentValue);
            const double childValue = child.evaluate(qp, NeuralActivation::Logistic);
            childSum += childValue;
            ++childCount;
            const auto band = child.inputRanges.at(static_cast<std::size_t>(nin));
            const double width = band.second - band.first;
            if (parentValue >= band.first && parentValue <= band.second && width < pickWidth) {
                pickWidth = width;
                picked = childValue;
            }
        }
        const double meanChild = childCount ? childSum / childCount : parentValue;
        std::printf("%-7zu %-7d %12.4f %12.4f %12.4f %12.4f\n",
                    b, stop - start, parentValue, sequential, picked, meanChild);
        sumParent += parentValue;
        sumSeq += sequential;
        sumPick += picked;
        ++blocks;
    }

    if (blocks > 0) {
        std::printf("\n%-15s %12.4f\n", "mean(parent)", sumParent / blocks);
        std::printf("%-15s %12.4f\n", "mean(seq)", sumSeq / blocks);
        std::printf("%-15s %12.4f\n", "mean(pick)", sumPick / blocks);
    }
    return 0;
}
