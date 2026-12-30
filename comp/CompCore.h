#pragma once
// Núcleo del compresor TIT COMP (sin dependencias de JUCE): curva estática, detector y balística por modo.
#include <algorithm>
#include <cmath>

namespace titc
{
enum Mode { Clean = 0, VCA, FET, FETB, OPTO, VARI, MU, DXX, DIG, UP, SL, AP, NumModes };

struct Settings
{
    int mode = Clean;
    double thr = -18.0, ratio = 4.0, knee = 6.0;
    double attackMs = 10.0, releaseMs = 120.0, holdMs = 0.0;
    double range = 60.0;     // reducción máxima en dB
    double link = 1.0;       // 0..1
    bool   autoRel = false;  // release automático (Clean y VCA TIT)
    // mandos propios de cada compresor original
    double fin = 36.0, fout = 19.0;   // FET: Input y Output (0..48)
    bool   optLimit = false;          // OPTO: interruptor Compress / Limit (Limit = misma celula, curva de compresion mas fuerte)
    bool   fetAll = false;            // FET / FET B: modo ALL (los cuatro botones de ratio pulsados)
    double gain = 26.0;               // opto: Gain 0..100
    double pr = 40.0;                 // opto: Peak Reduction 0..100
    double vin = 0.0, vthr = 10.0;    // variable-mu: Input Gain (atenuación 0..20) y Threshold 0..10
    // TIT MU (variable-mu de dos canales medido): Input Trim dB, Threshold 0..10, Attack posicion 0..4 (5 posiciones), Recovery posicion 0..4 (5 posiciones), Make Up 0..19 dB, Filtro sidechain Hz (0 = off)
    double muTrim = 0.0, muThr = 2.0, muAtt = 1.0, muRec = 2.0, muMk = 0.0, muFilt = 0.0;
    double dxComp = 4.0;              // DXX TIT: Compression 1.5..100 (100 = infinito)
    double outParam = 0.0;            // mando Out en dB (make-up / Output / Gain según el modo)
    double makeupDb = 0.0;            // resultado: ganancia de salida que se aplica
    bool   color = true;              // saturación / timbre medido de cada compresor original (siempre activo en los modos analógicos; Clean, TIT DIGITAL y UPWARD no añaden nada)
    double slThr = -10.0, slRatio = 4.0;   // SL TIT: Threshold (escala del mando, -20..+10) y Ratio (1.5..100 = inf)
    bool   slFast = false;                 // SL TIT: Fast Attack
    double apThr = -15.0, apRatio = 4.0;   // AP TIT: Threshold (escala del mando, -20..+10) y Ratio (1.5..100 = inf)
    int    apKnee = 0;                     // AP TIT: Knee 0 hard / 1 med / 2 soft
    int    apThrust = 1;  bool apOld = false;     // AP TIT: Thrust 0 normal / 1 med / 2 loud (filtro del detector) y Type (new / old)
    double colA = 1.0;                // variable-mu: ganancia lineal de entrada tras Input Gain (1 = a fondo), la fija derive()
    double vShift = 0.0;              // variable-mu: desplazamiento (dB) del nivel que ve la curva de reducción por Input Gain, lo fija derive()
};


// ---- Límites de cada modo: solo se pueden mover los mandos como en el compresor original ----
struct ModeLocks { bool attack, release, ratio, knee, hold, autoRel; };   // true = el mando está bloqueado (autoRel: true = disponible)
inline ModeLocks locksFor (int mode) noexcept
{
    switch (mode)
    {
        case VCA:  return { false, false, false, true,  true,  true  };   // VCA bus: ataque, release y ratio por pasos; rodilla fija; Auto
        case FET:
        case FETB: return { false, false, false, true,  true,  false };   // FET: ataque y release continuos dentro de su rango; ratio 4/8/12/20
        case OPTO: return { true,  true,  true,  true,  true,  false };   // opto: sin ataque ni release ni ratio seleccionables
        case VARI: return { true,  false, true,  true,  true,  false };   // variable-mu: ataque fijo; release = 6 posiciones de Time Constant
        case MU:   return { true,  true,  true,  true,  true,  false };   // TIT MU: mandos propios (Attack y Recovery de 0 a 10)
        case DXX:  return { true,  true,  true,  true,  true,  false };   // DXX TIT: Threshold, Compression y Output Gain; ataque/release dependientes del programa (fijos)
        case SL:   return { true,  false, true,  true,  true,  false };   // SL TIT: ataque = interruptor Fast Attack; release libre; ratio y umbral propios
        case AP:   return { false, false, true,  true,  true,  false };   // AP TIT: ataque y release libres; ratio, umbral y rodilla propios
        case UP:   return { false, false, false, false, false, false };   // UPWARD: todo libre (sin Auto Release)
        default:   return { false, false, false, false, false, true  };   // Clean y TIT DIGITAL: libres, con Auto Release
    }
}
inline double snapLog (double x, const double* t, int n) noexcept
{
    double best = t[0];
    for (int i = 1; i < n; ++i)
        if (std::abs (std::log (std::max (1.0e-9, x) / t[i])) < std::abs (std::log (std::max (1.0e-9, x) / best))) best = t[i];
    return best;
}
// Ajusta los valores a lo que permite el original (el procesador lo aplica siempre; el editor refleja el resultado en los mandos)
inline void constrain (Settings& s) noexcept
{
    static const double vcaA[] = { 0.1, 0.3, 1.0, 3.0, 10.0, 30.0 }, vcaR[] = { 100.0, 300.0, 600.0, 1200.0 }, vcaRat[] = { 2.0, 4.0, 10.0 };
    static const double fetRat[] = { 4.0, 8.0, 12.0, 20.0 }, variTc[] = { 100.0, 200.0, 800.0, 1100.0, 1500.0, 2500.0 };
    s.autoRel = s.autoRel && (s.mode == VCA || s.mode == Clean || s.mode == DIG);
    if (s.mode == UP) { s.knee = std::clamp (s.knee, 0.0, 30.0); }
    switch (s.mode)
    {
        case VCA:
            s.attackMs = snapLog (s.attackMs, vcaA, 6); s.releaseMs = snapLog (s.releaseMs, vcaR, 4);
            s.ratio = snapLog (s.ratio, vcaRat, 3);
            { const double u = std::clamp (std::log (std::max (s.attackMs, 10.0) / 10.0) / std::log (3.0), 0.0, 1.0); s.knee = s.ratio < 3.0 ? 23.75 + 1.2 * u : (s.ratio < 7.0 ? 10.6 + 1.8 * u : 1.57); }   // medido en el original de referencia (7 curvas, error 0.25 dB): la rodilla depende del boton de ratio (2:1 muy ancha, 10:1 dura)
            s.holdMs = 0.0; break;
        case FET:
        case FETB:
            s.attackMs = std::clamp (s.attackMs, 0.02, 0.8); s.releaseMs = std::clamp (s.releaseMs, 50.0, 1100.0);
            s.ratio = snapLog (s.ratio, fetRat, 4); s.knee = (s.fetAll || s.ratio > 15.0) ? 1.0 : 3.0; s.holdMs = 0.0; break;   // medido (FET y FET B): con el 20 y con ALL la rodilla es de ~1 dB; con 4/8/12 sigue en 3 dB
        case OPTO:
            s.attackMs = 0.5; s.releaseMs = 1500.0; s.ratio = s.optLimit ? 8.29 : 4.34; s.knee = s.optLimit ? 8.76 : 7.28; s.holdMs = 0.0; break;   // curva medida (Peak Reduction 35/50/68/85, tonos de 1 kHz): ratio 4.3:1, rodilla 7.3 dB, error 0.2 dB
        case MU:
            s.attackMs = 1.0; s.releaseMs = 500.0; s.ratio = 2.0; s.knee = 20.0; s.holdMs = 0.0;
            s.muTrim = std::clamp (s.muTrim, -24.0, 24.0); s.muThr = std::clamp (s.muThr, 0.0, 10.0); s.muAtt = std::clamp (std::round (s.muAtt), 0.0, 4.0);
            s.muRec = std::clamp (std::round (s.muRec), 0.0, 4.0); s.muMk = std::clamp (s.muMk, 0.0, 19.0);
            s.muFilt = s.muFilt < 25.0 ? 0.0 : std::clamp (std::round (s.muFilt / 50.0) * 50.0, 50.0, 250.0); break;
        case DXX:
            s.attackMs = 16.0; s.releaseMs = 100.0; s.ratio = std::clamp (s.dxComp, 1.5, 100.0); s.knee = 0.0; s.holdMs = 0.0;
            s.thr = std::clamp (s.thr, -58.3, -8.7); break;
        case VARI:
            s.attackMs = 1.5; s.releaseMs = snapLog (s.releaseMs, variTc, 6); s.ratio = 6.5; s.knee = 9.0; s.holdMs = 0.0; break;
        case SL:
            s.slThr = std::clamp (s.slThr, -20.0, 10.0); s.slRatio = std::clamp (s.slRatio, 1.5, 100.0); s.releaseMs = std::clamp (s.releaseMs, 100.0, 4000.0);
            s.attackMs = s.slFast ? 1.5 : 44.0; s.ratio = s.slRatio; s.knee = 0.0; s.holdMs = 0.0; break;
        case AP:
            s.apThr = std::clamp (s.apThr, -20.0, 10.0); s.apRatio = std::clamp (s.apRatio, 1.5, 100.0); s.apKnee = std::clamp (s.apKnee, 0, 2);
            s.attackMs = std::clamp (s.attackMs, 0.03, 30.0); s.releaseMs = std::clamp (s.releaseMs, 50.0, 3000.0);
            s.ratio = s.apRatio; s.knee = 0.0; s.holdMs = 0.0; break;
        default: break;
    }
}

// Traduce los mandos propios de cada original a umbral interno (dBFS) y ganancia de salida (medido en un DAW con los originales)
// SL TIT: la ganancia en reposo (por debajo del umbral) del original cambia con el umbral y el ratio (medido con tonos de -60 dBFS):
// ratio 2: +1.34 .. -3.01 dB para umbral -20 .. +10; el ratio la sube (tabla por umbral); a +10 vale -3.01 con cualquier ratio
inline double logTable (double x, const double* xs, const double* ys, int n) noexcept;
// SL TIT: ajuste fino del inicio de la reduccion segun umbral y ratio (medido en el plugin de referencia; se suma al umbral interno, dB)
inline double slThrCorr (double thr, double ratio) noexcept
{
    const double u = std::clamp (thr, -20.0, 10.0);
    double a;
    if (u < -10.0)     a = 0.5 * (-10.0 - u) / 10.0;
    else if (u < 0.0)  a = -0.5 * (u + 10.0) / 10.0;
    else               a = -0.5;
    const double wr = (ratio <= 2.0 && u > -10.0) ? 0.3 : 1.0;
    double extra = 0.0;
    if (u < -10.0 && ratio > 10.0) extra = 0.5 * (-10.0 - u) / 10.0 * std::clamp (std::log (ratio / 10.0) / std::log (10.0), 0.0, 1.0);
    return a * wr + extra;
}
inline double slRestGain (double thr, double ratio) noexcept
{
    static const double tx[] = { -20.0, -15.0, -10.0, -5.0, 0.0, 5.0, 10.0 };
    static const double g2[] = { 1.34, -0.32, -1.14, -1.67, -2.08, -2.47, -3.01 };
    static const double dx[] = { -20.0, -10.0, 0.0, 10.0 };
    static const double dd[4][5] = { { -0.55, 0.0, 1.75, 2.82, 4.39 }, { -0.55, 0.0, 1.11, 1.89, 2.90 }, { -0.3, 0.0, 0.56, 0.95, 1.45 }, { 0.0, 0.0, 0.0, 0.0, 0.0 } };
    static const double rx[] = { 1.5, 2.0, 4.0, 10.0, 100.0 };
    auto lerp = [&] (const double* y) noexcept
    {
        const double u = std::clamp (thr, tx[0], tx[6]);
        int i = 1; while (i < 6 && u > tx[i]) ++i;
        return y[i - 1] + (u - tx[i - 1]) / (tx[i] - tx[i - 1]) * (y[i] - y[i - 1]);
    };
    const double u = std::clamp (thr, -20.0, 10.0);
    int k = 1; while (k < 3 && u > dx[k]) ++k;
    const double w = (u - dx[k - 1]) / (dx[k] - dx[k - 1]);
    double col[5];
    for (int n = 0; n < 5; ++n) col[n] = (1.0 - w) * dd[k - 1][n] + w * dd[k][n];
    return 3.01 + lerp (g2) + logTable (std::clamp (ratio, 1.5, 100.0), rx, col, 5);   // +3.01: medido en el DAW con la rejilla umbral x ratio (el original da 0.00 dB en reposo con el umbral en +10)
}

// SL TIT: diferencia (dB de ganancia) entre el original y el modelo con ratio 1.5 y 3, medida en el DAW con la rejilla umbral (-20/-10/0/+10) x nivel (-39..0 dBFS, de 3 en 3);
// se resta de la reduccion. Pesos: 1 en ratio 1.5 (0 en 2) y 1 en ratio 3 (0 en 2 y en 4)
inline double slShapeCorr (double thr, double ratio, double x) noexcept
{
    static const double c15[4][14] = {
        { -0.88, -0.73, -0.53, -0.25, 0.03, 0.34, 0.61, 0.95, 1.30, 1.62, 1.96, 2.25, 2.52, 2.80 },
        { -0.20, -0.20, -0.20, -0.11, 0.04, 0.23, 0.52, 0.81, 1.12, 1.38, 1.73, 2.09, 2.41, 2.75 },
        { -0.08, -0.08, -0.08, -0.08, -0.08, -0.08, 0.02, 0.16, 0.35, 0.63, 0.93, 1.24, 1.50, 1.85 },
        { 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.08, 0.22, 0.41, 0.68, 0.98 } };
    static const double c3[4][14] = {
        { 0.39, 0.27, 0.16, 0.06, -0.17, -0.25, -0.32, -0.42, -0.64, -0.69, -0.73, -0.94, -1.06, -1.12 },
        { 0.19, 0.19, 0.15, 0.21, 0.11, -0.04, -0.08, -0.32, -0.36, -0.46, -0.54, -0.78, -0.80, -0.87 },
        { 0.09, 0.09, 0.09, 0.09, 0.09, 0.07, 0.15, 0.08, -0.05, -0.10, -0.32, -0.35, -0.45, -0.53 },
        { 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, -0.05, 0.01, -0.09, -0.24, -0.29, -0.53 } };
    const double u = std::clamp (thr, -20.0, 10.0);
    int k = 1; while (k < 3 && u > -20.0 + 10.0 * k) ++k;
    const double w = (u - (-20.0 + 10.0 * (k - 1))) / 10.0;
    const double xl = std::clamp ((x + 39.0) / 3.0, 0.0, 13.0);
    const int i = std::min ((int) xl, 12); const double f = xl - i;
    auto at = [&] (const double (*t)[14]) noexcept { return (1.0 - w) * ((1.0 - f) * t[k - 1][i] + f * t[k - 1][i + 1]) + w * ((1.0 - f) * t[k][i] + f * t[k][i + 1]); };
    const double r = std::clamp (ratio, 1.5, 100.0);
    double out = 0.0;
    if (r < 2.0) out += at (c15) * std::clamp (std::log (2.0 / r) / std::log (2.0 / 1.5), 0.0, 1.0);
    if (r > 2.0 && r < 4.0) out += at (c3) * (r <= 3.0 ? std::log (r / 2.0) / std::log (1.5) : std::log (4.0 / r) / std::log (4.0 / 3.0));
    return out;
}

// AP TIT: ganancia en reposo del original segun umbral y ratio (medida con tonos de -60 dBFS, Thrust med, Type new):
// vale -2.74 dB con el umbral en +10 y sube al bajar el umbral, en proporcion a la pendiente de compresion
inline double apRestGain (double thr, double ratio, bool old) noexcept
{
    static const double tx[] = { -20.0, -10.0, 0.0, 10.0 };
    static const double rx[] = { 1.5, 2.0, 4.0, 10.0, 100.0 }, rx7[] = { 1.5, 2.0, 3.0, 4.0, 6.0, 10.0, 100.0 };
    static const double gg[4][5] = { { 3.8, 4.65, 7.79, 9.58, 10.54 }, { 3.0, 3.59, 6.0, 7.38, 8.12 }, { 1.4, 1.97, 3.32, 4.09, 4.5 }, { 0.0, 0.0, 0.0, 0.0, 0.0 } };   // sobre el valor a +10
    const double u = std::clamp (thr, -20.0, 10.0);
    int k = 1; while (k < 3 && u > tx[k]) ++k;
    const double w = (u - tx[k - 1]) / (tx[k] - tx[k - 1]);
    double col[5];
    for (int n = 0; n < 5; ++n) col[n] = (1.0 - w) * gg[k - 1][n] + w * gg[k][n];
    const double d = logTable (std::clamp (ratio, 1.5, 100.0), rx, col, 5);
    (void) old;   // medido: Type old tiene la misma ganancia en reposo que new (4.47 / 8.89 dB a -15 dB, ratio 2 / 10)
    // ajuste medido con umbral -15 y ratio 1.5 / 3 / 6 (el original queda -1.54 / +0.09 / +0.44 dB respecto a la interpolacion); solo entre los umbrales -20 y -10, donde se midio
    static const double cy[] = { -1.54, 0.0, 0.09, 0.0, 0.44, 0.0, 0.0 };
    const double tri = std::max (0.0, 1.0 - std::abs (u + 15.0) / 5.0);
    return -2.74 + d + tri * logTable (std::clamp (ratio, 1.5, 100.0), rx7, cy, 7);
}

// AP TIT, Type new: ajuste fino del umbral efectivo entre las posiciones del mando de ratio (medido con ratio 1.5 / 3 / 6, rodilla dura, Thrust med, umbral -15):
// en 2 / 4 / 10 el modelo ya coincide; en las posiciones intermedias el original empieza a reducir algo mas tarde (+dB de umbral)
inline double apRatioThrCorr (double ratio) noexcept
{
    static const double rx[] = { 1.5, 2.0, 3.0, 4.0, 6.0, 10.0, 100.0 }, cy[] = { 2.8, 0.0, 1.1, 0.0, 0.4, 0.0, 0.0 };
    return logTable (std::clamp (ratio, 1.5, 100.0), rx, cy, 7);
}
// AP TIT, Type new: el mando de umbral del original no es lineal (el inicio de la reduccion se mueve ~12.5 / 10 / 7 dB entre +10 / 0 / -10 / -20);
// correccion medida (Thrust normal, rodilla dura, 7 ratios x 4 umbrales) sobre la recta "mando - 23.7"; +dB = empieza a reducir mas tarde
inline double apDialThrCorr (double thr, double ratio) noexcept
{
    static const double tx[] = { -20.0, -10.0, 0.0, 10.0 }, rx[] = { 1.5, 2.0, 3.0, 4.0, 6.0, 10.0, 100.0 };
    static const double cy[4][7] = { { 1.3, 2.7, 0.9, 1.7, 1.1, 1.4, 1.3 }, { -1.9, -0.3, -2.3, -1.4, -2.0, -1.7, -1.9 },
                                     { -1.6, -0.2, -1.9, -1.1, -1.7, -1.4, -1.6 }, { 0.9, 2.3, 0.6, 1.5, 0.9, 1.2, 1.1 } };
    const double u = std::clamp (thr, -20.0, 10.0);
    int k = 1; while (k < 3 && u > tx[k]) ++k;
    const double w = (u - tx[k - 1]) / (tx[k] - tx[k - 1]);
    double col[7];
    for (int n = 0; n < 7; ++n) col[n] = (1.0 - w) * cy[k - 1][n] + w * cy[k][n];
    return logTable (std::clamp (ratio, 1.5, 100.0), rx, col, 7);
}
// AP TIT, Type old: inicio de la reduccion (dBFS, rodilla dura) medido en 4 posiciones del mando x 7 ratios (Thrust normal); el filtro del detector de Thrust aporta su propia ganancia a 1 kHz
inline double apOldOnset (double thr, double ratio) noexcept
{
    static const double tx[] = { -20.0, -10.0, 0.0, 10.0 }, rx[] = { 1.5, 2.0, 3.0, 4.0, 6.0, 10.0, 100.0 };
    static const double cy[4][7] = { { -35.1, -36.6, -37.3, -37.6, -37.8, -37.9, -38.1 }, { -28.4, -29.6, -30.5, -30.7, -30.9, -31.0, -31.2 },
                                     { -18.4, -19.5, -20.1, -20.4, -20.6, -20.7, -20.9 }, { -5.8, -7.1, -7.6, -7.8, -7.9, -8.0, -8.2 } };
    const double u = std::clamp (thr, -20.0, 10.0);
    int k = 1; while (k < 3 && u > tx[k]) ++k;
    const double w = (u - tx[k - 1]) / (tx[k] - tx[k - 1]);
    double col[7];
    for (int n = 0; n < 7; ++n) col[n] = (1.0 - w) * cy[k - 1][n] + w * cy[k][n];
    return logTable (std::clamp (ratio, 1.5, 100.0), rx, col, 7);
}
// AP TIT, Type old: pendiente y desplazamiento de umbral medidos (rodilla dura, ratio 2 / 4 / 10), en funcion de u = 1 - 1/ratio
inline double apOldSlope (double ratio) noexcept { return 0.1397 + 0.3525 * (1.0 - 1.0 / std::max (1.0, ratio)); }
inline double apOldThrShift (double ratio) noexcept
{
    const double u = 1.0 - 1.0 / std::clamp (ratio, 1.5, 100.0);
    const double ux[] = { 0.5, 0.75, 0.9 }, dy[] = { 1.0, 3.8, 5.33 };
    if (u <= ux[0]) return std::max (0.0, dy[0] + (u - ux[0]) * 11.2);
    if (u >= ux[2]) return dy[2] + (u - ux[2]) * 10.2;
    const int k = u < ux[1] ? 1 : 2;
    return dy[k - 1] + (dy[k] - dy[k - 1]) * (u - ux[k - 1]) / (ux[k] - ux[k - 1]);
}
// AP TIT, Type old: ajuste fino del umbral efectivo entre posiciones del mando de ratio (medido a ratio 2 / 4 / 10 con umbral -15; +dB = empieza a reducir mas tarde)
inline double apOldRatioThrCorr (double ratio) noexcept
{
    static const double rx[] = { 1.5, 2.0, 4.0, 10.0, 100.0 }, cy[] = { 1.17, 1.17, -1.0, 0.0, 0.0 };
    return logTable (std::clamp (ratio, 1.5, 100.0), rx, cy, 5);
}
// AP TIT: desplazamiento de la reduccion por encima de la rodilla en rodilla media / suave (medido a ratio 2 / 4 / 10, Thrust med)
inline double apKneeOffset (int knee, double ratio, bool old = false) noexcept
{
    if (knee <= 0) return 0.0;
    const double u = 1.0 - 1.0 / std::clamp (ratio, 1.5, 100.0);
    const double ux[] = { 0.5, 0.75, 0.9 };
    const double dm[] = { -1.05, -0.05, 0.2 }, ds[] = { -1.6, 0.45, 1.4 };
    const double dso[] = { 0.8, -0.5, -0.53 }, dmo[] = { 0.5, -0.25, 0.18 };   // Type old, rodilla suave / media: correccion medida a ratio 2 / 4 / 10
    const double* d = knee == 1 ? dm : ds;
    double add[3] = { 0, 0, 0 };
    if (old) for (int i = 0; i < 3; ++i) add[i] = knee == 2 ? dso[i] : dmo[i];
    if (u <= ux[0]) return d[0] + add[0];
    if (u >= ux[2]) return d[2] + add[2];
    const int k = u < ux[1] ? 1 : 2;
    return d[k - 1] + add[k - 1] + (d[k] - d[k - 1] + add[k] - add[k - 1]) * (u - ux[k - 1]) / (ux[k] - ux[k - 1]);
}

inline void derive (Settings& s) noexcept
{
    s.makeupDb = s.outParam;
    switch (s.mode)
    {
        case VCA:   // VCA bus: Threshold libre (dBFS directos); Make-up -5..+15 como el original
            s.makeupDb = std::clamp (s.outParam, -5.0, 15.0); break;
        case FET:
        case FETB:
        {   // FET: Input 0..48 (atenuación; más bajo = más compresión) y Output 0..48 (más bajo = más fuerte, ~0.83 dB por unidad)
            static const double ix[] = { 0.0, 12.0, 28.0, 36.0, 48.0 }, iy[] = { -60.0, -42.0, -30.0, -14.2, -2.0 };
            auto thrOf = [&] (double fin) { const double xx = 48.0 - std::clamp (fin, 0.0, 48.0); int k = 1; while (xx > ix[k]) ++k; return iy[k - 1] + (xx - ix[k - 1]) / (ix[k] - ix[k - 1]) * (iy[k] - iy[k - 1]); };
            s.thr = thrOf (s.fin);   // Input: derecha = mas entrada = mas compresion
            // como en el 1176 real, el Input tambien sube la ganancia de entrada: al darle mas Input comprime mas pero la salida SUBE (antes bajaba). Referencia: Input 13.3 (Rev A, kicks); en la voz con ALL ajusta con Output ~38 en vez de 54
            const double inGain = thrOf (s.mode == FETB ? 13.3 : 13.0) - s.thr;
            s.makeupDb = (s.fout - 29.0) * 0.834 + (s.fetAll ? (s.mode == FETB ? 0.8 : 1.2) : 0.0) + inGain; break;   // Output: derecha = mas nivel (~0.83 dB por unidad); ALL sube la ganancia ~1.2 dB (FET) / ~0.8 dB (FET B), medido
        }
        case OPTO:
        {   // opto: Peak Reduction (medido en 0/25/50/75/100; en 0 casi no comprime) y Gain independiente de la detección:
            // con Gain 0 no suena nada pero la reducción sigue; con Peak Reduction al mínimo no hay compresión. Gain medido: 40 -> +6.7 dB, 100 -> +34.7 dB
            static const double px[] = { 0.0, 25.0, 50.0, 75.0, 100.0 }, py[] = { 0.0, -9.3, -22.1, -37.3, -45.3 };   // umbral (dBFS de pico de un seno) con el mando Peak Reduction en 0/25/50/75/100 (medido con rampa de niveles, Compress)
            const double x = std::clamp (s.pr, 0.0, 100.0); int i = 1; while (x > px[i]) ++i;
            s.thr = py[i - 1] + (x - px[i - 1]) / (px[i] - px[i - 1]) * (py[i] - py[i - 1]);
            if (! s.optLimit)
            {   // Compress: umbral, ratio y rodilla por posicion del Peak Reduction, ajustados midiendo la salida real del plugin contra el original (PR 0/10/25/37.7/53.9, Gain 37.6-38.3);
                // con 0 y 10 el original no comprime (solo satura); 53.9/62.6/74.5/87.3/100 medidos (53.9 repetido) exportando offline con el original activo (Gain 37.9)
                static const double cx[] = { 0.0, 10.0, 25.0, 37.7, 53.9, 62.6, 74.5, 87.3, 100.0 }, ct[] = { 20.0, 20.0, -7.57, -13.10, -18.60, -21.80, -25.36, -36.09, -44.64 },
                                    cr[] = { 2.0, 2.0, 2.34, 2.60, 4.77, 4.88, 4.93, 4.62, 4.35 }, cw[] = { 8.2, 8.2, 8.21, 8.79, 6.82, 7.08, 7.62, 5.91, 9.00 };
                int j = 1; while (j < 8 && x > cx[j]) ++j;
                const double f = (x - cx[j - 1]) / (cx[j] - cx[j - 1]);
                s.thr = ct[j - 1] + f * (ct[j] - ct[j - 1]);
                s.ratio = cr[j - 1] + f * (cr[j] - cr[j - 1]);
                s.knee = cw[j - 1] + f * (cw[j] - cw[j - 1]);
            }
            if (s.optLimit)
            {   // Limit: curva propia por posicion del Peak Reduction (medida en 0/5/25/50/75/100, tonos de 1 kHz; con 75 y 100 casi limita en seco); ataque y release iguales a Compress.
                // Por posicion: umbral, pendiente (1 - 1/ratio) y rodilla; entre puntos se interpola
                static const double lx[] = { 0.0, 5.0, 25.0, 50.0, 75.0, 100.0 }, lt[] = { -0.52, -0.52, -9.97, -20.98, -35.80, -43.80 },
                                    ls[] = { 0.904, 0.904, 0.787, 0.898, 0.990, 0.990 }, lw[] = { 8.62, 8.62, 8.60, 12.13, 17.34, 21.20 };
                int j = 1; while (j < 5 && x > lx[j]) ++j;
                const double f = (x - lx[j - 1]) / (lx[j] - lx[j - 1]);
                s.thr = lt[j - 1] + f * (lt[j] - lt[j - 1]);
                s.ratio = 1.0 / (1.0 - (ls[j - 1] + f * (ls[j] - ls[j - 1])));
                s.knee = lw[j - 1] + f * (lw[j] - lw[j - 1]);
            }
            const double g = std::clamp (s.gain, 0.0, 100.0);
            const double at10 = 0.467 * (10.0 - 25.6);
            s.makeupDb = g < 10.0 ? -120.0 + (g / 10.0) * (at10 + 120.0) : 0.467 * (g - 25.6);
            break;
        }
        case VARI:
        {   // compresor variable-mu medido (25 pistas): Input Gain desplaza la curva de reducción (att de ganancia 0/5/10/15/20 -> 18.94/14.95/9.91/4.99/0 dB; desplazamiento de la curva
            // 19.2/15.1/10.1/5.1/0 dB), el Threshold 0..10 elige la curva (tabla en gainReductionDb) y la ganancia de reposo con el Input Gain a fondo es +1.58 dB
            static const double vx[] = { 0.0, 5.0, 10.0, 15.0, 20.0 }, ag[] = { 18.94, 14.95, 9.91, 4.99, 0.0 }, as[] = { 19.2, 15.1, 10.1, 5.1, 0.0 };
            const double v = std::clamp (s.vin, 0.0, 20.0); int i = 1; while (v > vx[i]) ++i;
            const double u = (v - vx[i - 1]) / (vx[i] - vx[i - 1]);
            const double attG = ag[i - 1] + u * (ag[i] - ag[i - 1]);
            s.vShift = as[i - 1] + u * (as[i] - as[i - 1]);
            s.colA = std::pow (10.0, -attG / 20.0);
            s.makeupDb = 1.58 + std::clamp (s.outParam, -20.0, 20.0) - attG; break;
        }
        case MU:
        {   // Threshold 0..10 como el original: izquierda (MIN) = mas compresion; el umbral sube 20/31.5/46 dB al 50/75/100 % del recorrido; Input Trim entra antes de la curva
            static const double tx[] = { 0.0, 5.0, 7.5, 10.0 }, ty[] = { 0.0, 20.0, 31.5, 46.0 };   // medido en el 0 / 50 / 75 / 100 % del recorrido
            const double q = std::clamp (s.muThr, 0.0, 10.0); int k = 1; while (q > tx[k]) ++k;
            const double shift = ty[k - 1] + (q - tx[k - 1]) / (tx[k] - tx[k - 1]) * (ty[k] - ty[k - 1]);
            s.thr = shift - s.muTrim;
            s.makeupDb = s.muMk; break;   // medido (Thresh al minimo): Input Trim +/-24 no cambia el nivel de salida, solo la cantidad de compresion
        }
        case DXX:   // compresor VCA de referencia medido: Threshold en dBFS directo (knob .01..3 V: -58.3..-8.7 dBFS, 1 = -18.26); Output Gain -20..+20
            s.makeupDb = std::clamp (s.outParam, -20.0, 20.0) + 0.33; break;   // medido con el original: ganancia unidad +0.33 dB
        case AP:    // compresor de bus API medido: Type new = mando - 23.7 dB mas la correccion por mando y ratio; Type old = inicio medido directamente; Thrust filtra el detector (normal plano; med y loud realzan agudos y cortan graves; la ganancia a 1 kHz de su filtro (new 0 / 0.15 / 4.98 dB, old 0 / 0.10 / 2.51 dB) ya esta en el detector y los desplazamientos de aqui la compensan)
            s.thr = s.apOld ? apOldOnset (s.apThr, s.apRatio) + (s.apThrust == 2 ? -2.7 : (s.apThrust == 1 ? -0.1 : 0.0))
                            : s.apThr - 23.7 + (s.apThrust == 2 ? 1.01 : (s.apThrust == 1 ? 0.98 : 1.13)) + apRatioThrCorr (s.apRatio) + apDialThrCorr (s.apThr, s.apRatio);
            s.makeupDb = std::clamp (s.outParam, -24.0, 24.0); break;   // Output = make-up manual del original (ganancia unidad en reposo con Output 0); apRestGain es la ganancia del auto make-up del original y ya no se aplica
        case SL:    // compresor de canal de referencia medido: el inicio de la reduccion es -33 dBFS con el mando en -10 y sube 0.92 dB por dB de mando; Make Up 0..24 dB
            s.thr = 0.92 * (s.slThr + 10.0) - 33.0 + slThrCorr (s.slThr, s.slRatio); s.makeupDb = std::clamp (s.outParam, 0.0, 24.0) + slRestGain (s.slThr, s.slRatio); break;
        default: break;
    }
}


// FET / FET B con el boton 20 y con ALL: color medido aparte (tonos de 1 kHz de -50 a -2 dBFS; ajuste de los armonicos 2 a 5 a unos 6 dB rms)
// FET / FET B: camino de distorsion por modulacion de ganancia (detector de picos rapido menos su media lenta).
// ALL: la reduccion de ganancia del pico menos su media; resto de ratios: el nivel del pico en dB, activado por la reduccion real (g0). Ajustado a las armonicas medidas de los dos originales (50 Hz - 5 kHz, -30..-6 dBFS)
struct FetDist { double relMs, lpMs, asym, gain, g0; bool levelBased; double lvT, lvW; };   // lvT/lvW: puerta suave por nivel (dB): por debajo de lvT casi no hay distorsion (los originales estan limpios a -30 dBFS)
inline FetDist fetDistFor (const Settings& s) noexcept
{
    if (s.fetAll) return s.mode == FETB ? FetDist { 11.876, 30.0, 0.05013, 0.9501, 0.0, false, -28.7, 2.3 } : FetDist { 8.162, 30.0, 0.04488, 1.0766, 0.0, false, -23.4, 4.0 };   // puerta por nivel tambien en ALL: los originales distorsionan menos con poca entrada (FET: -11 dB a -30 dBFS, -3.5 a -24; FET B: -3.5 a -30)
    // subgraves: el filtro lento del detector (lpMs) se alarga en FET 20 (80 ms) y se acorta en ALL (30 ms): la distorsion del subgrave en los kicks queda mucho mas cerca del 1176 (los tonos no cambian)
    if (s.mode == FET && s.ratio > 15.0)   // FET con el 20: ajustado a la rejilla de armonicos 2 a 5 del original (50 Hz - 5 kHz, -30..-3 dBFS) con las capturas de Input 21 / Output 46.57 (error 1.9 dB rms, antes 3.5)
        return FetDist { 51.822, 55.0, 57.952, 1.1488, 0.844, true, 14.919, 1.2565 };   // puerta por nivel mas dura y g0 bajo: a -30 dBFS tras un tono fuerte quedaba reduccion de ganancia residual del balistico y se modulaba (100 Hz: H2 -42 dBc frente a -65 del original); ajustado con la secuencia completa de tonos (los 4 rangos bajos de -30 a -24)
    if (s.mode == FETB && s.ratio > 15.0)   // FET B con el 20: igual, con Input 22 / Output 48 (error 1.3 dB rms, antes 3.6); el Output llega a 48, unos 6 dB menos que el original
        return FetDist { 27.411, 60.0, 0.071784, 0.85052, 4.5539, true, -21.806, 6.0785 };
    if (s.mode == FETB)   // FET B con 4/8/12: en los kicks sobraban +3.5/+2.8/+1.7 dB entre 640 y 2560 Hz frente al original; menos distorsion por modulacion (0.50 en 4, 0.60 en 12), a costa de ~2.5-3 dB menos de armonicos 2 a 5 en tonos
        return FetDist { 36.125, 15.0, 0.07331, 0.50 + (std::clamp (s.ratio, 4.0, 12.0) - 4.0) * 0.0125, 1.7063, true, -21.769, 3.8417 };
    if (s.mode == FET)   // FET 4/8/12 (ajustado de nuevo contra el 1176 FET): menos distorsion en el 4 (en kicks sobraban ~2.5 dB entre 640 y 2560 Hz)
        return FetDist { 46.139, 15.0, 0.06991, 0.85 + (std::clamp (s.ratio, 4.0, 12.0) - 4.0) * 0.03125, 8.3416, true, -26.108, 2.9563 };
    return s.mode == FETB ? FetDist { 36.125, 15.0, 0.07331, 0.7962, 1.7063, true, -21.769, 3.8417 } : FetDist { 46.139, 15.0, 0.06991, 1.0997, 8.3416, true, -26.108, 2.9563 };
}
struct FetColor { double c1, c2, c3, ripK, asym; };
inline bool fetHigh (const Settings& s) noexcept { return (s.mode == FET || s.mode == FETB) && (s.fetAll || s.ratio > 15.0); }
inline FetColor fetColor (const Settings& s) noexcept
{
    if (s.mode == FETB) return s.fetAll ? FetColor { 0.01147, 0.00205, 0.00032, 0.0372, 1.0 } : FetColor { 0.0029735, 0.0060694, 0.022683, 0.0206, 0.933 };
    return s.fetAll ? FetColor { 0.01187, 0.02243, 0.0262, 0.0628, 1.0 } : (s.ratio > 15.0 ? FetColor { 0.010982, 0.0044091, 0.023497, 0.0177, 1.0 } : FetColor { 0.0105, 0.00751, 0.01953, 0.0177, 1.0 });
}

// ---- Color: saturación / timbre de cada compresor (medido con tonos de 100 Hz, 1 kHz y 5 kHz a -30..0 dBFS; apagado por defecto) ----
// Antes de la reducción de ganancia (señal de entrada x, 0 dBFS = 1.0)
inline double colorPre (const Settings& s, double x) noexcept
{
    if (! s.color) return x;
    switch (s.mode)
    {
        case VARI: return x + 0.009 * s.colA * x * x - 0.113 * s.colA * s.colA * x * x * x;   // polinomio estático de la célula de ganancia (independiente de la frecuencia); medido con Input Gain 0 y ~10: a 0 dBFS con Input Gain 0 el 2º armónico da -47 dB y el 3º -30 dB
        case FET:  if (s.fetAll || s.ratio > 15.0) return x + fetColor (s).c1 * x * x;   // con el 20 el 2o armonico estatico es 0: sale de la modulacion y de la salida
                   return x + std::clamp (0.0027 + 0.000565 * (40.0 - s.fin), 0.0027, 0.02) * x * x;   // 2o armonico del FET segun el Input (medido: 0.0027 / 0.014 / 0.02 con Input ~40 / ~20 / ~3); antes 0.012 fijo
        //                                                 // 2º armónico referido a la entrada (-43.5 dB a 0 dBFS comprimiendo, medido con el original FET)
        case FETB: if (fetHigh (s)) return x + fetColor (s).c1 * x * x;
                   return x + 0.0028 * x * x;                                                // 2o armonico de FET B medido (a 1 kHz -54 dB a 0 dBFS; cae mas despacio que x^2 por la parte de salida); los graves salen de la modulacion (PluginProcessor)
        default:   return x;
    }
}
// Después de la reducción y del make-up (señal de salida y)
inline double colorPost (const Settings& s, double y) noexcept
{
    if (! s.color) return y;
    switch (s.mode)
    {
        case FET:  if (fetHigh (s)) { const FetColor f = fetColor (s); return y + f.c2 * y * y - f.c3 * y * y * y; }
                   return y - 0.003 * y * y * y;      // 3er armónico referido a la salida (-66 dB con la salida a -11 dBFS)
        case FETB: if (fetHigh (s)) { const FetColor f = fetColor (s); return y + f.c2 * y * y - f.c3 * y * y * y; }
                   return y + 0.00546 * y * y - 0.004 * y * y * y;   // 2o armonico referido a la salida + 3er armonico estatico bajo; el resto sale del detector rapido (PluginProcessor)
        case DXX:  return y + 0.0043 * y * y - 0.026 * y * y * y;   // 3er armónico -71 dB (1 y 5 kHz); a 100 Hz el -47 dB sale de la modulación de ganancia del detector
        case SL:   return y - 0.0065 * y * y * y;                    // 3er armónico -62 dB con la salida a -3 dBFS (solo etapa analógica, igual en todas las frecuencias)
        case OPTO: { const double v = y + 0.0223 * y * y;   // etapa de valvula (medido en el original comprimiendo, 100 Hz / 1 kHz / 5 kHz a -30..0 dBFS): 2o armonico -46..-52 dB y 3o que sube ~2.6 dB por dB hasta -37..-43 dB; sin dependencia de la frecuencia
                     return v / std::pow (1.0 + std::pow (std::abs (v) / 1.616, 5.836), 1.0 / 5.836); }   // saturacion suave referida a la salida (medida: la salida limita cerca de +6.7 dBFS, -1.2 dB con pico de salida a +5.6 dBFS)
        default:   return y;
    }
}

// Timbre lineal de cada original (medido con un programa sintético: desfase de baja frecuencia = paso alto de 1er orden; desfase de alta = retardo de unos microsegundos)
struct TimbreSpec { double hpHz, delayUs; };
inline TimbreSpec timbreFor (int mode) noexcept
{
    switch (mode)
    {
        case VARI: return { 18.0, 0.8 };
        case FET:  return { 14.0, 0.0 };
        case FETB: return { 15.0, 0.0 };
        case OPTO: return { 0.0, 1.1 };
        default:   return { 0.0, 0.0 };
    }
}
struct Timbre
{
    double x1 = 0.0, y1 = 0.0, ax1 = 0.0, ay1 = 0.0;
    void reset() noexcept { x1 = y1 = ax1 = ay1 = 0.0; }
    inline double process (double x, const TimbreSpec& sp, double fs) noexcept
    {
        double v = x;
        if (sp.hpHz > 0.0)
        {
            const double w = std::tan (3.14159265358979323846 * sp.hpHz / fs), b0 = 1.0 / (1.0 + w), a1 = (1.0 - w) / (1.0 + w);
            const double y = b0 * (v - x1) + a1 * y1; x1 = v; y1 = y; v = y;
        }
        if (sp.delayUs > 0.0)
        {
            const double d = sp.delayUs * 1.0e-6 * fs, a = (1.0 - d) / (1.0 + d);
            const double y = a * v + ax1 - a * ay1; ax1 = v; ay1 = y; v = y;
        }
        return v;
    }
};

// Rodilla efectiva: los modos "suaves" no bajan de un mínimo
inline double effectiveKnee (const Settings& s) noexcept
{
    double w = std::max (0.0, s.knee);
    if (s.mode == VARI) w = std::max (w, 9.0);   // variable-mu medido: umbral ~-27 dBFS, rodilla ~8-9 dB, ratio ~6.5
    return w;
}

// Interpolación logarítmica en una tabla (x creciente)
inline double logTable (double x, const double* xs, const double* ys, int n) noexcept
{
    if (x <= xs[0]) return ys[0];
    if (x >= xs[n - 1]) return ys[n - 1];
    for (int i = 1; i < n; ++i)
        if (x <= xs[i])
        {
            const double t = std::log (x / xs[i - 1]) / std::log (xs[i] / xs[i - 1]);
            return ys[i - 1] + t * (ys[i] - ys[i - 1]);
        }
    return ys[n - 1];
}

// Curva estática: reducción de ganancia en dB (>= 0) para un nivel de entrada x en dB
inline double gainReductionDb (double x, const Settings& s) noexcept
{
    if (s.mode == MU)
    {   // curva medida con el Threshold en MIN (maxima compresion) y Input Trim 0: reduccion (dB) segun el nivel de entrada; satura en ~19.5 dB
        static const double lx[] = { -90.0, -80.0, -70.0, -68.0, -66.0, -64.0, -62.0, -60.0, -58.0, -56.0, -54.0, -52.0, -50.0, -48.0, -46.0, -44.0, -42.0, -40.0, -38.0, -36.0, -34.0, -32.0, -30.0, -28.0, -26.0, -24.0, -22.0, -20.0, -18.0, -16.0, -14.0, -12.0, -10.0, -8.0, -6.0, -4.0, -2.0, 0.0 };
        static const double ly[] = { 0.00, 0.01, 0.05, 0.07, 0.09, 0.12, 0.17, 0.23, 0.31, 0.42, 0.57, 0.76, 1.00, 1.30, 1.68, 2.14, 2.72, 3.43, 4.26, 5.24, 6.26, 7.28, 8.29, 9.31, 10.32, 11.34, 12.66, 13.68, 14.69, 15.81, 16.81, 17.82, 18.84, 19.48, 19.48, 19.48, 19.48, 19.48 };
        const int n = (int) (sizeof (lx) / sizeof (lx[0]));
        const double v = x - s.thr;   // thr = desplazamiento del Threshold (0 en MIN, ~45 dB en MAX) menos Input Trim
        double gr;
        if (v <= lx[0]) gr = 0.0;
        else if (v >= lx[n - 1]) gr = ly[n - 1];
        else { int i = 1; while (v > lx[i]) ++i; gr = ly[i - 1] + (v - lx[i - 1]) / (lx[i] - lx[i - 1]) * (ly[i] - ly[i - 1]); }
        return std::clamp (gr, 0.0, std::min (19.5, std::max (0.0, s.range)));
    }
    if (s.mode == VARI)
    {   // curvas medidas con Input Gain a fondo (1 kHz, pasos de 2 dB; columnas Threshold 0/2.5/5/7.5/10, filas desde -48 dB); con menos Input Gain la curva se desplaza
        static const double tab[5][24] = {
            { 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00 },
            { 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.08, 0.56, 1.37, 2.41, 3.62, 4.95, 6.38, 7.87, 9.42, 11.01 },
            { 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.20, 0.79, 1.69, 2.80, 4.05, 5.43, 6.89, 8.41, 9.99, 11.61, 13.27, 14.94, 16.62 },
            { 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.04, 0.44, 1.20, 2.20, 3.39, 4.71, 6.13, 7.62, 9.18, 10.78, 12.43, 14.10, 15.79, 17.49, 19.21 },
            { 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.09, 0.57, 1.37, 2.42, 3.64, 4.98, 6.41, 7.92, 9.48, 11.10, 12.75, 14.43, 16.13, 17.85, 19.59, 21.33 } };
        const double q = std::clamp (s.vthr, 0.0, 10.0) / 2.5; const int k = std::min (3, (int) q); const double w = q - k;
        const double xe = x - s.vShift;
        auto col = [&] (int c) noexcept
        {
            if (xe <= -48.0) return 0.0;
            const double pos = (xe + 48.0) * 0.5; int i = (int) pos; if (i > 22) i = 22;
            const double f = pos - i; return tab[c][i] + f * (tab[c][i + 1] - tab[c][i]);   // pasa de -2 dB con la pendiente del último tramo
        };
        return std::clamp ((1.0 - w) * col (k) + w * col (k + 1), 0.0, std::max (0.0, s.range));
    }
    if (s.mode == DXX)
    {   // compresor VCA RMS de referencia medido (rodilla dura): pendiente efectiva por posicion del mando Compression (1.5/2/3/4/6/10/20/inf)
        static const double cx[] = { 1.5, 2.0, 3.0, 4.0, 6.0, 10.0, 20.0, 100.0 }, cy[] = { 1.55, 2.13, 2.99, 3.85, 5.8, 8.3, 12.5, 59.0 };
        const double Re = logTable (std::clamp (s.ratio, 1.5, 100.0), cx, cy, 8), over = x - s.thr;
        return std::clamp (over <= 0.0 ? 0.0 : over * (1.0 - 1.0 / Re), 0.0, std::max (0.0, s.range));
    }
    if (s.mode == DIG)
    {   // TIT DIGITAL: dos curvas medidas en el compresor de un channel strip, con la rodilla al minimo y al maximo (umbral -30; la curva depende de cuanto se pasa la senal del umbral), y el mando Knee
        // (0..31) las mezcla. Maximo ("inf"): la compresion empieza en el umbral y la pendiente pasa de 1 a 1/ratio de forma exponencial; la constante T depende de la ratio (error maximo 0.23 dB frente a
        // las 4 curvas medidas). Minimo: curva mas dura que la recta ideal, tabulada con ratio 2/4/10/1000 e interpolada en log(ratio). La mezcla usa una tabla medida en 5 posiciones del mando.
        const double over = x - s.thr;
        if (over <= 0.0) return 0.0;
        const double Rt = std::max (1.0, s.ratio), T = 7.176 + 14.812 * std::pow (Rt, -1.472);
        const double outMax = over / Rt + (1.0 - 1.0 / Rt) * T * (1.0 - std::exp (-over / T));
        const double grMax = over - outMax;
        const double t = std::clamp (s.knee / 31.0, 0.0, 1.0);
        if (t >= 0.9985) return std::clamp (grMax, 0.0, std::max (0.0, s.range));
        static const double kt[] = { 0.0, 1.0 / 6.0, 0.5, 5.0 / 6.0, 1.0 }, kw[] = { 0.0, 0.26, 0.62, 0.89, 1.0 };
        int j = 0; while (j < 3 && t > kt[j + 1]) ++j;
        const double w = kw[j] + (kw[j + 1] - kw[j]) * (t - kt[j]) / (kt[j + 1] - kt[j]);
        static const double rr[] = { 2.0, 4.0, 10.0, 1000.0 };
        static const double gm[4][16] = {
            { 0.0, 1.28, 2.74, 4.17, 5.57, 6.95, 8.30, 9.63, 10.93, 12.20, 13.46, 14.69, 15.90, 17.10, 18.27, 19.44 },
            { 0.0, 1.91, 4.07, 6.17, 8.21, 10.19, 12.11, 13.99, 15.82, 17.60, 19.35, 21.07, 22.75, 24.41, 26.05, 27.66 },
            { 0.0, 2.28, 4.86, 7.34, 9.74, 12.06, 14.31, 16.49, 18.61, 20.68, 22.71, 24.69, 26.65, 28.58, 30.49, 32.37 },
            { 0.0, 2.53, 5.37, 8.10, 10.73, 13.27, 15.72, 18.09, 20.40, 22.65, 24.86, 27.03, 29.16, 31.27, 33.36, 35.43 } };
        auto curve = [&] (int c) noexcept
        {   // reduccion a la rodilla minima para la ratio rr[c] con la senal "over" dB sobre el umbral (pasados 30 dB sigue con la pendiente del ultimo tramo)
            const double pos = over * 0.5; const int i = std::min (14, (int) pos); const double f = pos - i;
            return gm[c][i] + f * (gm[c][i + 1] - gm[c][i]);
        };
        double grMin;
        if (Rt <= rr[0])  grMin = curve (0) * (1.0 - 1.0 / Rt) / (1.0 - 1.0 / rr[0]);
        else
        {
            int c = 0; while (c < 2 && Rt > rr[c + 1]) ++c;
            const double u = std::clamp (std::log (Rt / rr[c]) / std::log (rr[c + 1] / rr[c]), 0.0, 1.0);
            grMin = curve (c) + u * (curve (c + 1) - curve (c));
        }
        return std::clamp (grMin + w * (grMax - grMin), 0.0, std::max (0.0, s.range));
    }
    if (s.mode == UP)
    {   // compresión ascendente limpia (digital): por debajo del umbral sube la señal hacia él (valor negativo = aumento de ganancia), por encima no toca nada;
        // la rodilla suaviza el paso y Range es el aumento máximo
        const double R = std::max (1.0, s.ratio), W = std::max (0.0, s.knee), under = s.thr - x;
        double boost;
        if (W < 0.01)                 boost = under <= 0.0 ? 0.0 : under * (1.0 - 1.0 / R);
        else if (2.0 * under < -W)    boost = 0.0;
        else if (2.0 * under <= W)    boost = (1.0 - 1.0 / R) * (under + 0.5 * W) * (under + 0.5 * W) / (2.0 * W);
        else                          boost = under * (1.0 - 1.0 / R);
        return -std::clamp (boost, 0.0, std::max (0.0, s.range));
    }
    if (s.mode == AP)
    {   // compresor de bus API medido (rodilla dura / media / suave, Type new / old): pendiente efectiva ~0.955 (new) o ~0.547 (old) de la ideal; la rodilla es una parabola
        const double m = s.apOld ? apOldSlope (s.ratio) : 0.955 * (1.0 - 1.0 / std::max (1.0, s.ratio)), W = s.apKnee == 2 ? 20.0 : (s.apKnee == 1 ? 10.0 : 0.0), over = x - s.thr;
        double gr;
        if (W < 0.01)                         gr = over <= 0.0 ? 0.0 : m * over;
        else if (2.0 * over < -W)             gr = 0.0;
        else if (2.0 * std::abs (over) <= W)  gr = m * (over + 0.5 * W) * (over + 0.5 * W) / (2.0 * W);
        else                                  gr = m * over;
        if (W > 0.01) gr += apKneeOffset (s.apKnee, s.ratio, s.apOld) * std::clamp ((over + 0.5 * W) / W, 0.0, 1.0);
        return std::clamp (gr, 0.0, std::max (0.0, s.range));
    }
    if (s.mode == SL)
    {   // compresor de canal de referencia (medido dB a dB con el Ratio en 1.8 / 3.7 / inf): la reducción depende solo de cuánto se pasa la señal del inicio de la reducción
        static const double ox[] = { 0.0, 1.0, 5.0, 9.0, 13.0, 17.0, 21.0, 25.0, 29.0, 31.0, 45.0, 60.0 };
        // reduccion (dB) segun cuanto se pasa la senal del inicio de la reduccion; medido con ratio 2 / 4 / 10 / inf (umbral -10; inicio ~-33 dBFS)
        static const double g2[]   = { 0.0, 0.0, 0.3, 0.9, 1.8, 2.9, 4.1, 5.5, 7.0, 7.8, 13.4, 19.4 };
        static const double g4[]   = { 0.0, 0.2, 1.3, 3.0, 4.9, 7.1, 9.5, 12.0, 14.5, 15.8, 25.0, 34.9 };
        static const double g10[]  = { 0.0, 0.7, 2.3, 4.5, 7.1, 9.8, 12.8, 16.1, 19.1, 20.8, 32.7, 45.5 };
        static const double gInf[] = { 0.0, 1.3, 3.8, 6.6, 10.1, 13.6, 17.4, 21.3, 25.2, 27.3, 41.9, 57.5 };
        const double over = x - s.thr;
        if (over <= 0.0) return 0.0;
        auto tab = [&] (const double* g) noexcept
        {
            if (over >= ox[11]) return g[11] + (over - ox[11]) * (g[11] - g[10]) / (ox[11] - ox[10]);
            int i = 1; while (over > ox[i]) ++i;
            return g[i - 1] + (over - ox[i - 1]) / (ox[i] - ox[i - 1]) * (g[i] - g[i - 1]);
        };
        const double r = std::clamp (s.slRatio, 1.5, 100.0);
        double gr;
        if (r <= 2.0)       gr = tab (g2) * (1.0 - 1.0 / r) / 0.5;   // por debajo de 2:1 la reduccion escala con la pendiente ideal
        else if (r <= 4.0)  { const double u = std::log (r / 2.0) / std::log (2.0);  gr = (1.0 - u) * tab (g2) + u * tab (g4); }
        else if (r <= 10.0) { const double u = std::log (r / 4.0) / std::log (2.5);  gr = (1.0 - u) * tab (g4) + u * tab (g10); }
        else                { const double u = std::log (r / 10.0) / std::log (10.0); gr = (1.0 - u) * tab (g10) + u * tab (gInf); }
        if (s.slFast)
        {   // con Fast Attack el original reduce algo mas incluso en regimen estable (medido con ratio 4, umbral -10: +0.45 / 1.04 / 1.48 / 1.88 / 2.04 dB a 3 / 9 / 15 / 21 / 27 dB sobre el inicio)
            static const double fx[] = { 0.0, 3.0, 9.0, 15.0, 21.0, 27.0, 60.0 }, fy[] = { 0.0, 0.45, 1.04, 1.48, 1.88, 2.04, 2.6 };
            int k = 1; while (k < 6 && over > fx[k]) ++k;
            const double extra = fy[k - 1] + (std::min (over, fx[6]) - fx[k - 1]) / (fx[k] - fx[k - 1]) * (fy[k] - fy[k - 1]);
            const double g4o = tab (g4);
            gr += extra * (g4o > 0.05 ? std::clamp (gr / g4o, 0.0, 1.5) : 1.0);
        }
        gr -= slShapeCorr (s.slThr, s.slRatio, x);
        return std::clamp (gr, 0.0, std::max (0.0, s.range));
    }
    double R = std::max (1.0, s.ratio);
    const double vcaU = (s.mode == VCA && s.ratio < 7.0) ? std::clamp (std::log (std::max (s.attackMs, 10.0) / 10.0) / std::log (3.0), 0.0, 1.0) : 0.0;   // boton 4 con ataque lento: la pendiente del original baja (medido con ataque 30 ms: ~2.56:1)
    if (s.mode == VCA) R = s.ratio < 3.0 ? 2.0 - 0.231 * vcaU : (s.ratio < 7.0 ? 3.06 + vcaU * (2.56 - 3.06) : 6.91);   // medido en el original de referencia: pendiente efectiva de los botones 2/4/10
    if (s.mode == FETB)
    {   // medido en FET B con rampa de 1 kHz: la pendiente efectiva de los botones 4/8/12/20 es ~5.7/10/15.4/31:1
        static const double bx[] = { 4.0, 8.0, 12.0, 20.0 }, by[] = { 5.7, 10.05, 15.4, 31.0 };
        R = logTable (std::clamp (s.ratio, 4.0, 20.0), bx, by, 4);
    }
    if (s.fetAll) R = (s.mode == FETB ? 16.4 : 24.8);   // medido: ALL ~23-25:1
    else if (s.mode == FET) R = std::pow (R, 1.1);    // FET medido: la pendiente efectiva de los botones 4/8/12/20 sube a ~5/10/15/27:1   // medido en el VCA bus: ratio 2/4/10 se comporta como ~1.8/3.3/7
    double thr = s.thr;
    if (s.mode == VCA)
        thr = (s.ratio < 3.0 ? -27.78 - 3.5 * vcaU : (s.ratio < 7.0 ? -24.0 + vcaU * (-26.6 + 24.0) : -21.4)) + 1.489 * std::clamp (s.thr, -15.0, 15.0);   // medido: umbral efectivo = base del boton de ratio + 1.489 dB por unidad del mando (-15..+15)
    if (s.mode == VCA)
    {   // medido en el original de referencia: la reduccion estable crece al acortar el ataque (mando 0.3/1/3/10/30 ms: +1.5/+1.3/+0.9/0/-2.0 dB respecto a 10 ms)
        static const double ax[] = { 0.1, 0.3, 1.0, 3.0, 10.0, 30.0 }, ay[] = { 1.6, 1.53, 1.34, 0.89, 0.0, -2.03 };
        thr -= logTable (std::clamp (s.attackMs, 0.1, 30.0), ax, ay, 6) / (1.0 - 1.0 / R);
    }
    if (s.mode == FET || s.mode == FETB)
    {   // FET medido (FET y FET B): al subir el boton de ratio (4/8/12/20) el umbral efectivo sube ~0/2.9/3.8/5.3 dB
        static const double rx[] = { 4.0, 8.0, 12.0, 20.0 }, ry[] = { 0.0, 2.9, 3.8, 5.3 };
        static const double bry[] = { -2.39, 0.47, 1.06, 2.70 };   // FET B: umbral efectivo segun el boton de ratio (con las pendientes de arriba); 12 y 20 bajados 3 dB tras medir la salida real en tiempo real (Input 10, Output 31.1)
        thr += s.fetAll ? (s.mode == FETB ? -4.33 : 1.14) : logTable (std::max (1.0, s.ratio), rx, s.mode == FETB ? bry : ry, 4);   // ALL: umbral mas bajo que el 20 (medido)
    }
    const double W = effectiveKnee (s), over = x - thr;
    double out;
    if (W < 0.01)                         out = over <= 0.0 ? x : thr + over / R;
    else if (2.0 * over < -W)             out = x;
    else if (2.0 * std::abs (over) <= W)  out = x + (1.0 / R - 1.0) * (over + 0.5 * W) * (over + 0.5 * W) / (2.0 * W);
    else                                  out = thr + over / R;
    double gr = x - out;
    if (s.mode == VCA && s.ratio < 3.0 && vcaU > 0.0)
    {   // medido en el original de referencia (2:1, ataque 30 ms, release 1.2 s, umbrales +9/0/-5/-12): al bajar el umbral el original comprime cada vez mas
        // (pendiente efectiva ~1.75 -> 2.7:1 y rodilla ~14 -> 37 dB); umbral efectivo, pendiente y rodilla en funcion del mando (cuadraticas ajustadas)
        const double k = std::clamp (s.thr, -15.0, 15.0);
        const double t2 = -29.552 + k * (1.2327 + k * 0.006749), r2 = std::max (1.05, 1.9283 + k * (-0.03956 + k * 0.0022056)), w2 = std::max (0.5, 17.585 + k * (-0.89878 + k * 0.059785));
        const double o2 = x - t2;
        double g2;
        if (2.0 * o2 < -w2)                     g2 = 0.0;
        else if (2.0 * std::abs (o2) <= w2)     g2 = (1.0 - 1.0 / r2) * (o2 + 0.5 * w2) * (o2 + 0.5 * w2) / (2.0 * w2);
        else                                    g2 = o2 * (1.0 - 1.0 / r2);
        gr = (1.0 - vcaU) * gr + vcaU * g2;   // con ataque rapido (<=10 ms) queda el modelo anterior; con 30 ms, el nuevo
    }
    return std::clamp (gr, 0.0, std::max (0.0, s.range));
}

// TUBE TIT: el detector del original no es plano en frecuencia (medido con tonos de 100 Hz a 18 kHz y con musica): comprime mas con graves (~+2 a +4 dB de reduccion a 100 Hz) y algo menos en agudos
struct OptoSide { double lfDb, lfHz, hfDb, hfHz; };
inline OptoSide optoSide() noexcept { return { 6.691, 203.4, -3.443, 16315.0 }; }
// VCA TIT: el detector del original de referencia comprime ~1.3 / 2.0 / 2.3 dB mas a 5 / 10 / 15 kHz que a 1 kHz (medido con tonos de 100 Hz a 18 kHz); aprox. un realce de agudos de +2.6 dB desde ~5.4 kHz
// la cantidad de realce depende del boton de ratio y del ataque (medido con ratio 4 / ataque 10 y 30 ms y con ratio 10 / ataque 10 ms: +2.0 / +2.8 / +1.1 dB)
inline OptoSide vcaSide (const Settings& s) noexcept
{
    const double u = std::clamp (std::log (std::max (s.attackMs, 10.0) / 10.0) / std::log (3.0), 0.0, 1.0);
    if (s.ratio < 3.0) return { -1.67, 200.0, 2.62, 4873.0 };   // boton 2: algo menos de graves y mas de agudos (medido con ataque 10 y 30 ms)
    return { 0.0, 200.0, s.ratio < 7.0 ? 1.96 + 0.8 * u : 1.10, 4873.0 };   // filtro bilineal (ver PluginProcessor)
}
// DXX TIT: el detector del compresor de referencia comprime menos los agudos (medido: -0.3 / -0.8 / -1.4 / -1.7 dB de nivel de deteccion a 5 / 10 / 15 / 18 kHz respecto a 1 kHz)
inline OptoSide dxxSide() noexcept { return { 0.0, 200.0, -1.897, 10237.0 }; }   // filtro bilineal

// Detector de potencia: tiempos de subida y bajada (ms) y corrección para que un seno a fondo de escala lea 0 dB
struct DetectorTimes { double atkMs, relMs, offsetDb; };
inline DetectorTimes detectorFor (int mode) noexcept
{
    switch (mode)
    {
        case VCA:  return { 1.0, 1.0,  3.01 };
        case FET:  return { 0.02, 3.0,  0.0 };
        case FETB: return { 0.02, 3.0,  0.0 };
        case OPTO: return { 0.894, 0.512, 3.01 };   // ajustado con musica (batería), tonos de 100 Hz a 18 kHz, rafagas y escalones del original
        case VARI: return { 1.0, 20.0, 0.39 };   // medido: la reducción no depende de la frecuencia (31 Hz..12 kHz); detector de pico con subida de 1 ms y bajada de 20 ms
        case MU:   return { 1.0, 1.0,  3.01 };
        case DXX:  return { 35.0, 35.0, 3.01 };   // compresor VCA RMS de referencia: detector RMS verdadero (~35 ms en potencia); el ataque dependiente del salto y el release de ~125 dB/s salen de aqui
        case AP:
        case SL:   return { 1.0, 1.0,  3.01 };    // detector rapido; los tiempos los da la balistica
        default:   return { 0.05, 5.0,  0.0 };
    }
}

// Potencia del detector con pico entre muestras (interpolacion cubica a medio camino): a 8 o 12 kHz el pico no cae en una muestra y
// el detector de muestras lee hasta 1.3 dB de menos o de mas segun la fase. Se usa en FAIR, cuya reduccion es plana en frecuencia.
struct PeakEst
{
    double x1 = 0.0, x2 = 0.0, x3 = 0.0;
    void reset() noexcept { x1 = x2 = x3 = 0.0; }
    inline double power (double x) noexcept
    {
        const double m = (-x3 + 9.0 * x2 + 9.0 * x1 - x) * 0.0625;
        x3 = x2; x2 = x1; x1 = x;
        return std::max (x * x, m * m);
    }
};

struct Ballistics
{
    double e = 0.0, ef = 0.0, es = 0.0, mem = 0.0, p1 = 0.0, p2 = 0.0, p3 = 0.0, p4 = 0.0;
    int hold = 0;
    void reset() noexcept { e = ef = es = mem = p1 = p2 = p3 = p4 = 0.0; hold = 0; }
};

struct Coefs
{
    bool dual = false, mu = false;
    double muRate = 7.0;   // TIT MU: velocidad de recuperacion en dB por segundo (rampa lineal)
    double aA = 0.0, aAs = 0.0, aR = 0.0;
    int holdSamples = 0;
    double aRf = 0.0, tauSlowBase = 1.0, k0 = 1.0, k1 = 0.0, wFast = 0.5, memCoef = 0.0, fs = 44100.0;
    bool vm = false;                         // variable-mu con memoria (Time Constant 5 y 6): la parte lenta de la reducción se carga mientras se comprime
    double smax = 0.7, chg = 0.0, tsMin = 4.0, tsMax = 4.0;
    bool vatk = false;                       // variable-mu: ataque de dos constantes (parte rapida + cola), medido
    double kAtk = 0.0;   // variable-mu: con poca reduccion el ataque es mas lento (constante = kAtk / reduccion en dB, en ms)
    double wA1 = 0.5, aA1 = 0.0, aA2 = 0.0, wA3 = 0.0, aA3 = 0.0;   // wA3: cola lenta del ataque (solo TC5 y TC6)
};

inline Coefs makeCoefs (const Settings& s, double fs) noexcept
{
    Coefs c;
    c.fs = fs;
    const bool fet = (s.mode == FET || s.mode == FETB);
    double atkMs = std::max (fet ? 0.02 : 0.01, s.attackMs);
    if (s.mode == VCA)
    {   // medido en el VCA bus (mando 0.1/0.3/1/3/10/30 ms): la reducción llega al 63 % en ~0.5/1/2/4/8/21 ms (original de referencia)
        static const double kx[] = { 0.1, 0.3, 1.0, 3.0, 10.0, 30.0 }, ky[] = { 0.3, 0.5, 1.25, 3.1, 8.5, 20.0 };
        atkMs = logTable (atkMs, kx, ky, 6);
    }
    if (s.mode == AP)
    {   // API-2500 medido (umbral -15, ratio 4): mando 0.03/0.1/0.3/1/3/10/30 ms -> constante 1.4/2/4/10/22/30/55 ms
        static const double ax[] = { 0.03, 0.1, 0.3, 1.0, 3.0, 10.0, 30.0 }, ay[] = { 1.3, 1.6, 4.0, 10.0, 17.0, 30.0, 55.0 };   // el valor de 3 ms se ajusto con un salto a -6 dBFS (antes 22)
        atkMs = logTable (std::clamp (s.attackMs, 0.03, 30.0), ax, ay, 7);
        if (s.apOld) atkMs *= (s.apRatio <= 2.0 ? 0.75 : (s.apRatio >= 4.0 ? 0.45 : 0.45 + 0.30 * std::log (4.0 / s.apRatio) / std::log (2.0)));   // Type old: el ataque llega a su valor final ~2 veces mas deprisa (medido con ataque 0.1 y 3 ms)
    }
    if (fet)
    {   // FET medido (Rev E): del mando mas rapido al mas lento la reduccion llega al 63 % en ~0.15 ms .. ~3 ms
        const double u = std::clamp ((atkMs - 0.02) / 0.78, 0.0, 1.0);
        const double extra = std::max (0.0, atkMs - 0.8);
        // FET TIT: FET (0.15 .. 3 ms); FET TIT B: algo mas lento (0.4 .. 4.5 ms)
        atkMs = (s.mode == FETB ? 0.4 + 4.1 * u : 0.15 + 4.0 * u) + extra;   // por encima de 0.8 ms (fuera del rango del original) sigue sumando
    }
    if (s.mode == VARI) atkMs = std::max (0.01, s.attackMs);   // ataque del variable-mu (fijo en constrain)
    c.aA = std::exp (-1.0 / (atkMs * 0.001 * fs));
    c.aAs = c.aA;
    if (s.mode == VARI)
    {   // ataque medido (Time Constant 1 y 6 casi iguales): parte rapida + cola
        c.vatk = true; c.aA = 0.0; c.aAs = 0.0;   // los valores por Time Constant se fijan mas abajo
    }
    // medido en un compresor de bus tipo VCA bus: la constante de liberación es ~0.42 x el valor del mando (exponencial única)
    double relMs = std::max (1.0, s.releaseMs);
    if (s.mode == VCA)
    {   // original de referencia: mando 0.1/0.3/0.6/1.2 s -> constante 43/66/145/314 ms (exponencial única)
        static const double rx[] = { 100.0, 300.0, 600.0, 1200.0 }, ry[] = { 43.0, 66.5, 145.0, 314.0 };
        relMs = (relMs >= 1200.0) ? relMs * (314.0 / 1200.0) : logTable (relMs, rx, ry, 4);
    }
    double apTauF = 0.0, apTauS = 0.0;
    if (s.mode == AP)
    {   // API-2500 medido (ataque 3 ms, umbral -15): la liberacion de la reduccion son dos exponenciales: 25 % rapida (~40 ms) + cola lenta.
        // cola lenta con el mando 0.05/0.1/0.2/0.5/1/3 s -> 18/38/80/380/700/3800 ms (rodilla dura, tipo new; independiente del ratio)
        static const double rx[] = { 50.0, 100.0, 200.0, 500.0, 1000.0, 3000.0 }, ry[] = { 18.0, 38.0, 80.0, 380.0, 700.0, 3800.0 };
        const double rk = std::clamp (relMs, 50.0, 3000.0);
        double ts = logTable (rk, rx, ry, 6);
        const double u = std::clamp (std::log (rk / 100.0) / std::log (5.0), 0.0, 1.0);   // 0 con el mando 0.1 s (una sola exponencial), 1 con 0.5 s o mas
        const double kf = s.apKnee == 2 ? 0.52 : (s.apKnee == 1 ? 0.71 : 1.0);            // rodilla media / suave: cola mas corta (medido con 0.5 s)
        ts *= std::pow (kf, u);
        if (s.apOld)
        {   // tipo old: cola mas corta, mas aun con ratios altos (medido con 0.5 s: ratio 2/4/10 -> x0.83/0.64/0.57; con 0.1 s x0.79)
            static const double qx[] = { 2.0, 4.0, 10.0 }, qy[] = { 0.83, 0.64, 0.57 };
            const double m5 = logTable (std::clamp (s.apRatio, 2.0, 10.0), qx, qy, 3);
            ts *= std::pow (m5, u) * std::pow (0.79, 1.0 - u);
        }
        apTauS = ts * 0.001; apTauF = std::min (ts, s.apOld ? 30.0 : 40.0) * 0.001;
        relMs = ts;
    }
    if (s.mode == SL)
    {   // medido: release 0.18 s -> ~32 ms, 0.36 s -> ~40 ms, 1.91 s -> ~0.9 s (constante de la exponencial)
        static const double rx[] = { 100.0, 180.0, 360.0, 1000.0, 1910.0, 4000.0 }, ry[] = { 28.0, 32.0, 40.0, 300.0, 880.0, 2000.0 };
        // sin Fast Attack (medido con ratio 4: mando 0.1 / 0.4 / 1.2 / 4 s -> 80 / 113 / ~330 / ~2000 ms de constante)
        static const double ux[] = { 100.0, 400.0, 1200.0, 4000.0 }, uy[] = { 80.0, 113.0, 330.0, 2000.0 };
        relMs = s.slFast ? logTable (std::clamp (relMs, 100.0, 4000.0), rx, ry, 6) : logTable (std::clamp (relMs, 100.0, 4000.0), ux, uy, 4);
    }
    c.aR = std::exp (-1.0 / (std::max (1.0, relMs) * 0.001 * fs));
    if (s.mode == AP)
    {
        c.dual = true; c.wFast = 0.25; c.aRf = std::exp (-1.0 / (apTauF * fs));
        c.tauSlowBase = apTauS; c.k0 = 1.0; c.k1 = 0.0;
    }
    c.holdSamples = (int) std::lround (std::max (0.0, s.holdMs) * 0.001 * fs);
    c.memCoef = 1.0 / (8.0 * fs);

    if (s.autoRel && (s.mode == VCA || s.mode == Clean || s.mode == DIG))
    {   // VCA bus en Auto (medido): arranque rápido pequeño (~11 % en 50 ms) y cola lenta de ~2 s
        c.dual = true; c.wFast = 0.1;
        c.aRf = std::exp (-1.0 / (0.05 * fs));
        c.tauSlowBase = 2.8; c.k0 = 1.0; c.k1 = 0.0;
    }
    else if (s.mode == OPTO)
    {   // célula óptica del original, ajustada con la reduccion medida sobre musica (bateria, Compress y Limit), rafagas y escalones de tonos (Peak Reduction 0/25/50/75/100):
        // dos ramas: una con ataque rapido y release de ~0.8 s, otra con ataque ~25 ms y release inmediato; con musica la reduccion casi no se mueve entre golpes (0.6 dB como el original)
        c.dual = true; c.wFast = 0.408;
        c.aAs = std::exp (-1.0 / (0.0247 * fs));
        c.aRf = std::exp (-1.0 / (0.805 * fs));
        c.tauSlowBase = 0.001; c.k0 = 1.0; c.k1 = 0.0;
    }
    else if (s.mode == FETB)
    {   // FET B medido: el mando lento da una exponencial de ~1.05 s (meseta inicial ~50 ms), el medio ~0.9 s,
        // el rapido ~0.27 s y el mas rapido de dos etapas (~0.13 s y cola de ~0.3 s)
        static const double rx[] = { 50.0, 120.0, 800.0, 1100.0 }, ry[] = { 0.30, 0.27, 0.90, 1.05 };
        const double rel = std::clamp (s.releaseMs, 50.0, 1100.0);
        c.dual = true;
        c.wFast = rel < 120.0 ? 0.7 * (120.0 - rel) / 70.0 : 0.0;
        c.aRf = std::exp (-1.0 / (0.13 * fs));
        c.tauSlowBase = logTable (rel, rx, ry, 4); c.k0 = 1.0; c.k1 = 0.0;
    }
    else if (fet)
    {   // FET medido: liberacion con parte rapida (~0.1 s, hasta el 75 % con el mando rapido) y cola de ~0.9-1.25 s
        const double u = std::log (std::clamp (s.releaseMs, 50.0, 1100.0) / 50.0) / std::log (1100.0 / 50.0);   // 0 rapido, 1 lento
        c.dual = true; c.wFast = 0.67 * (1.0 - u);   // ajustado a las rafagas medidas con el mando rapido: ~67 % con 0.05 s y cola de ~0.7 s
        c.aRf = std::exp (-1.0 / ((0.05 + 0.05 * u) * fs));
        c.tauSlowBase = 0.7 + 0.55 * u; c.k0 = 1.0; c.k1 = 0.0;
    }
    if (fet)
    {   // FET y FET B medidos con rafagas de 1 kHz (-24 y -6 dBFS) con Attack y Release a tope en los dos extremos, para cada boton de ratio (4/8/12/20) y para ALL:
        //   ataque ms (hasta el 63 %, mando 7 / mando 1), peso de la parte rapida del release, constante rapida s, constante lenta s (release rapido / lento)
        //   con 20 y ALL el ataque y el release son mas rapidos que con 4/8/12; con ALL el release es muy corto
        struct T { double atk, wf, tf, ts; };
        static const T tb[2][5][2] =
{ { { { 0.320, 0.79, 0.0695, 1.134 }, { 1.788, 0.11, 0.0416, 2.090 } },
        { { 0.273, 0.83, 0.0697, 1.114 }, { 1.743, 0.11, 0.0436, 2.055 } },
        { { 0.249, 0.86, 0.0676, 1.380 }, { 0.815, 0.13, 0.0500, 1.842 } },
        { { 0.209, 0.83, 0.0425, 0.820 }, { 0.524, 0.25, 0.0103, 1.951 } },
        { { 0.203, 1.00, 0.0220, 0.697 }, { 3.983, 0.00, 0.2779, 0.077 } } },
      { { { 0.362, 0.77, 0.1269, 0.527 }, { 1.639, 0.00, 0.1688, 1.751 } },
        { { 0.363, 0.79, 0.1074, 0.585 }, { 1.291, 0.02, 0.0721, 1.552 } },
        { { 0.288, 0.87, 0.1106, 0.585 }, { 0.845, 0.00, 0.1367, 1.292 } },
        { { 0.260, 0.86, 0.0887, 0.560 }, { 0.850, 0.05, 0.0892, 1.154 } },
        { { 0.030, 1.00, 0.0462, 0.787 }, { 1.108, 0.00, 0.1870, 0.679 } } } };
        const int pi = s.mode == FETB ? 1 : 0;
        const int ci = s.fetAll ? 4 : (s.ratio < 6.0 ? 0 : (s.ratio < 10.0 ? 1 : (s.ratio < 15.0 ? 2 : 3)));
        const T& f = tb[pi][ci][0]; const T& l = tb[pi][ci][1];
        const double ua = std::clamp ((s.attackMs - 0.02) / 0.78, 0.0, 1.0);
        const double ur = std::log (std::clamp (s.releaseMs, 50.0, 1100.0) / 50.0) / std::log (1100.0 / 50.0);
        auto lg = [] (double a, double b, double u) { return std::exp ((1.0 - u) * std::log (a) + u * std::log (b)); };
        const double atk = lg (f.atk, l.atk, ua);
        c.aA = std::exp (-1.0 / (atk * 0.001 * fs)); c.aAs = c.aA;
        c.dual = true; c.wFast = f.wf + (l.wf - f.wf) * ur;
        c.aRf = std::exp (-1.0 / (lg (f.tf, l.tf, ur) * fs));
        c.tauSlowBase = lg (f.ts, l.ts, ur); c.k0 = 1.0; c.k1 = 0.0;
    }
    else if (s.mode == VARI)
    {   // variable-mu medido (G y B): Time Constant 1..4 = exponencial unica de 0.10/0.30/0.87/1.70 s sin memoria;
        // 5 y 6: parte rapida (0.30 / 0.14 s) + parte lenta (3.97 s / 6..9 s) cuyo peso crece con el tiempo comprimiendo (se carga con 1.0 / 1.5 s hasta el 67 / 75 %)
        const double rel = std::max (1.0, s.releaseMs);
        const int tc = rel <= 150.0 ? 1 : rel <= 500.0 ? 2 : rel <= 950.0 ? 3 : rel <= 1300.0 ? 4 : rel <= 2000.0 ? 5 : 6;
        {   // ataque medido (TC1: 75 % a 0.3 ms + cola 3.5 ms; TC6: 90 % a 0.1 ms + cola 5 ms); entre medias se interpola
            const double u = (tc - 1) / 5.0;
            c.wA1 = 0.75 + 0.15 * u;
            c.aA1 = std::exp (-1.0 / ((0.3 - 0.2 * u) * 1.0e-3 * fs));
            c.aA2 = std::exp (-1.0 / ((3.5 + 1.5 * u) * 1.0e-3 * fs));
            // cola lenta medida en rafagas de 0.2 y 2 s: en TC5 y TC6 la reduccion tarda ~2 s en llegar del todo (1.7 % y 3.3 % del total)
            c.wA3 = tc == 5 ? 0.0165 : tc == 6 ? 0.033 : 0.0;
            c.aA3 = std::exp (-1.0 / (2.0 * fs));
            // medido con pasos de poca reduccion (3-5 dB): una sola exponencial de ~16 / GR ms en TC6, ~39 / GR en TC5 y ~84 / GR en TC4 (a ~17 dB se mantiene el ataque rapido anterior)
            c.kAtk = tc <= 4 ? 84.0 : (tc == 5 ? 39.0 : 16.0);
        }
        if (tc <= 4)
        {
            static const double tau[] = { 0.10, 0.30, 0.76, 1.70 };
            c.aR = std::exp (-1.0 / (tau[tc - 1] * fs));
        }
        else
        {
            c.vm = true;
            c.aRf = std::exp (-1.0 / ((tc == 5 ? 0.30 : 0.14) * fs));
            c.smax = tc == 5 ? 0.674 : 0.745;
            c.chg = 1.0 - std::exp (-1.0 / ((tc == 5 ? 1.0 : 1.5) * fs));
            c.tsMin = tc == 5 ? 3.97 : 6.0; c.tsMax = tc == 5 ? 3.97 : 9.0;
        }
    }
    if (s.mode == DXX)
    {   // compresor VCA RMS de referencia medido: la reduccion sigue al detector RMS (35 ms) sin balistica propia; el ataque (61/31/21/15/10 ms para 2/6/9/12/16 dB) y el release (~125 dB/s) salen del detector
        c.mu = true; c.wFast = 1.0;
        c.aA = std::exp (-1.0 / (0.0001 * fs)); c.aAs = c.aA;
        c.muRate = 1.0e5; c.holdSamples = 0;
        return c;
    }
    if (s.mode == MU)
    {   // TIT MU medido (tono -6 dBFS tras -60 dBFS, sin contaminar):
        // Attack: 5 posiciones medidas. Pos. 1-2: casi inmediatas (<1 ms); pos. 3-5: parte rapida (1-2 ms) + cola de ~46 ms (63 % a los ~25-30 ms)
        // Recovery: 5 posiciones, rampa lineal de 31 / 15.4 / 7.3 / 3.65 / 1.8 dB/s con una pequena espera inicial (30/45/15/100/400 ms)
        static const double wf[]   = { 1.0, 0.78, 0.36, 0.41, 0.37 },
                            tauF[] = { 0.4, 0.3,  1.7,  1.5,  1.2 },
                            tauS[] = { 1.0, 1.75, 46.6, 46.8, 45.3 };
        static const double rate[] = { 31.0, 15.4, 7.3, 3.65, 1.8 }, holdMs[] = { 30.0, 45.0, 15.0, 100.0, 400.0 };
        const int a = (int) std::clamp (std::round (s.muAtt), 0.0, 4.0), r = (int) std::clamp (std::round (s.muRec), 0.0, 4.0);
        c.mu = true; c.wFast = wf[a];
        c.aA = std::exp (-1.0 / (tauF[a] * 0.001 * fs));
        c.aAs = std::exp (-1.0 / (tauS[a] * 0.001 * fs));
        c.muRate = rate[r];
        c.holdSamples = (int) std::lround (holdMs[r] * 0.001 * fs);
    }
    return c;
}

// Un paso de balística sobre la reducción objetivo g (dB). Devuelve la reducción suavizada (dB).
inline double step (Ballistics& b, double g, const Coefs& c) noexcept
{
    if (c.vatk)
    {   // el ataque sube con dos exponenciales (la bajada es inmediata: el release lo da el resto de la balistica)
        b.p1 = g > b.p1 ? c.aA1 * b.p1 + (1.0 - c.aA1) * g : g;
        b.p2 = g > b.p2 ? c.aA2 * b.p2 + (1.0 - c.aA2) * g : g;
        const double gt = g;
        g = c.wA1 * b.p1 + (1.0 - c.wA1) * b.p2;
        if (c.wA3 > 0.0)
        {
            b.p3 = g > b.p3 ? c.aA3 * b.p3 + (1.0 - c.aA3) * g : g;
            g = (1.0 - c.wA3) * g + c.wA3 * b.p3;
        }
        if (c.kAtk > 0.0 && gt < 8.0)
        {   // poca reduccion: ataque mas lento (una exponencial); se funde con el ataque rapido entre 4 y 8 dB
            const double a = std::exp (-1.0 / (std::clamp (c.kAtk / std::max (gt, 0.3), 0.5, 60.0) * 0.001 * c.fs));
            b.p4 = gt > b.p4 ? a * b.p4 + (1.0 - a) * gt : gt;
            const double w = std::clamp ((8.0 - gt) * 0.25, 0.0, 1.0);
            g = (1.0 - w) * g + w * b.p4;
        }
        else b.p4 = gt;
    }
    if (c.vm)
    {
        if (std::abs (b.ef + b.es - b.e) > 0.05) { b.ef = b.e; b.es = 0.0; }   // cambio de modo o de posicion: toda la reduccion actual pasa a la parte rapida
        double tot = b.ef + b.es;
        if (g > tot) b.ef += (1.0 - c.aA) * (g - tot);                       // el ataque entra como parte rapida
        tot = b.ef + b.es;
        const double mv = (c.smax * tot - b.es) * c.chg;                      // la parte lenta se carga mientras se comprime
        if (mv > 0.0) { const double m = std::min (mv, b.ef); b.es += m; b.ef -= m; }
        if (g < tot)
        {
            const double share = tot > 1.0e-9 ? b.es / tot : 0.0;
            const double tauS = c.tsMin + (c.tsMax - c.tsMin) * std::clamp (share / c.smax, 0.0, 1.0);
            const double aRs = 1.0 - 1.0 / (tauS * c.fs);
            if (b.es > c.smax * g) b.es = aRs * b.es + (1.0 - aRs) * c.smax * g;
            const double gt = std::max (0.0, g - b.es);
            if (b.ef > gt) b.ef = c.aRf * b.ef + (1.0 - c.aRf) * gt;
        }
        b.e = b.ef + b.es;
        return b.e;
    }
    if (c.mu)
    {
        const double dn = c.muRate / c.fs;
        if (g >= b.e - 1.0e-6) b.hold = c.holdSamples;
        const bool waiting = (g < b.e - 1.0e-6) && b.hold > 0;
        if (waiting) --b.hold;
        if (g > b.ef) b.ef = c.aA * b.ef + (1.0 - c.aA) * g; else if (! waiting) b.ef = std::max (g, b.ef - dn);
        if (g > b.es) b.es = c.aAs * b.es + (1.0 - c.aAs) * g; else if (! waiting) b.es = std::max (g, b.es - dn);
        b.e = c.wFast * b.ef + (1.0 - c.wFast) * b.es;
        return b.e;
    }
    if (! c.dual)
    {
        if (g > b.e)            { b.e = c.aA * b.e + (1.0 - c.aA) * g; b.hold = c.holdSamples; }
        else if (b.hold > 0)    --b.hold;
        else                    b.e = c.aR * b.e + (1.0 - c.aR) * g;
        return b.e;
    }
    const double tauS = c.tauSlowBase * (c.k0 + c.k1 * b.mem);
    const double aRs = 1.0 - 1.0 / (std::max (1.0e-3, tauS) * c.fs);
    if (g > b.ef) b.ef = c.aA * b.ef + (1.0 - c.aA) * g; else b.ef = c.aRf * b.ef + (1.0 - c.aRf) * g;
    if (g > b.es) b.es = c.aAs * b.es + (1.0 - c.aAs) * g; else b.es = aRs   * b.es + (1.0 - aRs)   * g;
    b.e = c.wFast * b.ef + (1.0 - c.wFast) * b.es;
    b.mem += (std::clamp (b.e / 10.0, 0.0, 1.0) - b.mem) * c.memCoef;
    return b.e;
}
} // namespace titc
