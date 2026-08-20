#pragma once

#include "scap/ScapTypes.h"

#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace scap {

// A single "iso" curve inside an EDAS label: a family value (the iso value,
// e.g. a CONF/slat-flap code) plus a 1-D table of (x, y) sample points (e.g.
// Mach -> CLmax). Curves are stored in file order.
struct AeroIsoCurve {
    double isoValue = 0.0;
    // Outer family value for 3-D labels (<Valeur du Super-Iso (n)>), e.g. DISA
    // in the thrust tables. Zero when the label has no super-iso dimension.
    double superIsoValue = 0.0;
    bool hasSuperIso = false;
    std::vector<std::pair<double, double>> points; // (x, y), x ascending
};

// One EDAS label (e.g. FCZMAX). We model the common 2-D case: a set of iso
// curves selected by an iso value, each mapping x -> y. Higher-dimensional
// labels (super-isos / plans) are parsed only far enough to keep the reader in
// sync; their extra structure is ignored.
struct AeroLabel {
    std::string name;
    std::string title;
    std::vector<std::string> variableNames; // e.g. {CLMAX, MACH, CONF}
    std::vector<AeroIsoCurve> isoCurves;
    // Rows captured from a `<Valeurs>` string table (e.g. FINDCONF conversion),
    // each row a list of unquoted tokens.
    std::vector<std::vector<std::string>> rows;

    // Interpolate y at x on the iso curve whose isoValue is closest to `iso`.
    // Linear interpolation, clamped (flat) outside the sampled x-range.
    bool evaluate(double iso, double x, double *y) const;

    // 3-D lookup: bilinear interpolation across the super-iso and iso
    // dimensions, linear along x, clamped at the table edges.
    bool evaluate3(double superIso, double iso, double x, double *y) const;
};

// Parsed EDAS ".tod" aero label bank, keyed by label name (upper-case).
class AeroLabelTable {
public:
    struct LoadResult;

    static LoadResult loadFile(const std::string &path);
    static LoadResult parse(const std::string &payload, const std::string &source = {});

    const AeroLabel *label(const std::string &name) const;
    std::size_t size() const { return m_labels.size(); }

    // Map a SCAP config token (e.g. "1+F", "2", "3", or a full "CONF 2" string)
    // to the FCZMAX iso value, using the FINDCONF conversion table when present.
    // Returns a negative value if unknown.
    double fczmaxIsoForConfig(const std::string &configToken) const;

    // Aircraft reference wing area (m^2) from the FVOILURE label, or a
    // negative value when the label is absent.
    double wingAreaM2() const;

    // Minimum control speed in the air VMCA (CAS, knots) from the FPVMCA label.
    // Axes: engine-rating index (super-iso), pressure altitude ZP in feet
    // (iso), temperature deviation DISA in deg C (x). Returns <= 0 if absent.
    double minControlSpeedCas(double ratingIndex,
                              double pressureAltitudeFt,
                              double deltaIsaC) const;

    // Stall reference speed Vs (CAS, m/s) at the given weight for a config:
    //   Vs = sqrt( 2*W*g / (rho0 * S * CLmax(Mach, conf)) )
    // solved for the Mach-dependent CLmax from FCZMAX (rho0 = 1.225). Mach is
    // obtained from the compressible CAS->Mach conversion at the given
    // pressure altitude. Returns <= 0 if the tables are unavailable.
    double stallSpeedCas(const std::string &configToken,
                         double weightKg,
                         double wingAreaM2,
                         double pressureAltitudeFt,
                         double clMaxScale = 1.0) const;

    // Net thrust per engine (N) at TOGA from RFNIT0N11. Axes: DISA (super-iso,
    // deg C), pressure altitude ZP (ft, iso), Mach (x).
    double netThrustPerEngineN(double deltaIsaC,
                               double pressureAltitudeFt,
                               double mach) const;

    // Speed increment to VR (kt, CAS). Dry/wet/icy/compacted-snow use
    // FTORDVRDRY; standing water and slush have their own tables
    // (FTORDVRW12/14, FTORDVRS12/14). Axes: V2/VS ratio (super-iso),
    // pressure altitude ZP (ft, iso), thrust/weight T/P (x).
    double deltaVrKt(double v2VsRatio,
                     double pressureAltitudeFt,
                     double thrustToWeight,
                     double runwayState = 0.0) const;

private:
    std::unordered_map<std::string, AeroLabel> m_labels;
};

struct AeroLabelTable::LoadResult {
    AeroLabelTable table;
    std::vector<Diagnostic> diagnostics;
    bool ok = false;
};

} // namespace scap
