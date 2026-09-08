#pragma once

#include <vector>

namespace scap {

// The order in which the original OCTOPUS molita_ routine examines the
// constraint vector. It is not the vector's own order and it is not sorted:
// molita_ builds this list at run time from thirty-five immediate stores, so
// it is a fixed ranking of which limitation gets reported first when several
// are equally tight. Entries are 1-based positions in the constraint vector.
extern const int LimitationPriorityOrder[35];

// molita_ ranks only this many constraints. The vector is longer, and the
// constraints past this point are reported through other paths, so their
// closeness is never computed.
inline constexpr int RankedConstraintCount = 43;

struct LimitationLists {
    // Constraints the aeroplane is sitting on, tightest priority first.
    std::vector<int> active;
    // Constraints it is not on but is near. The original reports these
    // separately so the crew can see what would bind next.
    std::vector<int> close;
};

// Measure how close each constraint is to its bound, as molita_ does: the
// margin divided by the bound, so the result is dimensionless and constraints
// in different units can be compared. Where the bound is too small to divide
// by, the margin is scaled by a fixed divisor instead, except at position 11,
// which is scaled up rather than down. Positions 39 and 41 always take that
// same fixed divisor even though their bounds are usable.
//
// margins and bounds are 0-based arrays, read as the 1-based constraint vector
// the original works with. Entries past RankedConstraintCount come back zero.
std::vector<double> relativeMargins(const double *margins,
                                    const double *bounds,
                                    int constraintCount);

// Split the constraints into the ones that bind and the ones that nearly do,
// walking LimitationPriorityOrder and comparing each relative margin against
// the original's two thresholds. Each list stops at ten entries; once the
// active list is full, further binding constraints fall through to the close
// list, which is what molita_ does.
//
// seedFromScan is the constraint the report writer's own scan turned up. The
// original puts it at the head of the active list ahead of everything the
// priority walk finds, and it can name a constraint the priority order does
// not cover at all. Pass 0 for none.
LimitationLists selectLimitations(const std::vector<double> &relativeMargin,
                                  int seedFromScan = 0);

// The constraint vector's own positions are not the codes the report prints.
// scapta_ passes each position through a lookup table before filing it, which
// is why several distinct constraints share one printed code: the two field
// length entries both print 10, the two brake energy entries both print 12,
// and every obstacle prints 19. A position the table maps to zero is one the
// report does not name at all, and 99 marks the two entries the code list
// published with the aeroplane does not cover.
//
// constraint is a 1-based position in the vector. Positions at or beyond
// FirstObstacleConstraint are the per-obstacle entries and all print 19.
int reportedLimitationCode(int constraint);

// How siopta_ files the three MAIN RESULTS weights after the last pass-1
// march and the first pass-2 march. lastPass1Kg is the weight fistta_ leaves
// on the last siopta_(1,1) run; lastPass1Constraint is fistta_'s INTEGER
// argument on that filing (the 1-based slot, not the printed code);
// firstPass2Kg is the weight fistta_ leaves on the first siopta_(1,2) run.
//
// MTOW is always lastPass1Kg. When that slot prints 6, FLLW copies it and
// OBS is the first pass-2; when it prints 19, OBS copies it and FLLW is the
// first pass-2. Other printed first codes are untraced: both complementary
// weights then stay the first pass-2.
struct TakeoffWeightReport {
    float mtowKg;
    float fieldLengthLimitedKg;
    float obstacleLimitedKg;
};

TakeoffWeightReport reportTakeoffWeights(float lastPass1Kg,
                                         int lastPass1Constraint,
                                         float firstPass2Kg);

// siopta_+0x130 stores this in the balota_/feasta_ target cell. It is outside
// the constraint vector, so the march is not pinned to a slot. TEST_4 pass-2
// both enter balota_ with 999 after pass-1 pinned the last MTOW run to 13.
inline constexpr int UnconstrainedConstraintTarget = 999;

// Where the obstacle band starts. scapta_ tests against this to decide whether
// to also file which obstacle it was, so it separates the fixed physical
// constraints from the variable-length obstacle list.
inline constexpr int FirstObstacleConstraint = 45;

// incota_$Z15FT and incota_$M20FT, metres. incota_ asks gshepe_ for the TOD
// screen height and, when that height is 15 ft, adds 20 ft to the obstacle
// clearance it files. The 15 ft screen is POPT(9) on a wet or contaminated
// runway; dry decks put 35 ft there and the extra is zero.
constexpr float ScreenHeight15FtMetres = 4.57200003f;
constexpr float ScreenHeight20FtMetres = 6.09600019f;
constexpr float ScreenHeightCompareEps = 1.0e-8f;

// 35 ft in metres, the incota_ literal at GOT-0x34e0 and MARTAB(4) after
// setrre_. When a local integer is 10 or 11, incota_ raises a smaller bound
// up to this floor. ind5ta_ with INDOBS=3 leaves obstta_+0x25c at this value.
constexpr float ScreenHeight35FtMetres = 10.6680002f;

// MARTAB(7) and MARTAB(6) after setrre_, 30 ft and 50 ft in metres.
constexpr float ScreenHeight30FtMetres = 9.14400005f;
constexpr float ScreenHeight50FtMetres = 15.2399998f;

// Metres to add to the obstacle clearance, given the TOD screen height in
// feet (POPT(9)). incota_ then adds obstta_+0x25c, which ind5ta_ has set to
// the 15/35 ft INDOBS choice (10.668 m on these decks), and then adds
// ObstaclePrecheckMetres from ind1ta_$PRECHK(44).
float obstacleClearanceExtraMetres(float screenHeightFt);

// ind1ta_$PRECHK(44), metres. ind1ta_ copies this DATA table onto the
// calcta_+0x1f0 strip; incota_ then adds those words onto the constraint
// vector. Slots 44..94 (offset 0xac onward, the obstacle band) are all 0.05.
constexpr float ObstaclePrecheckMetres = 0.0500000007f;

// The bound incota_ files at calcta_+0xac: extra + primary + PRECHK(44),
// in that order, in single precision. Replay of dest1s.trace / dest4s.trace:
// 35 ft screen → 10.718 m, 15 ft screen → 16.814 m.
float obstacleClearanceBoundMetres(float screenHeightFt, float primaryM);

// sidtsa_ maps POPT(10) of 15 ft or 35 ft onto seobta_(2) or seobta_(3),
// which stores that integer in takopt_$INDOBS. Any other height is left
// unset, matching the original which only calls seobta_ on those two hits.
constexpr int ObstacleClearanceIndobs15Ft = 2;
constexpr int ObstacleClearanceIndobs35Ft = 3;

int obstacleClearanceIndobs(float clearanceHeightFt);

// The pair ind5ta_ writes to obstta_+0x25c / +0x260. pairSelector is its
// second argument: 1 copies MARTAB(4,6), anything else MARTAB(5,7). When
// indobs is 2 or 3, cotsun_ then overwrites the primary with 15 ft or 35 ft
// and the secondary becomes (old_secondary - old_primary) + new_primary.
struct ObstacleHeightPair {
    float primaryM;
    float secondaryM;
};

ObstacleHeightPair obstacleHeightPair(int pairSelector, int indobs);

// The seed selectLimitations wants: the obstacle the report writer's scan turns
// up. The band holds one entry per obstacle in the deck from
// FirstObstacleConstraint on, and the scan takes the tightest of them, measured
// the same way relativeMargins measures everything else. Unlike the priority
// walk it is not held to the active threshold, only to the wider one for what
// is merely near binding, so an obstacle a shade outside the active band still
// leads the report. Returns 0 when no obstacle is near enough, or none is
// populated.
//
// margins and bounds are 0-based arrays read as the 1-based constraint vector,
// the same way relativeMargins reads them.
int obstacleSeed(const double *margins, const double *bounds, int constraintCount);

} // namespace scap
