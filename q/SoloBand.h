#pragma once
// Filtro del Solo de una banda (escucha de la banda aislada).
// Forma: un paso banda de 2.o orden (Q propia, la mitad de ancho aprox. que la Q de la banda) multiplicado por un corte Butterworth de 8.o orden
// (de 16 polos en total como paso banda) cuya anchura es 3,55 / Q en la escala x = f/f0 - f0/f. Asi el centro suena como un filtro normal y los lados
// caen casi en vertical: lo que esta fuera de la banda no se oye. Todo son secciones biquad (fase minima, sin latencia).
#include "Biquad.h"
#include <array>
#include <complex>
#include <cmath>
#include <algorithm>

namespace titq
{
class SoloBand
{
public:
    static constexpr int kSections = 9;     // 1 (nucleo) + 8 (corte: 4 pares de polos x 2)

    void reset() noexcept { for (auto& s : sec) s.reset(); }

    void design (double fs, double f0, double Q) noexcept
    {
        const double kPi = 3.14159265358979323846;
        f0 = std::clamp (f0, 10.0, 0.49 * fs);
        Q = std::clamp (Q, 0.025, 40.0);
        const double qCore = std::min (2.15 * Q, 29.7);     // el ancho del nucleo se satura: con Q muy alta el corte es lo que estrecha
        const double xc = 3.55 / Q;
        sec[0].set (Biquad::bandpass (fs, f0, qCore));

        const double w0 = 2.0 * kPi * f0;
        int idx = 1;
        for (int k = 0; k < 4; ++k)
        {
            const double th = kPi / 2.0 + kPi * (2.0 * k + 1.0) / 16.0;
            const std::complex<double> sk (xc * std::cos (th), xc * std::sin (th));
            const std::complex<double> root = std::sqrt (sk * sk - 4.0);
            for (int sign = 0; sign < 2; ++sign)
            {
                const std::complex<double> p = w0 * (sk + (sign == 0 ? root : -root)) / 2.0;   // polo del paso banda
                const double wn = std::abs (p), sigma = std::abs (p.real());
                const double qn = std::max (0.3, wn / (2.0 * std::max (sigma, 1e-12)));
                const double fn = std::clamp (wn / (2.0 * kPi), 1.0, 0.499 * fs);
                Biquad::Coeffs c = Biquad::bandpass (fs, fn, qn);
                // ganancia 1 en f0 (el corte vale 1 en el centro)
                const double w = 2.0 * kPi * f0 / fs;
                const std::complex<double> z1 = std::polar (1.0, -w), z2 = std::polar (1.0, -2.0 * w);
                const double g = std::abs ((c.b0 + c.b1 * z1 + c.b2 * z2) / (1.0 + c.a1 * z1 + c.a2 * z2));
                if (g > 1e-12) { c.b0 /= g; c.b1 /= g; c.b2 /= g; }
                sec[(size_t) idx++].set (c);
            }
        }
    }

    template <typename T>
    void process (T* x, int n, int ch) noexcept
    {
        for (auto& s : sec) s.process (x, n, ch);
    }

private:
    std::array<Biquad, kSections> sec;
};
}
