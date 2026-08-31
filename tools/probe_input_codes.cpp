// Lists which physical variable codes the bank's networks actually consume.
//
// The original keeps the case-level inputs in neuron_$INPREA, indexed by the
// same codes, and hands the weight and the two speed ratios to perfne_ as
// arguments instead. Anything the bank asks for that is in neither place has
// to be supplied by the engine, so this prints the codes a group needs and
// marks the ones INPREA was traced holding.

#include "scap/PrecalcNetwork.h"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <string>

int main(int argc, char **argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "usage: probe_input_codes <bank.pre> [group]\n");
        return 2;
    }

    const scap::PrecalcNetworkLoader loader;
    const auto loaded = loader.loadFile(argv[1]);
    if (!loaded.ok) {
        std::fprintf(stderr, "load failed: %s\n", argv[1]);
        return 1;
    }
    const scap::PrecalcBank &bank = loaded.bank;

    // Codes the TEST_1 trace showed INPREA holding, plus the three perfne_
    // passes as arguments.
    const std::set<int> fromCase = {1, 2, 3, 4, 5, 6, 13, 14, 15, 16,
                                    18, 19, 20, 21, 23, 26, 27};
    const std::set<int> fromArguments = {7, 8, 9};

    std::map<int, std::set<int>> groupsByCode;
    for (const scap::PrecalcGroup &group : bank.groups)
        for (int code : group.inputCodes)
            groupsByCode[code].insert(group.code);

    if (argc >= 3) {
        const int wanted = std::atoi(argv[2]);
        const scap::PrecalcGroup *group = bank.groupByCode(wanted);
        if (group == nullptr) {
            std::fprintf(stderr, "no group %d\n", wanted);
            return 1;
        }
        std::printf("group %d takes:", wanted);
        for (int code : group->inputCodes) {
            const char *source = fromCase.count(code)        ? "INPREA"
                                 : fromArguments.count(code) ? "argument"
                                                             : "UNACCOUNTED";
            std::printf(" %d(%s)", code, source);
        }
        std::printf("\n");
        return 0;
    }

    std::printf("%-6s %-12s %s\n", "code", "source", "groups");
    for (const auto &[code, groups] : groupsByCode) {
        const char *source = fromCase.count(code)      ? "INPREA"
                             : fromArguments.count(code) ? "argument"
                                                         : "UNACCOUNTED";
        std::printf("%-6d %-12s", code, source);
        int shown = 0;
        for (int group : groups) {
            if (shown++ == 12) {
                std::printf(" ...");
                break;
            }
            std::printf(" %d", group);
        }
        std::printf("\n");
    }
    return 0;
}
