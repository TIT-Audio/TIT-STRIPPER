#pragma once
#include "Biquad.h"

// Filtro Thrust del AP TIT (solo lo ve el detector): shelf de agudos + paso alto / shelf de graves, medidos por frecuencia en el original.
// thrust 1 = med, 2 = loud; old = Type old (la mitad de decibelios).
namespace titc
{
struct ApThrustFilter
{
    titq::Biquad::Coeffs hs, lo;
    double gainDb = 0.0;
};
inline ApThrustFilter apThrustFilter (int thrust, bool old, double fs) noexcept
{
    using B = titq::Biquad;
    ApThrustFilter r;
    if (old)
    {
        if (thrust == 1) { r.hs = B::highShelf (fs, 6986.9, 0.46, 5.854); r.lo = B::lowShelf (fs, 30.0, 0.452, -6.063); r.gainDb = -0.046; }
        else             { r.hs = B::highShelf (fs, 4823.9, 0.41, 8.344); r.lo = B::lowShelf (fs, 89.18, 0.442, -8.332); r.gainDb = 1.992; }
    }
    else if (thrust == 1) { r.hs = B::highShelf (fs, 7283.0, 0.448, 12.079); r.lo = B::highpass (fs, 17.361, 0.3);      r.gainDb = -0.176; }
    else                  { r.hs = B::highShelf (fs, 4836.3, 0.415, 16.411); r.lo = B::lowShelf (fs, 87.269, 0.446, -16.538); r.gainDb = 3.908; }
    return r;
}
// respuesta en dB a la frecuencia f
inline double apThrustDb (int thrust, bool old, double f, double fs) noexcept
{
    if (thrust <= 0) return 0.0;
    const auto r = apThrustFilter (thrust, old, fs);
    titq::Biquad a, b; a.set (r.hs); b.set (r.lo);
    const double w = 2.0 * titq::kPi * f / fs;
    return 20.0 * std::log10 (a.magnitude (w) * b.magnitude (w) + 1.0e-12) + r.gainDb;
}
}
