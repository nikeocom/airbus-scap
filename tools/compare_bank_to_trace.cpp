// Evaluate every precalc group of a bank at one operating point and print the
// result next to the value the original library produced there.
//
// The reference column comes from a traced run of scap_octopus_linux.so: each
// perfne_(code, weight, V1/VR, V2/VS) call is followed by aadine_(code, value),
// so the library's own answer per quantity code is observable. Feeding the same
// point through our loader shows, per code, whether the bank reader and the
// network selection agree with the original rather than only the final .OUT.
//
// Build (after cmake --build build):
//   c++ -std=c++17 -O2 -Isrc/scap_core/include tools/compare_bank_to_trace.cpp \
//       build/src/scap_core/libscap_core.a -o build/compare_bank_to_trace
#include "scap/PrecalcNetwork.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <vector>

using namespace scap;

int main(int argc, char **argv)
{
    if (argc < 2) {
        std::fprintf(stderr,
                     "usage: %s <bank.pre> [code=value ...]\n"
                     "  input codes default to the traced TEST_1 point\n",
                     argv[0]);
        return 2;
    }

    PrecalcNetworkLoader loader;
    const auto loaded = loader.loadFile(argv[1]);
    if (!loaded.ok) {
        std::fprintf(stderr, "load failed: %s\n", argv[1]);
        return 1;
    }
    const PrecalcBank &bank = loaded.bank;

    // TEST_1 at the reported take-off weight, as seen in the trace.
    std::unordered_map<int, double> inputs = {
        {7, 78755.37},
    };
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        const std::size_t split = arg.find('=');
        if (split == std::string::npos) {
            std::fprintf(stderr, "expected code=value, got %s\n", argv[i]);
            return 2;
        }
        inputs[std::atoi(arg.substr(0, split).c_str())] = std::atof(arg.substr(split + 1).c_str());
    }

    std::printf("bank %s: %zu groups\n", argv[1], bank.groups.size());
    std::printf("inputs:");
    for (const auto &entry : inputs)
        std::printf(" %d=%g", entry.first, entry.second);
    std::printf("\n\n%5s %6s  %14s  %s\n", "code", "nets", "value", "inputCodes");

    for (const PrecalcGroup &group : bank.groups) {
        bool ok = false;
        const double value = bank.evaluateGroup(group.code, inputs, &ok);
        std::printf("%5d %6d  ", group.code, group.networkCount);
        if (ok)
            std::printf("%14.5f  ", value);
        else
            std::printf("%14s  ", "n/a");
        for (const int code : group.inputCodes)
            std::printf("%d ", code);
        std::printf("\n");
    }
    return 0;
}
