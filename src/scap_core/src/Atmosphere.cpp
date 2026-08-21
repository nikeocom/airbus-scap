#include "scap/Atmosphere.h"

#include <cmath>

namespace scap {

namespace {

// Every constant below is the single-precision value the original keeps in its
// literal pool beside qnhpat_, and they are the standard ISA set: sea-level
// pressure, the troposphere exponent R*L/g, the temperature-lapse scale height,
// and the pressure at the tropopause.
constexpr float SeaLevelPressurePa = 101325.0f;
constexpr float TroposphereExponent = 0.190263107f;
constexpr float TroposphereScaleM = 44330.7695f;
constexpr float TropopausePressurePa = 22632.0391f;
constexpr float StratosphereOffsetM = 63588.1484f;
constexpr float StratosphereLogScaleM = -6341.61621f;

constexpr double FeetToMetres = 0.3048;
constexpr double HectopascalsToPascals = 100.0;

float toSingle(double value)
{
    return static_cast<float>(value);
}

} // namespace

double pressureAltitudeM(double pressurePa, double elevationM)
{
    const double ratio = toSingle(pressurePa / SeaLevelPressurePa);
    const double lapseTerm =
        toSingle((1.0 - std::pow(ratio, static_cast<double>(TroposphereExponent)))
                 * TroposphereScaleM);

    if (pressurePa >= TropopausePressurePa)
        return toSingle(lapseTerm + elevationM);

    // Below the tropopause the original keeps the term above and adds a
    // logarithmic one. The two extra constants cancel exactly at the tropopause,
    // so the result stays continuous there. No traced run reaches this branch —
    // a takeoff QNH is far above it — so this is read from the disassembly only.
    const double logTerm = toSingle(StratosphereLogScaleM * std::log(pressurePa));
    return toSingle(StratosphereOffsetM + elevationM + lapseTerm + logTerm);
}

double pressureAltitudeFt(double qnhHpa, double elevationFt)
{
    const double metres =
        pressureAltitudeM(qnhHpa * HectopascalsToPascals, elevationFt * FeetToMetres);
    return metres / FeetToMetres;
}

} // namespace scap
