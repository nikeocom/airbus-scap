#pragma once

#include "scap/ScapTypes.h"

#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace scap {

// Activation ("sigmoid") transforms reverse-engineered from the OCTOPUS
// scap_octopus_linux.so evaluator (calcne_ + sigeto_/sigtto_/sigrto_).
// All three squash the real line into (0, 1):
//   Logistic (sigeto_) : 1 / (1 + e^-x)
//   ArcTan   (sigtto_) : (atan(x * pi/4) / (pi/2) + 1) / 2
//   SoftSign (sigrto_) : (x / (|x| + 2) + 1) / 2
enum class NeuralActivation {
    Linear = 0,
    Logistic = 1,
    ArcTan = 2,
    SoftSign = 3,
};

double applyActivation(NeuralActivation activation, double x);

// Physical meaning of a precalc input-variable code, inferred from the input
// normalization ranges observed across the neural banks. Codes are the small
// integers listed in each group's metadata (e.g. {8,9,7,3,4,6,16,14,2}).
std::string precalcVariableName(int code);

// A single feed-forward network (one grid node inside a precalc group).
struct NeuralNetwork {
    int id = 0;
    std::vector<int> topology;                          // e.g. {9, 21, 21, 1}
    std::vector<std::pair<double, double>> inputRanges; // size == topology.front()
    std::pair<double, double> outputRange = {0.0, 0.0};
    double tolerance = 0.0;
    std::vector<float> weights; // flat, per layer: (nin+1)*nout, bias last

    int inputCount() const { return topology.empty() ? 0 : topology.front(); }
    long long weightCount() const;

    // Faithful reproduction of the binary forward pass: normalize each input
    // into [-1, 1] using inputRanges, apply SoftSign to hidden layers, keep the
    // scalar output layer linear, then denormalize it from [-4, 4] using
    // outputRange and apply tolerance as a percentage correction.
    double evaluate(const std::vector<double> &physicalInputs, NeuralActivation activation) const;
};

// Physical class of a precalc group's scalar output, inferred from the union of
// the trained output ranges of its networks.
enum class PrecalcOutputKind {
    Unknown,
    Speed,     // ~40..115 m/s  (V-speeds: VMU/VMC/VR/VLOF/V2 ...)
    Distance,  // ~100..8000 m  (TOD/ASD/field lengths)
    Gradient,  // ~0..2.5       (climb gradients / ratios)
};

PrecalcOutputKind precalcOutputKind(double lo, double hi);
std::string precalcOutputKindName(PrecalcOutputKind kind);

// A precalc "group": a set of grid-node networks that share the same input
// variable codes and are interpolated across the group's discretization axes.
struct PrecalcGroup {
    int code = 0;
    int firstNetworkIndex = 0;
    int networkCount = 0;
    std::vector<int> inputCodes;                 // physical variable code for each network input
    std::vector<std::vector<int>> rawAxisRecords; // remaining metadata records (grid definition)
    std::pair<double, double> outputRange = {0.0, 0.0}; // union across the group's networks

    // A group's networks are cut into equal blocks, one per runway condition the
    // bank was trained for, and a run answers out of a single block from first
    // call to last. blockConditionCodes lists the condition code of each block
    // in order, straight out of the group's metadata; its length is the number
    // of blocks. Groups that do not depend on the runway hold one block.
    std::vector<int> blockConditionCodes;

    int blockCount() const
    {
        return blockConditionCodes.empty() ? 1 : static_cast<int>(blockConditionCodes.size());
    }

    int networksPerBlock() const { return networkCount / blockCount(); }

    // Index of the block trained for the given condition code, or -1.
    int blockForConditionCode(int conditionCode) const;

    // Every block holds one network trained over the whole block followed by
    // one refinement network per entry below, in this order. A refinement takes
    // the block network's answer as an extra input and replaces it. The key
    // says which quantity the entry stands for and the level which of its
    // values; the group header lists them as a key with its levels, and the
    // levels add up to the number of refinements in a block exactly.
    struct Refinement {
        int key = 0;
        int level = 0;
        int offsetInBlock = 0; // 1-based, the block network being 0
    };
    std::vector<Refinement> refinements;

    // The refinement standing for the runway, which is the only one any traced
    // takeoff run reaches. Returns nullptr where the group carries none, and
    // those groups are exactly the ones no run ever refined.
    const Refinement *runwayRefinement() const;

    PrecalcOutputKind outputKind() const { return precalcOutputKind(outputRange.first, outputRange.second); }
};

struct PrecalcBank {
    int format = 0;
    std::string checksum;
    std::string aircraftId;
    std::vector<NeuralNetwork> networks;
    std::vector<PrecalcGroup> groups;

    const PrecalcGroup *groupByCode(int code) const;

    // Evaluate a precalc group for a query expressed as physical values keyed by
    // input-variable code (see precalcVariableName). Mirrors perfne_: the first
    // network whose trained box covers the query is evaluated on its own, with
    // no blending across the group. Returns false in *ok when the group/codes
    // are unknown.
    // block picks the runway-condition block (see PrecalcGroup). Groups holding
    // a single block ignore it.
    double evaluateGroup(int groupCode,
                         const std::unordered_map<int, double> &inputsByCode,
                         bool *ok = nullptr,
                         NeuralActivation activation = NeuralActivation::SoftSign,
                         int block = 0) const;

    // Partition-of-unity blend across the group's networks, kept for comparison
    // against the single-network selection recovered from the exe1ne_ trace.
    double evaluateGroupBlended(int groupCode,
                                const std::unordered_map<int, double> &inputsByCode,
                                bool *ok = nullptr,
                                NeuralActivation activation = NeuralActivation::SoftSign) const;

    // Previous regular-grid multilinear selector, kept for comparison/testing.
    // The adaptive sub-box selector in evaluateGroup supersedes it.
    double evaluateGroupLegacy(int groupCode,
                               const std::unordered_map<int, double> &inputsByCode,
                               bool *ok = nullptr,
                               NeuralActivation activation = NeuralActivation::SoftSign) const;
};

class PrecalcNetworkLoader {
public:
    struct LoadResult {
        PrecalcBank bank;
        std::vector<Diagnostic> diagnostics;
        bool ok = false;
    };

    LoadResult loadFile(const std::string &path) const;
    LoadResult parse(const std::string &payload, const std::string &source = {}) const;
};

} // namespace scap
