#pragma once
#include "Biquad.h"

// Filtro Thrust del AP TIT (solo lo ve el detector): shelf de agudos + paso alto / shelf de graves, medidos por frecuencia en el original.
// thrust 1 = med, 2 = loud; old = Type old (la mitad de decibelios).
namespace titc
{
inline double kEx[7] = { -3.65, -1.58, -5.33, 0.62, -1.18, 3.99, 18976.0 };   // LF norm/med/loud, HF norm/med/loud, frecuencia del shelf agudo de loud

struct ApThrustFilter
{
    titq::Biquad::Coeffs hs, lo, ex1, ex2;   // ex1/ex2: ajuste de los extremos (por debajo de ~25 Hz y por encima de ~14 kHz)
    double gainDb = 0.0;
};
inline ApThrustFilter apThrustFilter (int thrust, bool old, double fs) noexcept
{
    using B = titq::Biquad;
    ApThrustFilter r;
    r.ex1 = B::lowShelf (fs, 24.0, 0.7, 0.0); r.ex2 = B::highShelf (fs, 13000.0, 0.7, 0.0);
    if (thrust <= 0) { r.hs = B::highShelf (fs, 8000.0, 0.7, 0.0); r.lo = B::lowShelf (fs, 100.0, 0.7, 0.0); }
    else if (old)
    {
        if (thrust == 1) { r.hs = B::highShelf (fs, 6986.9, 0.46, 5.854); r.lo = B::lowShelf (fs, 30.0, 0.452, -6.063); r.gainDb = -0.046; }
        else             { r.hs = B::highShelf (fs, 4823.9, 0.41, 8.344); r.lo = B::lowShelf (fs, 89.18, 0.442, -8.332); r.gainDb = 1.992; }
    }
    else if (thrust == 1) { r.hs = B::highShelf (fs, 7283.0, 0.448, 12.079); r.lo = B::highpass (fs, 17.361, 0.3);      r.gainDb = -0.176; }
    else                  { r.hs = B::highShelf (fs, 4836.3, 0.415, 16.411); r.lo = B::lowShelf (fs, 87.269, 0.446, -16.538); r.gainDb = 3.908; }
    if (! old)
    {   // medido con tonos de 16/20/25 Hz y 14/16/18/20 kHz (rodilla dura, ratio 4)
        const double lf[] = { kEx[0], kEx[1], kEx[2] }, hf[] = { kEx[3], kEx[4], kEx[5] }, hfc[] = { 13000.0, 13000.0, kEx[6] };
        r.ex1 = B::lowShelf (fs, 17.0, 0.7, lf[thrust]);
        r.ex2 = B::highShelf (fs, std::min (hfc[thrust], 0.45 * fs), 0.5, hf[thrust]);
    }
    return r;
}
// respuesta en dB a la frecuencia f
inline double apThrustDb (int thrust, bool old, double f, double fs) noexcept
{
    const auto r = apThrustFilter (thrust, old, fs);
    titq::Biquad a, b, c, d; a.set (r.hs); b.set (r.lo); c.set (r.ex1); d.set (r.ex2);
    const double w = 2.0 * titq::kPi * f / fs;
    return 20.0 * std::log10 (a.magnitude (w) * b.magnitude (w) * c.magnitude (w) * d.magnitude (w) + 1.0e-12) + r.gainDb;
}
}
