#pragma once
#include "Biquad.h"
#include "CutTable.h"
#include <array>
#include <complex>

namespace titq
{
enum BandType
{
    Bell = 0, LowShelf, HighShelf, LowCut, HighCut, TiltShelf, TiltFlat,
    SLTIT, BOOBTEC, TITSKY, TIT250, APTIT, Notch, BandPass, AllPass, BOOBTECHigh,
    SLTITLowCut, SLTITHighCut, SLTITLowShelf, SLTITHighShelf, APTITLowShelf, APTITHighShelf, NumBandTypes
};

// curvas que no tienen ganancia (no se pueden hacer dinamicas ni se arrastran en vertical): cortes, notch, band pass y all pass
inline bool isBoobtec (int t) noexcept { return t == BOOBTEC || t == BOOBTECHigh; }
inline bool isSltitCut (int t) noexcept { return t == SLTITLowCut || t == SLTITHighCut; }
inline bool isSltitShelf (int t) noexcept { return t == SLTITLowShelf || t == SLTITHighShelf; }
inline bool isApShelf (int t) noexcept { return t == APTITLowShelf || t == APTITHighShelf; }
inline bool isSltit (int t) noexcept { return t == SLTIT || isSltitCut (t) || isSltitShelf (t); }
inline bool typeHasNoGain (int t) { return t == LowCut || t == HighCut || t == Notch || t == BandPass || t == AllPass || isSltitCut (t); }

// ---- Constantes de las emulaciones (ajustables) ----
constexpr double kSltitQMin   = 0.303;   // Q más ancha de SLTIT
constexpr double kSltitQMax   = 2.254;   // Q más estrecha de SLTIT
constexpr double kTit250QMin  = 0.393;   // Q más ancha de TIT 250 (medida)
constexpr double kTit250QMax  = 2.121;   // Q más estrecha de TIT 250
constexpr double kTitSkyStartHz = 11831.67; // frecuencia de partida de TIT SKY al elegir ese tipo
constexpr double kTitSkyMaxDb   = 10.14;    // tope de ganancia de TIT SKY
constexpr double kBoobtecStartHz = 25.0;
// pasos fijos de graves de BOOBTEC: frecuencias reales medidas (posiciones 20/30/60/100 del original)
constexpr double kBoobtecSteps[4] = { 25.0, 45.0, 89.18, 136.94 };
inline double boobtecSnap (double f) noexcept
{
    double best = kBoobtecSteps[0];
    for (double s : kBoobtecSteps) if (std::abs (std::log (f / s)) < std::abs (std::log (f / best))) best = s;
    return best;
}
// TIT SKY: high shelf 12 dB/oct cuya frecuencia y Q siguen las curvas medidas al subir los dB (la frecuencia es un factor sobre la de partida)
inline void titSkyShape (double gainDb, double& fMul, double& q) noexcept
{
    static const double xs[5] = { 2.6, 4.44, 6.84, 8.2, 10.14 }, fs5[5] = { 11831.67, 11831.67, 10388.33, 10053.76, 9624.37 }, qs[5] = { 0.499, 0.457, 0.475, 0.475, 0.475 };
    const double x = std::clamp (std::abs (gainDb), xs[0], xs[4]);
    int i = 0; while (i < 3 && x > xs[i + 1]) ++i;
    const double t = (x - xs[i]) / (xs[i + 1] - xs[i]);
    fMul = (fs5[i] + t * (fs5[i + 1] - fs5[i])) / kTitSkyStartHz;
    q = qs[i] + t * (qs[i + 1] - qs[i]);
}   // frecuencia de partida de BOOBTEC al elegir ese tipo
// BOOBTEC: medido en un DAW contra un ecualizador pasivo de referencia (ruido blanco, función de transferencia).
//  - BOOB (boost): low shelf de Q 0.445 y 16.6 dB con el mando a 10; su frecuencia central sube al bajar el mando.
//  - ATTIT (atten): low shelf hacia abajo (Q 0.43, -20.4 dB a 10) que parte de la zona de la campana del boost.
//  - Con boost y atten a la vez, el atten deja de ser shelf y pasa a ser una campana (Q 0.73, -8.4 dB) que hunde por encima del boost.
constexpr double kBoobtecDbPerStep    = 1.66;  // mando BOOB 0..10 -> 0..16.6 dB
constexpr double kBoobtecAttDbPerStep = 2.04;  // mando ATTIT 0..10 -> 0..-20.4 dB
constexpr double kBoobtecBoostQ = 0.445, kBoobtecAttQ = 0.43, kBoobtecBellQ = 0.73;
// SL TIT: filtros de corte y shelves (medidos sobre el original con ruido rosa).
// Corte grave: Butterworth de 3 polos (18 dB/oct), frecuencia = punto de -3 dB (16..415 Hz).
// Corte agudo: 2 polos (12 dB/oct), frecuencia = punto de -3 dB (3..20 kHz).
// Shelves: Q 0.52 (graves) y 0.50 (agudos); la frecuencia del mando no es la esquina del shelf, se traduce con las tablas medidas.
constexpr double kSltitHpMin = 16.0, kSltitHpMax = 415.0, kSltitLpMin = 3000.0, kSltitLpMax = 20000.0;
constexpr double kSltitLowShelfQ = 0.52, kSltitHighShelfQ = 0.50;
constexpr double kSltitLfLabel[3] = { 30.0, 82.0, 304.0 },     kSltitLfCorner[3] = { 81.0, 175.0, 498.0 };
constexpr double kSltitHfLabel[3] = { 1890.0, 6370.0, 14620.0 }, kSltitHfCorner[3] = { 664.0, 2094.0, 5830.0 };
inline double sltitShelfCorner (const double* label, const double* corner, double f) noexcept
{
    if (f <= label[0]) return f * corner[0] / label[0];
    if (f >= label[2]) return f * corner[2] / label[2];
    const int i = f <= label[1] ? 0 : 1;
    const double t = std::log (f / label[i]) / std::log (label[i + 1] / label[i]);
    return std::exp (std::log (corner[i]) + t * std::log (corner[i + 1] / corner[i]));
}

// AP TIT shelves (graves / agudos): medidos contra el original (ruido rosa) a +6 dB en cada posicion del mando de frecuencia.
// La frecuencia de la banda es libre: la esquina se interpola en log-log entre las posiciones medidas (y se extrapola fuera de ellas).
// La esquina tambien depende de los dB: agudos suben con el realce (~(g/6.3)^0.38; el corte queda ~9 % mas bajo), graves bajan un poco (~(g/6.5)^-0.10).
constexpr double kApLfLabel[7]  = { 30.0, 40.0, 50.0, 100.0, 200.0, 300.0, 400.0 };
constexpr double kApLfCorner[7] = { 101.0, 152.0, 174.0, 329.0, 763.0, 1130.0, 1694.0 };
constexpr double kApHfLabel[7]  = { 2500.0, 5000.0, 7000.0, 10000.0, 12500.0, 15000.0, 20000.0 };
constexpr double kApHfCorner[7] = { 704.0, 1235.0, 1800.0, 2542.0, 3182.0, 3771.0, 4281.0 };
constexpr double kApLowShelfQ = 0.47, kApHighShelfQ = 0.50;
inline double apShelfCorner (const double* label, const double* corner, int n, double f) noexcept
{
    if (f <= label[0]) return f * corner[0] / label[0];
    if (f >= label[n - 1]) return f * corner[n - 1] / label[n - 1];
    int i = 0;
    while (i < n - 2 && f > label[i + 1]) ++i;
    const double t = std::log (f / label[i]) / std::log (label[i + 1] / label[i]);
    return std::exp (std::log (corner[i]) + t * std::log (corner[i + 1] / corner[i]));
}
inline double apHighCorner (double f, double g) noexcept
{
    const double c = apShelfCorner (kApHfLabel, kApHfCorner, 7, f);
    const double a = std::clamp (std::abs (g), 1.0, 14.0);
    return c * std::pow (a / 6.3, 0.38) * (g < 0.0 ? 0.91 : 1.0);
}
inline double apLowCorner (double f, double g) noexcept
{
    const double c = apShelfCorner (kApLfLabel, kApLfCorner, 7, f);
    const double a = std::clamp (std::abs (g), 1.0, 14.0);
    return c * std::pow (a / 6.5, -0.10) * (g < 0.0 ? 1.04 : 1.0);
}

// Los shelves emulados solo existen en el rango medido: fuera de él no hay datos (y el shelf se abriría sobre todo el espectro).
// Dentro del rango la frecuencia es libre. Devuelve false si el tipo no tiene límites.
inline bool shelfFreqLimits (int t, double& lo, double& hi) noexcept
{
    switch (t)
    {
        case SLTITLowShelf:  lo = kSltitLfLabel[0]; hi = kSltitLfLabel[2]; return true;
        case SLTITHighShelf: lo = kSltitHfLabel[0]; hi = kSltitHfLabel[2]; return true;
        case APTITLowShelf:  lo = kApLfLabel[0];    hi = kApLfLabel[6];    return true;
        case APTITHighShelf: lo = kApHfLabel[0];    hi = kApHfLabel[6];    return true;
        default: return false;
    }
}

// BOOBTEC High (banda de agudos): modelo medido contra el original (ruido rosa); incluye curvas de los mandos y la interaccion Boost+Atten.
constexpr double kBoobHighSteps[7] = { 3000.0, 4000.0, 5000.0, 8000.0, 10000.0, 12000.0, 16000.0 };
constexpr double kBoobHighAttSteps[3] = { 5000.0, 10000.0, 20000.0 };
constexpr double kBoobHighDbPerStep = 1.6, kBoobHighAttDbPerStep = 2.0;   // solo para colocar el nodo en el grafico
// Medido sobre el original (ruido rosa -> funcion de transferencia):
// Boost = campana. Para cada posicion KCS la frecuencia real del pico depende del ancho (tabla "agudo" y tabla "ancho >= 4.6").
constexpr double kBoobHighCentreSharp[7] = { 2981.0, 4187.0, 5101.0, 8388.0, 10759.0, 12794.0, 15838.0 };
constexpr double kBoobHighCentreBroad[7] = { 3079.0, 4452.0, 5413.0, 9343.0, 11777.0, 13604.0, 16243.0 };
// Ancho 0..10 -> ganancia de la campana con Boost 10 (dB) y Q
constexpr double kBoobHighBwKnots[6]  = { 0.0, 1.1, 2.2, 3.2, 4.6, 10.0 };
constexpr double kBoobHighBwGain[6]   = { 19.6, 15.8, 13.9, 12.4, 11.1, 10.7 };
constexpr double kBoobHighBwQ[6]      = { 0.68, 0.50, 0.42, 0.36, 0.31, 0.30 };
// Atten = shelf agudo: frecuencia de esquina y atenuacion con Atten 10 (dB) para 5 / 10 / 20 kHz (Q equivalente 0.43)
constexpr double kBoobHighAttCorner[3] = { 1919.0, 3600.0, 6578.0 };
constexpr double kBoobHighAttDb10[3]   = { 20.12, 19.12, 18.28 };
constexpr double kBoobHighAttQ[3] = { 0.43, 0.43, 0.45 };
// Mando de ancho de TIT Q (parametro q 0.3..3) -> ancho 0 (agudo, q 3) .. 10 (ancho, q 0.3)
inline double boobHighBandwidth (double q) noexcept { return std::clamp (10.0 * std::log10 (3.0 / std::max (q, 1.0e-6)), 0.0, 10.0); }
inline double boobHighInterp (const double* y, double bw) noexcept
{
    for (int i = 0; i < 5; ++i)
        if (bw <= kBoobHighBwKnots[i + 1])
            return y[i] + (bw - kBoobHighBwKnots[i]) / (kBoobHighBwKnots[i + 1] - kBoobHighBwKnots[i]) * (y[i + 1] - y[i]);
    return y[5];
}
// Curvas de los mandos (posicion 0..10 -> fraccion del efecto a tope), medidas arrastrando cada mando una distancia conocida
constexpr double kBoobHighBoostX[5]   = { 0.0, 2.5, 5.0, 7.5, 10.0 };
constexpr double kBoobHighBoostY[5]   = { 0.0, 0.10, 0.35, 0.72, 1.0 };       // el punto 2.5 es estimado
constexpr double kBoobHighAttX[6]     = { 0.0, 2.05, 4.1, 6.1, 7.5, 10.0 };
constexpr double kBoobHighAttY[6]     = { 0.0, 0.069, 0.233, 0.373, 0.59, 1.0 };
template <int N>
inline double boobHighTaper (const double (&x)[N], const double (&y)[N], double v) noexcept
{
    v = std::clamp (v, 0.0, 10.0);
    for (int i = 0; i < N - 1; ++i)
        if (v <= x[i + 1]) return y[i] + (v - x[i]) / (x[i + 1] - x[i]) * (y[i + 1] - y[i]);
    return y[N - 1];
}
inline int boobHighIndex (double f) noexcept
{
    int best = 0;
    for (int i = 1; i < 7; ++i) if (std::abs (std::log (f / kBoobHighSteps[i])) < std::abs (std::log (f / kBoobHighSteps[best]))) best = i;
    return best;
}
inline double boobHighSnap (double f) noexcept
{
    double best = kBoobHighSteps[0];
    for (double v : kBoobHighSteps) if (std::abs (std::log (f / v)) < std::abs (std::log (f / best))) best = v;
    return best;
}
inline int boobHighAttIndex (double slopeParam) noexcept { return std::clamp ((int) std::lround (slopeParam / 48.0), 0, 2); }
constexpr double kBoobtecFreqExp = 1.4;        // la frecuencia del shelf sube como 10^(exp*(dB de menos)/40)

struct BandSettings
{
    bool  on = true;
    int   type = Bell;
    float freq = 1000.f, gain = 0.f, q = 1.f, slope = 12.f, boost = 0.f, atten = 0.f;

    bool operator== (const BandSettings& o) const noexcept
    {
        return on == o.on && type == o.type && freq == o.freq && gain == o.gain
            && q == o.q && slope == o.slope && boost == o.boost && atten == o.atten;
    }
    bool operator!= (const BandSettings& o) const noexcept { return ! (*this == o); }
};

// Interpolación log-log (extrapola linealmente en log-log fuera de la tabla).
inline double loglogInterp (double x, const double* xs, const double* ys, int n) noexcept
{
    int i = 0;
    while (i < n - 2 && x > xs[i + 1]) ++i;
    const double t = (std::log (x) - std::log (xs[i])) / (std::log (xs[i + 1]) - std::log (xs[i]));
    return std::exp (std::log (ys[i]) + t * (std::log (ys[i + 1]) - std::log (ys[i])));
}

// Convierte los ajustes estáticos de una banda en los ajustes "en vivo" según cuánto está actuando la dinámica.
// Devuelve el factor de escala para EqBand::design (BOOBTEC escala sus mandos; el resto suma Range*amount a la ganancia).
inline double applyDynamics (const BandSettings& s, bool dynOn, double rangeDb, double amount, BandSettings& out) noexcept
{
    out = s;
    if (! dynOn) return 1.0;
    if (isBoobtec (s.type))
    {   // BOOBTEC: en reposo la curva queda tal cual (boost/atten); con la dinamica el Range sube o baja el pico de la curva (en dB) multiplicando sus mandos
        const double peak = std::abs (s.type == BOOBTEC ? (double) s.boost * kBoobtecDbPerStep - (double) s.atten * kBoobtecAttDbPerStep
                                                        : (double) s.boost * kBoobHighDbPerStep - (double) s.atten * kBoobHighAttDbPerStep);
        return peak > 0.1 ? std::max (0.0, 1.0 + rangeDb * amount / peak) : 1.0;
    }
    out.gain = s.gain + (float) (rangeDb * amount);
    return 1.0;
}

// ---------------------------------------------------------------------------------------------
// Filtros de corte con pendiente CONTINUA (de 1 dB/oct en 1 dB/oct, 0..96).
// Se parte del prototipo Butterworth de orden entero N = floor(slope/6) y N+1, y se interpola
// sección a sección (frecuencia y Q propias de cada sección, en escala logarítmica). Así la respuesta
// cambia de forma continua con el slope, sin saltos ni clics, y en los múltiplos de 6 dB/oct es
// exactamente Butterworth. Después se calibra la frecuencia para que siempre haya -3 dB en fc.
// ---------------------------------------------------------------------------------------------
constexpr double kFarPole = 150.0;    // polo "lejano" (invisible) que convierte un polo real en una sección de 2º orden

struct CutSec { double w0, q; };

// Secciones del Butterworth de orden N, ordenadas por Q ascendente. En orden impar la primera sección
// es un polo real en 1 más un polo lejano.
inline int butterSections (int N, CutSec* out) noexcept
{
    int c = 0;
    if (N <= 0) return 0;
    if (N % 2 == 1)
        out[c++] = { std::sqrt (kFarPole), std::sqrt (kFarPole) / (1.0 + kFarPole) };
    for (int k = 1; k <= N / 2; ++k)
    {
        // ángulo del polo respecto al eje real negativo (par: (2k-1)pi/2N ; impar: k pi/N)
        const double th = (N % 2 == 0) ? (2.0 * k - 1.0) * kPi / (2.0 * N) : k * kPi / N;
        out[c++] = { 1.0, 1.0 / (2.0 * std::cos (th)) };
    }
    return c;
}

// Devuelve el número de secciones (siempre 8) del prototipo pasa-bajos para una pendiente continua en dB/oct.
// Las secciones salen de una tabla ajustada por mínimos cuadrados a |H|^2 = 1/(1+(f/fc)^(slope/3)) (CutTable.h),
// una fila por dB/oct, interpolada en el dominio logarítmico. Valores por debajo de 6 dB/oct se tratan como 6.
inline int cutPrototype (double slopeDbOct, CutSec* out) noexcept
{
    const double s = std::clamp (slopeDbOct, 6.0, 96.0);   // el corte más suave es 6 dB/oct
    const double sc = s - 6.0;
    int r = (int) std::floor (sc);
    if (r > kCutRows - 2) r = kCutRows - 2;
    const double t = sc - r;
    for (int i = 0; i < 8; ++i)
    {
        out[i] = { std::exp ((1.0 - t) * kCutTable[r][i]     + t * kCutTable[r + 1][i]),
                   std::exp ((1.0 - t) * kCutTable[r][8 + i] + t * kCutTable[r + 1][8 + i]) };
    }

    // calibración: -3 dB exactos en fc para cualquier pendiente (escala global de frecuencia)
    auto gain2 = [&] (double kappa)
    {
        double p = 1.0;
        for (int i = 0; i < 8; ++i)
        {
            const double w0 = kappa * out[i].w0, d = w0 * w0 - 1.0, e = w0 / out[i].q;
            p *= (w0 * w0 * w0 * w0) / (d * d + e * e);
        }
        return p;
    };
    {
        double lo = std::log (0.2), hi = std::log (5.0);
        for (int it = 0; it < 40; ++it)
        {
            const double mid = 0.5 * (lo + hi);
            if (gain2 (std::exp (mid)) < 0.5) lo = mid; else hi = mid;
        }
        const double kappa = std::exp (0.5 * (lo + hi));
        for (int i = 0; i < 8; ++i) out[i].w0 *= kappa;
    }
    return 8;
}

// Cortes de 96 a 120 dB/oct: Butterworth de orden N = slope/6 (16..20) interpolado sección a sección entre N y N+1 (10 secciones como máximo).
// En 96 dB/oct coincide exactamente con la tabla de arriba (Butterworth de orden 16).
inline int cutPrototypeSteep (double slopeDbOct, CutSec* out) noexcept
{
    const double sc = std::clamp (slopeDbOct, 96.0, 120.0) / 6.0;
    const int N = std::min (19, (int) std::floor (sc));
    const double t = sc - N;
    const CutSec neutral { 1000.0, 0.7071 };
    CutSec a[10], b[10], ta[10], tb[10];
    for (int i = 0; i < 10; ++i) a[i] = b[i] = neutral;
    const int na = butterSections (N, ta), nb = butterSections (N + 1, tb);
    for (int i = 0; i < na; ++i) a[10 - na + i] = ta[i];
    for (int i = 0; i < nb; ++i) b[10 - nb + i] = tb[i];
    for (int i = 0; i < 10; ++i)
        out[i] = { std::exp ((1.0 - t) * std::log (a[i].w0) + t * std::log (b[i].w0)),
                   std::exp ((1.0 - t) * std::log (a[i].q)  + t * std::log (b[i].q)) };
    // calibración: -3 dB exactos en fc
    auto gain2 = [&] (double kappa)
    {
        double p = 1.0;
        for (int i = 0; i < 10; ++i)
        {
            const double w0 = kappa * out[i].w0, d = w0 * w0 - 1.0, e = w0 / out[i].q;
            p *= (w0 * w0 * w0 * w0) / (d * d + e * e);
        }
        return p;
    };
    double lo = std::log (0.2), hi = std::log (5.0);
    for (int it = 0; it < 40; ++it) { const double mid = 0.5 * (lo + hi); if (gain2 (std::exp (mid)) < 0.5) lo = mid; else hi = mid; }
    const double kappa = std::exp (0.5 * (lo + hi));
    for (int i = 0; i < 10; ++i) out[i].w0 *= kappa;
    return 10;
}

// Cualquier pendiente de corte (6..120 dB/oct): hasta 96 la tabla, por encima el Butterworth interpolado.
inline int cutPrototypeAny (double slopeDbOct, CutSec* out) noexcept
{
    return slopeDbOct > 96.0 ? cutPrototypeSteep (slopeDbOct, out) : cutPrototype (slopeDbOct, out);
}

// AP TIT: Q proporcional a |ganancia|, interpolación cúbica monótona (PCHIP).
// Fuera de 2.10..12.00 dB se extrapola con la pendiente del extremo; las ganancias negativas usan su magnitud.
inline double apTitQ (double gainDb) noexcept
{
    static const double xs[5] = { 2.10, 4.03, 6.10, 8.90, 12.00 };
    static const double ys[5] = { 0.332, 0.435, 0.487, 0.565, 0.608 };
    const double x = std::abs (gainDb);

    double h[4], d[4], m[5];
    for (int i = 0; i < 4; ++i) { h[i] = xs[i + 1] - xs[i]; d[i] = (ys[i + 1] - ys[i]) / h[i]; }

    for (int i = 1; i < 4; ++i)
    {
        if (d[i - 1] * d[i] <= 0.0) { m[i] = 0.0; continue; }
        const double w1 = 2.0 * h[i] + h[i - 1], w2 = h[i] + 2.0 * h[i - 1];
        m[i] = (w1 + w2) / (w1 / d[i - 1] + w2 / d[i]);
    }
    auto endSlope = [] (double h0, double h1, double d0, double d1)
    {
        double e = ((2.0 * h0 + h1) * d0 - h0 * d1) / (h0 + h1);
        if (e * d0 <= 0.0) e = 0.0;
        else if (d0 * d1 <= 0.0 && std::abs (e) > 3.0 * std::abs (d0)) e = 3.0 * d0;
        return e;
    };
    m[0] = endSlope (h[0], h[1], d[0], d[1]);
    m[4] = endSlope (h[3], h[2], d[3], d[2]);

    double q;
    if (x <= xs[0])       q = ys[0] + m[0] * (x - xs[0]);
    else if (x >= xs[4])  q = ys[4] + m[4] * (x - xs[4]);
    else
    {
        int i = 0;
        while (i < 3 && x > xs[i + 1]) ++i;
        const double t = (x - xs[i]) / h[i], t2 = t * t, t3 = t2 * t;
        q = (2 * t3 - 3 * t2 + 1) * ys[i] + (t3 - 2 * t2 + t) * h[i] * m[i]
          + (-2 * t3 + 3 * t2) * ys[i + 1] + (t3 - t2) * h[i] * m[i + 1];
    }
    return std::clamp (q, 0.05, 4.0);
}

// Bell con pendiente: campana de orden alto (prototipo Butterworth pasa-bajos llevado a pasa-banda y a digital con la transformada bilineal).
// L = slope/12 (1..8): los flancos caen 12*L dB/oct y hay 2*L secciones. f1 y f2 son los bordes (donde la ganancia es la mitad en dB).
inline int steepBell (double fs, double f1, double f2, double gDb, int L, Biquad::Coeffs* out) noexcept
{
    using cd = std::complex<double>;
    const double G = std::pow (10.0, gDb / 20.0), GB = std::sqrt (G);
    const double eps = std::sqrt ((G * G - GB * GB) / (GB * GB - 1.0));
    const int M = 2 * L;                                      // polos del prototipo pasa-bajos
    const double rp = std::pow (eps, -1.0 / M), rz = std::pow (G / eps, 1.0 / M);
    const double O1 = std::tan (kPi * f1 / fs), O2 = std::tan (kPi * f2 / fs);
    const double B = O2 - O1, O0sq = O1 * O2;
    int n = 0;
    for (int k = 1; k <= L; ++k)
    {
        const double th = kPi / 2.0 + (2.0 * k - 1.0) * kPi / (2.0 * M);
        const cd pp = std::polar (rp, th), zz = std::polar (rz, th);
        for (int br = 0; br < 2; ++br)
        {
            auto root = [&] (cd v) { const cd d = std::sqrt (v * v * (B * B) - 4.0 * O0sq); return (v * B + (br == 0 ? d : -d)) * 0.5; };
            const cd sp = root (pp), sz = root (zz);
            const cd zp = (1.0 + sp) / (1.0 - sp), zr = (1.0 + sz) / (1.0 - sz);
            Biquad::Coeffs c;
            c.a1 = -2.0 * zp.real(); c.a2 = std::norm (zp);
            const double nb1 = -2.0 * zr.real(), nb2 = std::norm (zr);
            const double k0 = (1.0 + c.a1 + c.a2) / (1.0 + nb1 + nb2);   // ganancia 1 en continua (en los extremos la campana vale 0 dB)
            c.b0 = k0; c.b1 = k0 * nb1; c.b2 = k0 * nb2;
            out[n++] = c;
        }
    }
    return n;
}

class EqBand
{
public:
    static constexpr int kMaxStages = 16;   // la Bell con pendiente usa 2 secciones por cada 12 dB/oct (hasta 96 dB/oct)

    // dyn = factor 0..1 que escala la ganancia (lo usa el modo dinámico)
    void design (const BandSettings& s, double fs, double dyn, int rampSamples = 0) noexcept
    {
        active = s.on;
        int n = 0;
        // con rampa (modo dinamico): si la banda tiene la misma estructura que en el diseno anterior, los coeficientes se interpolan muestra a muestra
        const bool ramp = rampSamples > 0 && s.type == lastType && s.on && numStages > 0;
        auto add = [&] (const Biquad::Coeffs& c)
        {
            if (n >= kMaxStages) return;
            if (ramp && n < numStages) stages[(size_t) n].setRamp (c, rampSamples); else stages[(size_t) n].set (c);
            ++n;
        };

        const double nyq = 0.49 * fs;
        double f = std::clamp ((double) s.freq, 10.0, nyq);
        { double sl, sh; if (shelfFreqLimits (s.type, sl, sh)) f = std::clamp (f, sl, std::min (sh, nyq)); }   // shelves emulados: solo el rango medido
        const double g = (double) s.gain * dyn;
        const double q = std::max (0.025, (double) s.q);

        switch (s.type)
        {
            case Bell:
            {
                // Slope <= 17 dB/oct: campana normal. Con 18 o más: campana de orden alto con flancos de 'slope' dB/oct (hasta 96)
                const int L = std::clamp ((int) std::lround (s.slope / 12.0), 1, kMaxStages / 2);
                if (s.slope < 18.f || std::abs (g) < 0.02) { add (Biquad::peak (fs, f, q, g)); break; }
                const double bwOct = 2.0 * std::asinh (0.5 / q) / std::log (2.0);   // ancho de banda en octavas (el de la campana normal)
                const double r = std::exp2 (0.5 * bwOct);
                const double f1 = std::clamp (f / r, 5.0, 0.95 * nyq), f2 = std::clamp (f * r, f1 * 1.01, 0.98 * nyq);
                Biquad::Coeffs cs[kMaxStages];
                const int cnt = steepBell (fs, f1, f2, g, L, cs);
                for (int i = 0; i < cnt; ++i) add (cs[i]);
                break;
            }
            case SLTIT:  add (Biquad::peak (fs, f, std::clamp (q, kSltitQMin, kSltitQMax), g)); break;
            case TIT250: add (Biquad::peak (fs, f, std::clamp (q, kTit250QMin, kTit250QMax), g)); break;
            case APTIT:  add (Biquad::peak (fs, f, apTitQ (g), g)); break;   // Q bloqueada: depende de los dB
            case TITSKY:
            {
                double fm, qs; const double gc = std::clamp (g, -kTitSkyMaxDb, kTitSkyMaxDb);
                titSkyShape (gc, fm, qs);
                add (Biquad::highShelf (fs, std::clamp (f * fm, 10.0, nyq), qs, gc));
                break;
            }

            case LowShelf:
            case HighShelf:
            {
                const int sec = std::clamp ((int) std::lround (s.slope / 12.0), 1, kMaxStages);
                // La Q de los shelves se comporta como la pendiente S del shelf clasico (Q = S): Q 1 = flanco sin resonancia (Q de polos 0.7071);
                // coincide con el de referencia (Q 0.5 y +2 dB dan 0.5; Q 1 da 0.7071). Q de polos = 1/sqrt((A+1/A)(1/S-1)+2)
                const double gs = g / sec, As = std::pow (10.0, gs / 40.0);
                const double rad = std::max (0.01, (As + 1.0 / As) * (1.0 / q - 1.0) + 2.0);
                const double qs = 1.0 / std::sqrt (rad);
                for (int i = 0; i < sec; ++i)
                    add (s.type == LowShelf ? Biquad::lowShelf  (fs, f, qs, gs)
                                            : Biquad::highShelf (fs, f, qs, gs));
                break;
            }

            case LowCut:
            case HighCut:
            {
                CutSec secs[10];
                const int cnt = cutPrototypeAny ((double) s.slope, secs);
                const double C = 1.0 / std::tan (kPi * f / fs);          // pre-warp global en fc
                for (int k = 0; k < cnt; ++k)
                    add (Biquad::cutSection (C, secs[k].w0, secs[k].q, s.type == LowCut));
                break;
            }

            case SLTITLowCut:
            case SLTITHighCut:
            {
                const bool lc = s.type == SLTITLowCut;
                const double fcut = lc ? std::clamp (f, 10.0, 0.45 * nyq) : std::clamp (f, 20.0, 0.98 * nyq);
                CutSec secs[8];
                const int cnt = cutPrototype (lc ? 18.0 : 12.0, secs);
                const double C = 1.0 / std::tan (kPi * fcut / fs);
                for (int k = 0; k < cnt; ++k)
                    add (Biquad::cutSection (C, secs[k].w0, secs[k].q, lc));
                break;
            }
            case SLTITLowShelf:
                add (Biquad::lowShelf (fs, std::clamp (sltitShelfCorner (kSltitLfLabel, kSltitLfCorner, std::clamp (f, 10.0, nyq * 0.9)), 10.0, nyq), kSltitLowShelfQ, g));
                break;
            case SLTITHighShelf:
                add (Biquad::highShelf (fs, std::clamp (sltitShelfCorner (kSltitHfLabel, kSltitHfCorner, std::clamp (f, 20.0, nyq * 0.9)), 10.0, nyq), kSltitHighShelfQ, g));
                break;

            case APTITLowShelf:
                add (Biquad::lowShelf (fs, std::clamp (apLowCorner (f, g), 10.0, nyq), kApLowShelfQ, g));
                break;
            case APTITHighShelf:
                add (Biquad::highShelf (fs, std::clamp (apHighCorner (f, g), 10.0, nyq), kApHighShelfQ, g));
                break;

            case Notch:    add (Biquad::notch    (fs, f, q)); break;
            case BandPass: add (Biquad::bandpass (fs, f, q)); break;
            case AllPass:  add (Biquad::allpass  (fs, f, q)); break;

            case TiltShelf:
            case TiltFlat:
            {
                const double tq = (s.type == TiltShelf) ? std::clamp (q, 0.2, 2.0) : 0.3;
                add (Biquad::lowShelf  (fs, f, tq, -g * 0.5));
                add (Biquad::highShelf (fs, f, tq,  g * 0.5));
                break;
            }

            case BOOBTEC:
            {
                // anclas medidas en las 4 posiciones del selector (frecuencias reales 25, 45, 89.18 y 136.94 Hz)
                static const double xs[4]     = { 25.0, 45.0, 89.18, 136.94 };
                static const double fBoost[4] = { 32.33, 76.99, 145.84, 239.56 };   // centro del shelf de boost a 10
                static const double fAtt[4]   = { 59.6, 102.4, 247.4, 436.6 };      // centro del shelf de atten a 10
                static const double fBell[4]  = { 120.2, 237.2, 506.3, 862.6 };     // centro de la campana (boost + atten)
                static const double gBell[4]  = { -8.3, -7.3, -8.4, -8.7 };         // profundidad de la campana a 10
                const double fi = boobtecSnap (f);
                const double bn = std::clamp ((double) s.boost * dyn / 10.0, 0.0, 1.0);
                const double an = std::clamp ((double) s.atten * dyn / 10.0, 0.0, 1.0);
                const double gB10 = 10.0 * kBoobtecDbPerStep, gA10 = 10.0 * kBoobtecAttDbPerStep;
                auto lowerFreq = [] (double f10, double g, double g10) { return f10 * std::pow (10.0, kBoobtecFreqExp * (g10 - g) / 40.0); };
                const double b10 = loglogInterp (fi, xs, fBoost, 4), a10 = loglogInterp (fi, xs, fAtt, 4);
                const double l10 = loglogInterp (fi, xs, fBell, 4);
                double bell10 = gBell[3];
                if (fi <= xs[0]) bell10 = gBell[0];
                else for (int i = 0; i < 3; ++i)
                    if (fi <= xs[i + 1]) { const double t = std::log (fi / xs[i]) / std::log (xs[i + 1] / xs[i]); bell10 = gBell[i] + t * (gBell[i + 1] - gBell[i]); break; }

                if (bn > 0.0)
                {
                    const double g = bn * gB10;
                    add (Biquad::lowShelf (fs, std::clamp (lowerFreq (b10, g, gB10), 5.0, nyq), kBoobtecBoostQ, g));
                }
                if (an > 0.0)
                {
                    // sin boost: shelf hacia abajo; con boost el atten se convierte en campana (mezcla continua)
                    const double w = bn > 0.0 ? 1.0 - std::pow (1.0 - bn, 1.4) : 0.0;
                    const double g = an * gA10;
                    if (w < 0.999)
                        add (Biquad::lowShelf (fs, std::clamp (lowerFreq (a10, g, gA10), 5.0, nyq), kBoobtecAttQ, -g * (1.0 - w)));
                    if (w > 0.001)
                    {
                        const double fb = l10 * (1.0 + 0.47 * (1.0 - an));
                        add (Biquad::peak (fs, std::clamp (fb, 5.0, nyq), kBoobtecBellQ, bell10 * std::pow (an, 0.5) * w));
                    }
                }
                break;
            }
            case BOOBTECHigh:
            {
                const double bv = std::clamp ((double) s.boost * dyn, 0.0, 10.0), av = std::clamp ((double) s.atten * dyn, 0.0, 10.0);
                const double bf = boobHighTaper (kBoobHighBoostX, kBoobHighBoostY, bv), af = boobHighTaper (kBoobHighAttX, kBoobHighAttY, av);
                const int a = boobHighAttIndex (s.slope);
                double fc = 1000.0, gB = 0.0;
                if (bf > 0.0)
                {
                    const double bw = boobHighBandwidth (q);
                    const int i = boobHighIndex (f);
                    const double mix = std::min (bw / 4.6, 1.0);
                    fc = kBoobHighCentreSharp[i] + mix * (kBoobHighCentreBroad[i] - kBoobHighCentreSharp[i]);
                    gB = bf * boobHighInterp (kBoobHighBwGain, bw);
                    add (Biquad::peak (fs, std::clamp (fc, 20.0, nyq), boobHighInterp (kBoobHighBwQ, bw), gB));
                }
                if (af > 0.0)
                    add (Biquad::highShelf (fs, std::clamp (kBoobHighAttCorner[a], 20.0, nyq), kBoobHighAttQ[a], -af * kBoobHighAttDb10[a]));
                // con Boost y Atten a la vez el original no suma sin mas: la zona del pico queda mas alta (medido: ~+25 % del pico con ambos a tope)
                if (bf > 0.0 && af > 0.0)
                    add (Biquad::peak (fs, std::clamp (fc * 1.1, 20.0, nyq), 1.0, 0.25 * gB * af));
                break;
            }
            default: break;
        }

        for (int i = numStages; i < n; ++i) stages[(size_t) i].reset();
        numStages = n;
        lastType = s.type;
    }

    template <typename T>
    void process (T* d, int n, int ch) noexcept
    {
        for (int i = 0; i < numStages; ++i) stages[(size_t) i].process (d, n, ch);
    }

    double magnitudeDb (double f, double fs) const noexcept
    {
        if (! active || numStages == 0) return 0.0;
        const double w = 2.0 * kPi * std::min (f, 0.499 * fs) / fs;   // nunca por encima de Nyquist: evita que la curva dibujada "rebote"
        double m = 1.0;
        for (int i = 0; i < numStages; ++i) m *= stages[(size_t) i].magnitude (w);
        return 20.0 * std::log10 (std::max (m, 1.0e-9));
    }

    // igual que magnitudeDb pero con la trigonometria del punto ya calculada (c1 = cos w, s1 = sin w, c2 = cos 2w, s2 = sin 2w)
    double magnitudeDbPre (double c1, double s1, double c2, double s2) const noexcept
    {
        if (! active || numStages == 0) return 0.0;
        double m = 1.0;
        for (int i = 0; i < numStages; ++i) m *= stages[(size_t) i].magnitudeSq (c1, s1, c2, s2);
        return 10.0 * std::log10 (std::max (m, 1.0e-18));
    }

    void reset() noexcept { for (auto& s : stages) s.reset(); }
    bool isActive() const noexcept { return active && numStages > 0; }

private:
    std::array<Biquad, kMaxStages> stages;
    int numStages = 0, lastType = -1;
    bool active = false;
};
} // namespace titq
