#pragma once

namespace scap {

// Pressure altitude the way the original OCTOPUS qnhpat_ routine computes it:
// the ISA altitude belonging to the given pressure, plus the field elevation.
// Pressure is in pascals and elevation in metres, and the answer is in metres.
//
// Both inputs arrive already converted: the case file gives QNH in hectopascals
// and elevation in feet, and the caller scales them before this point. Traced
// runs confirm it — TEST_1 enters with 101900 Pa and 189.2808 m, TEST_4 with
// 96000 Pa and 445.9224 m.
//
// The original caches its last answer and returns a large sentinel for a
// pressure at or below zero; neither matters to a caller that hands it a real
// QNH, so neither is reproduced here.
double pressureAltitudeM(double pressurePa, double elevationM);

// Same thing in the units the case file uses, for callers that have not
// converted yet.
double pressureAltitudeFt(double qnhHpa, double elevationFt);

} // namespace scap
