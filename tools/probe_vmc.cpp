// Scratch diagnostic: check the minimum-control-speed reading of the traced
// constraint slots against the aero tables.
//
// siopta_$TABOPT carries each constraint's value and siopta_$MARGIN its slack,
// so value minus margin is the constraint's limit. On TEST_4 slots 7 and 8 come
// out as VR against 1.05*Vmca and V2 against 1.10*Vmca, both naming the same
// Vmca, and slot 17 as Vef against Vmcg. This asks whether the Vmca the slots
// imply is the one FPVMCA holds.
//
// Not part of the shipped build.
#include "scap/AeroLabelTable.h"
#include "scap/Atmosphere.h"

#include <cmath>
#include <cstdio>

using namespace scap;

int main(int argc, char **argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <aircraft.tod>\n", argv[0]);
        return 2;
    }
    const auto loaded = AeroLabelTable::loadFile(argv[1]);
    if (!loaded.ok) {
        std::fprintf(stderr, "load failed\n");
        return 1;
    }
    const AeroLabelTable &table = loaded.table;

    // What the traced slots imply, in knots.
    constexpr double kSlot7Limit = 113.210;  // 1.05 * Vmca
    constexpr double kSlot8Limit = 118.600;  // 1.10 * Vmca
    constexpr double kSlot17Limit = 105.714; // Vmcg
    std::printf("traced slots imply  Vmca %.3f (from VR slot) and %.3f (from V2 slot)\n",
                kSlot7Limit / 1.05, kSlot8Limit / 1.10);
    std::printf("traced slot 17 implies Vmcg %.3f kt\n\n", kSlot17Limit);

    // TEST_4: QNH 960 hPa, field elevation RWYD(1) = 1463, OAT 44 C. Which unit
    // that elevation is in is decided here by which reading lands on the slots.
    for (const bool elevationInMetres : {false, true}) {
        const double elevationM = elevationInMetres ? 1463.0 : 1463.0 * 0.3048;
        const double pressureAltM = pressureAltitudeM(960.0 * 100.0, elevationM);
        const double pressureAltFt = pressureAltM / 0.3048;
        const double isaTempC = 15.0 - 1.98 * (pressureAltFt / 1000.0);
        const double deltaIsa = 44.0 - isaTempC;
        std::printf("elevation read as %s: pressure altitude %8.1f ft, DISA %6.2f C\n",
                    elevationInMetres ? "metres" : "feet ", pressureAltFt, deltaIsa);
        for (double rating = 1.0; rating <= 3.01; rating += 1.0) {
            const double vmca = table.minControlSpeedCas(rating, pressureAltFt, deltaIsa);
            if (vmca <= 0.0)
                continue;
            std::printf("    rating %.0f  Vmca %8.3f kt   1.05*Vmca %8.3f   1.10*Vmca %8.3f",
                        rating, vmca, 1.05 * vmca, 1.10 * vmca);
            std::printf("   miss %+7.3f / %+7.3f\n", 1.05 * vmca - kSlot7Limit,
                        1.10 * vmca - kSlot8Limit);
        }
    }
    return 0;
}
