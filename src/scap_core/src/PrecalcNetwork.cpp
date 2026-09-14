#include "scap/PrecalcNetwork.h"

#include "scap/FileIo.h"
#include "scap/Str.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>

namespace scap {

namespace {

bool isIntToken(const std::string &token)
{
    if (token.empty())
        return false;
    std::size_t i = 0;
    if (token[0] == '-' || token[0] == '+')
        i = 1;
    if (i >= token.size())
        return false;
    for (; i < token.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(token[i])))
            return false;
    }
    return true;
}

bool isFloatToken(const std::string &token)
{
    return str::contains(token, ".") || str::contains(token, "E") || str::contains(token, "e");
}

std::vector<std::string> tokens(const std::string &line)
{
    return str::splitWs(line);
}

bool isSingleIntLine(const std::vector<std::string> &tk)
{
    return tk.size() == 1 && isIntToken(tk.front());
}

bool isIntListLine(const std::vector<std::string> &tk)
{
    if (tk.empty())
        return false;
    for (const std::string &t : tk) {
        if (!isIntToken(t))
            return false;
    }
    return true;
}

bool isTwoFloatLine(const std::vector<std::string> &tk)
{
    return tk.size() == 2 && isFloatToken(tk.at(0)) && isFloatToken(tk.at(1));
}

bool isOneFloatLine(const std::vector<std::string> &tk)
{
    return tk.size() == 1 && isFloatToken(tk.front());
}

} // namespace

double applyActivation(NeuralActivation activation, double x)
{
    switch (activation) {
    case NeuralActivation::Logistic:
        return 1.0 / (1.0 + std::exp(-x));
    case NeuralActivation::ArcTan:
        return (std::atan(x * M_PI / 4.0) / (M_PI / 2.0) + 1.0) / 2.0;
    case NeuralActivation::SoftSign:
        return (x / (std::fabs(x) + 2.0) + 1.0) / 2.0;
    case NeuralActivation::Linear:
        break;
    }
    return x;
}

std::string precalcVariableName(int code)
{
    // Inferred from the union of input-normalization ranges observed across the
    // AE214 banks (see SCAP_DUMP_GROUPS diagnostic):
    //   8:[0.84..1.0]  9:[1.13..1.4]  7:[37000..90000]  3:[-72..70]
    //   4:[-610..2600] 5:[-20.6..7.7] 6:[-0.0105..0.0105] 16:[1..2] 14:[1..3] 2:[2..4]
    switch (code) {
    case 2: return "flap/config setting";        // [2..4] discrete
    case 3: return "ISA deviation";              // OAT minus ISA at pressure altitude
    case 4: return "pressure altitude";          // [-610..2600] m
    case 5: return "tailwind";                   // m/s; [-20.6..7.7] ≈ 40 kt HW .. 15 kt TW
    case 6: return "runway slope";               // [-0.0105..0.0105] fraction
    case 7: return "take-off weight";            // [37000..90000] kg
    case 8: return "V1/VR ratio";                // [0.84..1.0]
    case 9: return "V2/Vs ratio";                // [1.13..1.4]
    case 11: return "obstacle distance";         // group 30 station, metres
    case 12: return "obstacle distance";         // groups 42/43 station, metres
    case 14: return "anti-ice selector";         // [1..3] discrete
    case 16: return "air-conditioning/packs selector"; // [1..2] discrete
    case 29: return "climb-gradient input";      // [0.01..0.27]
    case 30: return "Vref ratio";
    case 31: return "approach speed ratio";
    case 32: return "approach term";
    default: break;
    }
    return "code " + str::number(code);
}

PrecalcOutputKind precalcOutputKind(double lo, double hi)
{
    const double span = hi - lo;
    if (hi <= 3.0 && lo >= -0.5)
        return PrecalcOutputKind::Gradient;
    if (lo >= 30.0 && hi <= 130.0 && span < 90.0)
        return PrecalcOutputKind::Speed;
    if (hi > 130.0)
        return PrecalcOutputKind::Distance;
    return PrecalcOutputKind::Unknown;
}

std::string precalcOutputKindName(PrecalcOutputKind kind)
{
    switch (kind) {
    case PrecalcOutputKind::Speed: return "speed";
    case PrecalcOutputKind::Distance: return "distance";
    case PrecalcOutputKind::Gradient: return "gradient";
    case PrecalcOutputKind::Unknown: break;
    }
    return "unknown";
}

long long NeuralNetwork::weightCount() const
{
    long long total = 0;
    for (std::size_t i = 0; i + 1 < topology.size(); ++i)
        total += static_cast<long long>(topology.at(i) + 1) * topology.at(i + 1);
    return total;
}

double NeuralNetwork::evaluate(const std::vector<double> &physicalInputs, NeuralActivation activation) const
{
    const int nin = inputCount();
    if (nin == 0 || static_cast<int>(physicalInputs.size()) < nin || topology.size() < 2)
        return outputRange.first;

    std::vector<double> activations(static_cast<std::size_t>(nin));
    for (int i = 0; i < nin; ++i) {
        const double lo = inputRanges.at(static_cast<std::size_t>(i)).first;
        const double hi = inputRanges.at(static_cast<std::size_t>(i)).second;
        const double unit = (hi == lo)
            ? 0.5
            : (physicalInputs.at(static_cast<std::size_t>(i)) - lo) / (hi - lo);
        activations[static_cast<std::size_t>(i)] = 2.0 * unit - 1.0;
    }

    // OCTOPUS stores each neuron's parameters as [bias, w0, w1, ...]: the bias
    // is the FIRST value of each neuron's weight block, not the last. Reading it
    // last leaves every network saturated (its output barely moves across its own
    // trained input box); reading it first recovers the smooth, monotonic
    // response that spans the trained output range. See tools/probe_eval.cpp.
    long long pos = 0;
    for (std::size_t layer = 0; layer + 1 < topology.size(); ++layer) {
        const int ni = topology.at(layer);
        const int no = topology.at(layer + 1);
        const bool outputLayer = layer + 2 == topology.size();
        std::vector<double> next(static_cast<std::size_t>(no));
        for (int j = 0; j < no; ++j) {
            double sum = static_cast<double>(weights.at(static_cast<std::size_t>(pos++))); // bias, stored first
            for (int k = 0; k < ni; ++k) {
                sum += static_cast<double>(weights.at(static_cast<std::size_t>(pos++))) * activations.at(static_cast<std::size_t>(k));
            }
            // exe1ne_ invokes calcne_ with mode 2 for hidden layers (apply the
            // selected sigmoid) and mode 1 for the scalar output layer
            // (identity). Applying SoftSign to the output compresses the
            // trained response and destroys the distance/weight sensitivity.
            next[static_cast<std::size_t>(j)] = outputLayer ? sum : applyActivation(activation, sum);
        }
        activations = next;
    }

    // Inputs use [-1, 1], while perlne_ maps the scalar network output from
    // [-4, 4], then applies the network's stored percentage correction before
    // passing it to the next cascade level or the caller.
    const double y = activations.empty() ? 0.0 : activations.front();
    const double physical = outputRange.first
        + 0.125 * (y + 4.0) * (outputRange.second - outputRange.first);
    return physical * (1.0 + 0.01 * tolerance);
}

// The key the runway entry carries. Which quantity it names is not read out of
// the original yet; what is established is that the four groups carrying it are
// exactly the four that ever ran a refinement, that the refinement they ran was
// this entry, and that they ran it on every runway but the dry one — including
// a dry fixture forced wet, which switches it on.
constexpr int kRunwayRefinementKey = 19;

const PrecalcGroup::Refinement *PrecalcGroup::runwayRefinement() const
{
    for (const Refinement &refinement : refinements) {
        if (refinement.key == kRunwayRefinementKey)
            return &refinement;
    }
    return nullptr;
}

int PrecalcGroup::blockForConditionCode(int conditionCode) const
{
    for (std::size_t i = 0; i < blockConditionCodes.size(); ++i) {
        if (blockConditionCodes.at(i) == conditionCode)
            return static_cast<int>(i);
    }
    return blockConditionCodes.empty() && conditionCode >= 0 ? 0 : -1;
}

const PrecalcGroup *PrecalcBank::groupByCode(int code) const
{
    for (const PrecalcGroup &group : groups) {
        if (group.code == code)
            return &group;
    }
    return nullptr;
}

double PrecalcBank::evaluateGroup(int groupCode,
                                  const std::unordered_map<int, double> &inputsByCode,
                                  bool *ok,
                                  NeuralActivation activation,
                                  int block) const
{
    const auto fail = [ok]() {
        if (ok)
            *ok = false;
        return 0.0;
    };

    const PrecalcGroup *group = groupByCode(groupCode);
    if (group == nullptr || group->inputCodes.empty() || group->networkCount <= 0)
        return fail();

    std::vector<double> query(group->inputCodes.size());
    for (std::size_t i = 0; i < group->inputCodes.size(); ++i) {
        const int code = group->inputCodes.at(i);
        const auto it = inputsByCode.find(code);
        if (it == inputsByCode.end())
            return fail();
        query[i] = it->second;
    }

    const int perBlock = group->networksPerBlock();
    const int chosenBlock = std::clamp(block, 0, group->blockCount() - 1);
    const int begin = group->firstNetworkIndex + chosenBlock * perBlock;
    const int end = std::min(begin + perBlock, static_cast<int>(networks.size()));
    if (begin >= end)
        return fail();

    const int nin = static_cast<int>(query.size());

    // perfne_ does not blend a group's networks. The exe1ne_ trace of a full
    // SCAP run (1397 calls across 24 groups, tools/probe_exe1ne_map.cpp) shows
    // exactly one network evaluated per group evaluation: the first whose
    // trained box covers the query. Reproducing that selection matches every
    // logged call bit-exactly, while the previous partition-of-unity blend
    // averaged sub-box networks together and flattened the group's response to
    // pressure altitude and wind.
    int chosen = -1;
    int nearest = -1;
    double nearestDistance = std::numeric_limits<double>::max();
    for (int n = begin; n < end && chosen < 0; ++n) {
        const NeuralNetwork &net = networks.at(static_cast<std::size_t>(n));
        if (static_cast<int>(net.inputRanges.size()) != nin)
            continue;
        bool inside = true;
        double outsideDistance = 0.0;
        for (int i = 0; i < nin; ++i) {
            const double lo = net.inputRanges.at(static_cast<std::size_t>(i)).first;
            const double hi = net.inputRanges.at(static_cast<std::size_t>(i)).second;
            const double span = hi - lo;
            const double denom = span > 0.0 ? span : 1.0;
            const double value = query.at(static_cast<std::size_t>(i));
            if (value < lo) {
                inside = false;
                outsideDistance += (lo - value) / denom;
            } else if (value > hi) {
                inside = false;
                outsideDistance += (value - hi) / denom;
            }
        }
        if (inside) {
            chosen = n;
        } else if (outsideDistance < nearestDistance) {
            nearestDistance = outsideDistance;
            nearest = n;
        }
    }

    const int selected = chosen >= 0 ? chosen : nearest;
    if (selected < 0)
        return fail();
    const double blockValue =
        networks.at(static_cast<std::size_t>(selected)).evaluate(query, activation);

    // perfne_ seeds the answer with the block network's value and then walks the
    // whole refinement list, adding what each one moves against that seed:
    //     *param_7 = neuron__PERBAP;
    //     do { exe1ne_(...); *param_7 = (fVar5 - neuron__PERBAP) + *param_7; }
    //     while (local_9fc <= iVar2);
    // Three things follow. Every refinement in the block contributes, not just
    // one. The contributions are differences, not replacements. And no runway
    // test guards the loop. A block carrying a single refinement collapses to
    // the replacement, which is why only the groups holding several diverged.
    // How many entries the loop covers is NBACTI, which loadne_ reads per group
    // and which is not the same as the size of the key/level catalogue the
    // parser recovers: group 17 catalogues 21 but NBACTI caps at 15 by the
    // stride of the input array behind it. Until NBACTI is pinned down, the list
    // stays at the one entry that traced runs support, and the runway test below
    // stands in for it. It is a stand-in and not the original's shape: on a dry
    // runway the traced group 17 equals the bare block network, so whatever
    // NBACTI says there, the deltas come to nothing.
    std::vector<const PrecalcGroup::Refinement *> active;
    const double conditionCode = group->blockConditionCodes.empty()
        ? 1
        : group->blockConditionCodes.at(static_cast<std::size_t>(chosenBlock));
    // Attribution switch: SCAP_REFINE=0 answers with the bare block network.
    const char *refineEnv = std::getenv("SCAP_REFINE");
    const bool applyRefinements = refineEnv == nullptr || *refineEnv != '0';
    if (applyRefinements && conditionCode != 1) {
        if (const PrecalcGroup::Refinement *runway = group->runwayRefinement())
            active.push_back(runway);
    }

    double answer = blockValue;
    for (const PrecalcGroup::Refinement *refinement : active) {
        const int index = begin + refinement->offsetInBlock;
        if (index >= end)
            continue;
        const NeuralNetwork &net = networks.at(static_cast<std::size_t>(index));
        if (static_cast<int>(net.inputRanges.size()) != nin + 1)
            continue;
        std::vector<double> extended = query;
        // The original stores the block network's answer as a single before
        // handing it on, so the refinement sees the rounded one.
        extended.push_back(static_cast<float>(blockValue));
        answer += net.evaluate(extended, activation) - blockValue;
    }

    if (ok)
        *ok = true;
    return answer;
}

double PrecalcBank::evaluateGroupBlended(int groupCode,
                                         const std::unordered_map<int, double> &inputsByCode,
                                         bool *ok,
                                         NeuralActivation activation) const
{
    const auto fail = [ok]() {
        if (ok)
            *ok = false;
        return 0.0;
    };

    const PrecalcGroup *group = groupByCode(groupCode);
    if (group == nullptr || group->inputCodes.empty() || group->networkCount <= 0)
        return fail();

    std::vector<double> query(group->inputCodes.size());
    for (std::size_t i = 0; i < group->inputCodes.size(); ++i) {
        const int code = group->inputCodes.at(i);
        const auto it = inputsByCode.find(code);
        if (it == inputsByCode.end())
            return fail();
        query[i] = it->second;
    }

    const int begin = group->firstNetworkIndex;
    const int end = std::min(begin + group->networkCount, static_cast<int>(networks.size()));
    if (begin >= end)
        return fail();

    const int nin = static_cast<int>(query.size());

    // The OCTOPUS bank is a two-level cascade (see the raw .pre layout):
    //   - level 1: "parent" network(s) with exactly nin physical inputs,
    //     trained over the group's whole domain (e.g. topology {9 21 21 1});
    //   - level 2: refinement networks with nin+1 inputs. Their extra final
    //     input takes the PARENT network's output (its range matches the
    //     output range, e.g. input pair 10 = [50.35..97.48] against output
    //     [50.19..97.58]), and each is trained on a sub-box of the domain.
    // Evaluation therefore runs the parent first, extends the query with the
    // parent value, and refines it through the sub-box networks.
    //
    // Both levels blend with a continuous partition-of-unity: every network
    // whose trained box contains the query contributes with weight
    // tent(q) * specificity, where tent fades linearly from 1 at the box
    // centre to 0 at its *interior* edges (edges on the global domain edge
    // stay at full weight), and specificity = 1/relative-volume favours the
    // refined boxes. This removes the discontinuities of a hard
    // smallest-containing-box selector (group 23 stepped 0.031 -> 0.022
    // across one 500 kg step).
    const auto blendLevel = [&](const std::vector<double> &q, int qn,
                                bool applyTolerance, bool *found) {
        // Global per-axis extent across this level's networks.
        std::vector<double> globalLo(static_cast<std::size_t>(qn), std::numeric_limits<double>::max());
        std::vector<double> globalHi(static_cast<std::size_t>(qn), std::numeric_limits<double>::lowest());
        for (int n = begin; n < end; ++n) {
            const NeuralNetwork &net = networks.at(static_cast<std::size_t>(n));
            if (static_cast<int>(net.inputRanges.size()) != qn)
                continue;
            for (int i = 0; i < qn; ++i) {
                globalLo[static_cast<std::size_t>(i)] = std::min(globalLo[static_cast<std::size_t>(i)], net.inputRanges.at(static_cast<std::size_t>(i)).first);
                globalHi[static_cast<std::size_t>(i)] = std::max(globalHi[static_cast<std::size_t>(i)], net.inputRanges.at(static_cast<std::size_t>(i)).second);
            }
        }

        double weightSum = 0.0;
        double valueSum = 0.0;
        int containedFallback = -1;   // most specific containing box (tent may be 0)
        double containedFallbackVol = std::numeric_limits<double>::max();
        int nearest = -1;
        double nearestDist = std::numeric_limits<double>::max();
        for (int n = begin; n < end; ++n) {
            const NeuralNetwork &net = networks.at(static_cast<std::size_t>(n));
            if (static_cast<int>(net.inputRanges.size()) != qn)
                continue;
            bool inside = true;
            double outDist = 0.0;
            double tent = 1.0;
            double logRelVol = 0.0;
            for (int i = 0; i < qn; ++i) {
                const double lo = net.inputRanges.at(static_cast<std::size_t>(i)).first;
                const double hi = net.inputRanges.at(static_cast<std::size_t>(i)).second;
                const double span = hi - lo;
                const double denom = span > 0.0 ? span : 1.0;
                const double qv = q.at(static_cast<std::size_t>(i));
                if (qv < lo) {
                    inside = false;
                    outDist += (lo - qv) / denom;
                } else if (qv > hi) {
                    inside = false;
                    outDist += (qv - hi) / denom;
                }
                const double gspan = globalHi.at(static_cast<std::size_t>(i)) - globalLo.at(static_cast<std::size_t>(i));
                if (span <= 0.0 || gspan <= 0.0)
                    continue;
                const double tol = 1e-6 * (1.0 + std::fabs(gspan));
                const bool openLo = lo <= globalLo.at(static_cast<std::size_t>(i)) + tol;
                const bool openHi = hi >= globalHi.at(static_cast<std::size_t>(i)) - tol;
                const double distLo = openLo ? span : (qv - lo);
                const double distHi = openHi ? span : (hi - qv);
                tent *= std::clamp(std::min(distLo, distHi) / (0.5 * span), 0.0, 1.0);
                logRelVol += std::log(span / gspan);
            }
            if (!inside) {
                if (outDist < nearestDist) {
                    nearestDist = outDist;
                    nearest = n;
                }
                continue;
            }
            if (logRelVol < containedFallbackVol) {
                containedFallbackVol = logRelVol;
                containedFallback = n;
            }
            if (tent <= 0.0)
                continue; // fades out exactly at the box edge
            // Cap the specificity ratio to keep the weights finite.
            const double specificity = std::exp(std::clamp(-logRelVol, 0.0, 30.0));
            const double w = tent * specificity;
            weightSum += w;
            double value = net.evaluate(q, activation);
            if (!applyTolerance)
                value /= 1.0 + 0.01 * net.tolerance;
            valueSum += w * value;
        }

        if (weightSum > 0.0) {
            *found = true;
            return valueSum / weightSum;
        }
        if (containedFallback >= 0) {
            *found = true;
            const NeuralNetwork &net = networks.at(static_cast<std::size_t>(containedFallback));
            const double value = net.evaluate(q, activation);
            return applyTolerance ? value : value / (1.0 + 0.01 * net.tolerance);
        }
        // Query outside every trained box at this level: evaluate the nearest
        // box (clamped extrapolation).
        if (nearest >= 0) {
            *found = true;
            const NeuralNetwork &net = networks.at(static_cast<std::size_t>(nearest));
            const double value = net.evaluate(q, activation);
            return applyTolerance ? value : value / (1.0 + 0.01 * net.tolerance);
        }
        *found = false;
        return 0.0;
    };

    // Level 1: parent network(s) over the physical inputs.
    bool haveParent = false;
    const double parentValue = blendLevel(query, nin, false, &haveParent);

    // Level 2: refinement networks take the parent output as the extra input.
    bool haveRefined = false;
    double refinedValue = 0.0;
    if (haveParent) {
        std::vector<double> extended = query;
        extended.push_back(parentValue);
        refinedValue = blendLevel(extended, nin + 1, true, &haveRefined);
    } else {
        // No parent level in this group: some groups store only single-level
        // networks with exactly nin inputs; nothing to refine.
    }

    if (!haveParent && !haveRefined)
        return fail();
    if (ok)
        *ok = true;
    if (haveRefined)
        return refinedValue;
    bool haveFinalParent = false;
    const double finalParent = blendLevel(query, nin, true, &haveFinalParent);
    return haveFinalParent ? finalParent : parentValue;
}

double PrecalcBank::evaluateGroupLegacy(int groupCode,
                                        const std::unordered_map<int, double> &inputsByCode,
                                        bool *ok,
                                        NeuralActivation activation) const
{
    const auto fail = [ok]() {
        if (ok)
            *ok = false;
        return 0.0;
    };

    const PrecalcGroup *group = groupByCode(groupCode);
    if (group == nullptr || group->inputCodes.empty() || group->networkCount <= 0)
        return fail();

    std::vector<double> query(group->inputCodes.size());
    for (std::size_t i = 0; i < group->inputCodes.size(); ++i) {
        const int code = group->inputCodes.at(i);
        const auto it = inputsByCode.find(code);
        if (it == inputsByCode.end())
            return fail();
        query[i] = it->second;
    }

    const int begin = group->firstNetworkIndex;
    const int end = std::min(begin + group->networkCount, static_cast<int>(networks.size()));
    if (begin >= end)
        return fail();

    const int nin = static_cast<int>(query.size());

    const auto axisCenter = [&](const NeuralNetwork &net, int i) {
        return 0.5 * (net.inputRanges.at(static_cast<std::size_t>(i)).first + net.inputRanges.at(static_cast<std::size_t>(i)).second);
    };

    // Collect the distinct sorted grid breakpoints on each axis. An axis with
    // more than one distinct node center is a "grid axis" that perfne_ actually
    // interpolates along; the rest select a single node.
    std::vector<std::vector<double>> breakpoints(static_cast<std::size_t>(nin));
    for (int i = 0; i < nin; ++i) {
        std::vector<double> centers;
        for (int n = begin; n < end; ++n) {
            const NeuralNetwork &net = networks.at(static_cast<std::size_t>(n));
            if (static_cast<int>(net.inputRanges.size()) != nin)
                continue;
            const double c = axisCenter(net, i);
            bool seen = false;
            for (double e : centers) {
                if (std::fabs(e - c) <= 1e-6 * (1.0 + std::fabs(e))) {
                    seen = true;
                    break;
                }
            }
            if (!seen)
                centers.push_back(c);
        }
        std::sort(centers.begin(), centers.end());
        breakpoints[static_cast<std::size_t>(i)] = centers;
    }

    // Grid axes (in ascending order) and, for each, the bracketing pair of
    // breakpoints around the query plus the interpolation fraction.
    struct AxisBracket {
        int axis;
        double loVal;
        double hiVal;
        double frac; // 0 at loVal, 1 at hiVal
    };
    std::vector<AxisBracket> gridAxes;
    for (int i = 0; i < nin; ++i) {
        const std::vector<double> &bp = breakpoints.at(static_cast<std::size_t>(i));
        if (bp.size() < 2)
            continue;
        const double qv = query.at(static_cast<std::size_t>(i));
        double loVal = bp.front();
        double hiVal = bp.back();
        for (std::size_t k = 0; k + 1 < bp.size(); ++k) {
            if (qv >= bp.at(k) && qv <= bp.at(k + 1)) {
                loVal = bp.at(k);
                hiVal = bp.at(k + 1);
                break;
            }
        }
        if (qv <= bp.front()) {
            loVal = hiVal = bp.front();
        } else if (qv >= bp.back()) {
            loVal = hiVal = bp.back();
        }
        double frac = 0.0;
        if (hiVal > loVal)
            frac = (qv - loVal) / (hiVal - loVal);
        gridAxes.push_back({i, loVal, hiVal, frac});
    }

    // Score of how well a network matches a set of target grid coordinates
    // (exact node match on grid axes) plus off-grid out-of-range distance.
    const auto cornerScore = [&](const NeuralNetwork &net, const std::vector<double> &targets) {
        double score = 0.0;
        for (std::size_t gi = 0; gi < gridAxes.size(); ++gi) {
            const int axis = gridAxes.at(gi).axis;
            const double c = axisCenter(net, axis);
            const double span = 1.0 + std::fabs(targets.at(gi));
            score += 1000.0 * std::fabs(c - targets.at(gi)) / span; // heavy: must land on the node
        }
        for (int i = 0; i < nin; ++i) {
            bool isGrid = false;
            for (const AxisBracket &ab : gridAxes)
                if (ab.axis == i) {
                    isGrid = true;
                    break;
                }
            if (isGrid)
                continue;
            const double lo = net.inputRanges.at(static_cast<std::size_t>(i)).first;
            const double hi = net.inputRanges.at(static_cast<std::size_t>(i)).second;
            const double s = std::fabs(hi - lo);
            if (query.at(static_cast<std::size_t>(i)) < lo)
                score += s == 0.0 ? (lo - query.at(static_cast<std::size_t>(i))) : (lo - query.at(static_cast<std::size_t>(i))) / s;
            else if (query.at(static_cast<std::size_t>(i)) > hi)
                score += s == 0.0 ? (query.at(static_cast<std::size_t>(i)) - hi) : (query.at(static_cast<std::size_t>(i)) - hi) / s;
        }
        return score;
    };

    // Evaluate the network sitting at the given grid corner (target breakpoint
    // value per grid axis), choosing the best off-grid match.
    const auto evalCorner = [&](const std::vector<double> &targets) {
        int best = -1;
        double bestScore = std::numeric_limits<double>::max();
        for (int n = begin; n < end; ++n) {
            const NeuralNetwork &net = networks.at(static_cast<std::size_t>(n));
            if (static_cast<int>(net.inputRanges.size()) != nin)
                continue;
            const double s = cornerScore(net, targets);
            if (s < bestScore) {
                bestScore = s;
                best = n;
            }
        }
        if (best < 0)
            best = begin;
        return networks.at(static_cast<std::size_t>(best)).evaluate(query, activation);
    };

    if (ok)
        *ok = true;

    const int k = static_cast<int>(gridAxes.size());

    // No continuous grid axis: single best node.
    if (k == 0) {
        std::vector<double> targets;
        return evalCorner(targets);
    }

    // Cap the multilinear dimension to keep corner enumeration bounded; extra
    // axes beyond the cap are pinned to their nearest breakpoint.
    constexpr int kMaxDims = 5;
    const int dims = std::min(k, kMaxDims);

    // Multilinear interpolation: blend the 2^dims corners of the bracketing
    // hypercube, weighting each corner by the product of per-axis fractions.
    // This is the closed form of perfne_'s repeated one-axis-at-a-time lerps.
    double result = 0.0;
    const int corners = 1 << dims;
    for (int mask = 0; mask < corners; ++mask) {
        std::vector<double> targets(static_cast<std::size_t>(k));
        double weight = 1.0;
        for (int gi = 0; gi < k; ++gi) {
            const AxisBracket &ab = gridAxes.at(static_cast<std::size_t>(gi));
            if (gi < dims) {
                const bool high = (mask >> gi) & 1;
                targets[static_cast<std::size_t>(gi)] = high ? ab.hiVal : ab.loVal;
                weight *= high ? ab.frac : (1.0 - ab.frac);
            } else {
                // Pinned axis: choose the nearer breakpoint, no blending.
                targets[static_cast<std::size_t>(gi)] = (ab.frac >= 0.5) ? ab.hiVal : ab.loVal;
            }
        }
        if (weight == 0.0)
            continue;
        result += weight * evalCorner(targets);
    }
    return result;
}

PrecalcNetworkLoader::LoadResult PrecalcNetworkLoader::loadFile(const std::string &path) const
{
    LoadResult result;
    bool ok = false;
    const std::string content = io::readFile(path, &ok);
    if (!ok) {
        result.diagnostics.push_back({Diagnostic::Severity::Error,
                                      "Unable to open precalc file: " + path,
                                      path,
                                      0});
        return result;
    }
    return parse(content, path);
}

PrecalcNetworkLoader::LoadResult PrecalcNetworkLoader::parse(const std::string &payload, const std::string &source) const
{
    LoadResult result;

    std::string text = payload;
    {
        std::string replaced;
        replaced.reserve(text.size());
        for (std::size_t idx = 0; idx < text.size(); ++idx) {
            if (text[idx] == '\r') {
                replaced.push_back('\n');
                if (idx + 1 < text.size() && text[idx + 1] == '\n')
                    ++idx;
            } else {
                replaced.push_back(text[idx]);
            }
        }
        text = std::move(replaced);
    }
    const std::vector<std::string> lines = str::split(text, '\n', false);

    if (lines.size() < 4) {
        result.diagnostics.push_back({Diagnostic::Severity::Error,
                                      "Precalc file is too short", source, 0});
        return result;
    }

    PrecalcBank &bank = result.bank;
    bank.format = str::toInt(str::value(tokens(lines.at(0)), 0));
    bank.checksum = str::trim(lines.at(1));
    bank.aircraftId = str::trim(lines.at(2));

    const int n = static_cast<int>(lines.size());

    // Pre-tokenize once for speed.
    std::vector<std::vector<std::string>> tk(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i)
        tk[static_cast<std::size_t>(i)] = tokens(lines.at(static_cast<std::size_t>(i)));

    auto looksLikeDescriptor = [&](int i, int *bodyEnd) -> bool {
        if (!isSingleIntLine(tk.at(static_cast<std::size_t>(i))))
            return false;
        int j = i + 1;
        int rangeCount = 0;
        while (j < n && isTwoFloatLine(tk.at(static_cast<std::size_t>(j)))) {
            ++j;
            ++rangeCount;
        }
        if (rangeCount < 4)
            return false;
        if (j + 2 >= n)
            return false;
        if (!isOneFloatLine(tk.at(static_cast<std::size_t>(j))))
            return false;
        if (!isSingleIntLine(tk.at(static_cast<std::size_t>(j + 1))))
            return false;
        if (!isIntListLine(tk.at(static_cast<std::size_t>(j + 2))))
            return false;
        const int layerCount = str::toInt(tk.at(static_cast<std::size_t>(j + 1)).front());
        const std::vector<std::string> &topoTokens = tk.at(static_cast<std::size_t>(j + 2));
        if (layerCount < 2 || static_cast<int>(topoTokens.size()) != layerCount)
            return false;
        if (str::toInt(topoTokens.back()) != 1)
            return false; // scalar output
        *bodyEnd = j + 3;
        return true;
    };

    // The header prologue (axis-range tables, scalar blocks) contains mixed
    // int/float lines; skip it by locating the first network descriptor.
    int firstDescriptor = -1;
    for (int scan = 3; scan < n; ++scan) {
        int probe = 0;
        if (looksLikeDescriptor(scan, &probe)) {
            firstDescriptor = scan;
            break;
        }
    }
    if (firstDescriptor < 0) {
        result.diagnostics.push_back({Diagnostic::Severity::Error,
                                      "No network descriptors found in precalc file",
                                      source, 0});
        return result;
    }

    // Back up over the contiguous integer-list block that precedes the first
    // descriptor: this is the first group's metadata (grid + input codes).
    int groupMetaStart = firstDescriptor;
    while (groupMetaStart > 3 && isIntListLine(tk.at(static_cast<std::size_t>(groupMetaStart - 1))))
        --groupMetaStart;

    std::vector<std::vector<int>> pendingMeta;
    bool inWeights = false;
    int i = groupMetaStart;
    while (i < n && !inWeights) {
        int bodyEnd = 0;
        if (looksLikeDescriptor(i, &bodyEnd)) {
            NeuralNetwork net;
            net.id = str::toInt(tk.at(static_cast<std::size_t>(i)).front());
            int j = i + 1;
            while (isTwoFloatLine(tk.at(static_cast<std::size_t>(j)))) {
                net.inputRanges.push_back({str::toDouble(tk.at(static_cast<std::size_t>(j)).at(0)), str::toDouble(tk.at(static_cast<std::size_t>(j)).at(1))});
                ++j;
            }
            net.tolerance = str::toDouble(tk.at(static_cast<std::size_t>(j)).front());
            for (const std::string &t : tk.at(static_cast<std::size_t>(j + 2)))
                net.topology.push_back(str::toInt(t));

            // The last range pair is the output range; the rest are input ranges.
            if (!net.inputRanges.empty()) {
                net.outputRange = net.inputRanges.back();
                net.inputRanges.pop_back();
            }

            // A metadata block preceding a network starts a new group.
            if (!pendingMeta.empty() || bank.groups.empty()) {
                PrecalcGroup group;
                group.firstNetworkIndex = static_cast<int>(bank.networks.size());
                if (!pendingMeta.empty()) {
                    group.code = str::value(pendingMeta.front(), 0);
                    group.rawAxisRecords = pendingMeta;
                    // Input codes = the metadata record whose length matches nin.
                    const int nin = str::value(net.topology, 0);
                    for (const std::vector<int> &rec : pendingMeta) {
                        if (static_cast<int>(rec.size()) == nin)
                            group.inputCodes = rec;
                    }
                }
                bank.groups.push_back(group);
                pendingMeta.clear();
            }

            bank.networks.push_back(net);
            if (!bank.groups.empty()) {
                PrecalcGroup &g = bank.groups.back();
                g.networkCount = static_cast<int>(bank.networks.size()) - g.firstNetworkIndex;
                if (g.networkCount == 1) {
                    g.outputRange = net.outputRange;
                } else {
                    g.outputRange.first = std::min(g.outputRange.first, net.outputRange.first);
                    g.outputRange.second = std::max(g.outputRange.second, net.outputRange.second);
                }
            }

            i = bodyEnd;
            continue;
        }

        if (isIntListLine(tk.at(static_cast<std::size_t>(i)))) {
            std::vector<int> rec;
            for (const std::string &t : tk.at(static_cast<std::size_t>(i)))
                rec.push_back(str::toInt(t));
            pendingMeta.push_back(rec);
            ++i;
            continue;
        }

        // First non-descriptor, non-int line after the descriptors: weights begin.
        inWeights = true;
    }

    // Remaining lines are the flat weight stream, consumed per network.
    std::vector<float> weights;
    weights.reserve(1 << 20);
    for (int k = i; k < n; ++k) {
        for (const std::string &t : tk.at(static_cast<std::size_t>(k)))
            weights.push_back(str::toFloat(t));
    }

    long long pos = 0;
    for (NeuralNetwork &net : bank.networks) {
        const long long need = net.weightCount();
        if (pos + need > static_cast<long long>(weights.size())) {
            result.diagnostics.push_back({Diagnostic::Severity::Error,
                                          "Precalc weight stream truncated at network " + str::number(net.id),
                                          source, 0});
            return result;
        }
        net.weights = str::mid(weights, static_cast<int>(pos), static_cast<int>(need));
        pos += need;
    }

    if (pos != static_cast<long long>(weights.size())) {
        result.diagnostics.push_back(
            {Diagnostic::Severity::Warning,
             "Precalc weight stream has " + str::number(static_cast<long long>(weights.size()) - pos) + " trailing value(s)",
             source, 0});
    }

    // Every group's metadata carries a count followed by a list of that many
    // runway-condition codes, and the group's networks are cut into one equal
    // block per listed code. It is the only multi-valued record in the header,
    // which is how it is found here; the records around it are single values
    // whose meaning is not needed. A group with no such record covers every
    // condition with one block.
    for (PrecalcGroup &g : bank.groups) {
        for (std::size_t i = 0; i + 1 < g.rawAxisRecords.size(); ++i) {
            const std::vector<int> &count = g.rawAxisRecords.at(i);
            const std::vector<int> &list = g.rawAxisRecords.at(i + 1);
            if (count.size() != 1 || list.size() < 2 || count.front() != static_cast<int>(list.size()))
                continue;
            // The input-variable codes are listed the same way further down the
            // header, so a group without a condition list would otherwise be cut
            // into as many blocks as it has inputs.
            if (list == g.inputCodes)
                break;
            if (g.networkCount % static_cast<int>(list.size()) == 0)
                g.blockConditionCodes = list;
            break;
        }
    }

    // The header then says how many keys it describes and lists each as a key,
    // a level count and that many levels. Flattening them in file order gives
    // the block's refinements in the order they sit behind the block network,
    // which the count confirms: the levels add up to one less than the block
    // size in every group of every bank here.
    for (PrecalcGroup &g : bank.groups) {
        const std::vector<std::vector<int>> &records = g.rawAxisRecords;
        if (records.size() < 6 || records.at(5).size() != 1)
            continue;
        const int keyCount = records.at(5).front();
        std::vector<PrecalcGroup::Refinement> refinements;
        std::size_t at = 6;
        for (int k = 0; k < keyCount && at + 2 < records.size(); ++k, at += 3) {
            if (records.at(at).size() != 1 || records.at(at + 1).size() != 1)
                break;
            const int key = records.at(at).front();
            for (const int level : records.at(at + 2)) {
                refinements.push_back({key, level,
                                       static_cast<int>(refinements.size()) + 1});
            }
        }
        if (static_cast<int>(refinements.size()) == g.networksPerBlock() - 1)
            g.refinements = std::move(refinements);
    }

    result.diagnostics.push_back({Diagnostic::Severity::Info,
                                  "Loaded precalc bank " + bank.aircraftId + ": " + str::number(static_cast<int>(bank.networks.size()))
                                      + " network(s) in " + str::number(static_cast<int>(bank.groups.size())) + " group(s)",
                                  source, 0});
    result.ok = !bank.networks.empty();
    return result;
}

} // namespace scap
