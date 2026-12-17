#pragma once
// Dinámica espectral ("SP") de TIT Q: reduce SOLO las frecuencias de la zona de la banda que sobresalen por encima de su entorno.
// STFT de 2048 puntos (Hann, solape del 75 %), una sola pasada para todas las bandas con SP. Latencia fija = kN muestras.
// Sin dependencias de JUCE (se puede probar fuera del plugin).
#include <algorithm>
#include <atomic>
#include <array>
#include <cmath>
#include <complex>
#include <vector>

namespace titq
{
struct SpBand
{
    bool   active = false;
    int    shape = 0;            // 0 = campana, 1 = por debajo de freq (low shelf / low cut), 2 = por encima de freq (high shelf / high cut)
    double freq = 1000.0, q = 1.0;
    double lo = 20.0, hi = 21000.0;                 // rango en Hz dentro del que puede actuar
    double thrDb = 0.0;          // umbral absoluto en dB (en dB); 0 = automático (relativo al entorno espectral)
    double depthDb = -6.0, ratio = 4.0, kneeDb = 6.0, attMs = 20.0, relMs = 200.0, density = 0.5;
    bool   autoThr = false;      // boton A del umbral: umbral automatico relativo al entorno espectral
    bool   autoRel = false;      // boton A del release: release automatico segun cuanto dura la reduccion
    bool   tilt = true;          // inclinacion espectral de 3 dB/oct sobre la señal que dispara (los agudos disparan algo mas)
    bool   expand = false;       // false = comprime (actua por encima del umbral), true = expande (actua por debajo)
    bool   useExt = false;       // el detector escucha la entrada de sidechain externa
    bool   scFree = false;       // sidechain libre: el disparo es el nivel de una banda (scFreq, scQ), no el de cada bin
    double scFreq = 1000.0, scQ = 1.0;
    // zona copiada de la curva real de la banda (BOOBTEC: realce en los graves Y hueco en los medios, no es un shelf simple): peso 0..1 en 96 puntos
    // repartidos en escala logaritmica de 20 Hz a 20 kHz; cwBlend (0..1) mezcla esa forma con la zona normal
    static constexpr int kCw = 96;
    bool   curveW = false;
    double cwBlend = 0.0;
    float  cw[kCw] = {};
};

class SpectralEngine
{
public:
    static constexpr int kN = 2048, kHop = 512, kBins = kN / 2 + 1, kMaxBands = 32;   // = kNumBands (se comprueba en PluginProcessor.cpp)
    static constexpr int latency() { return kN; }

    // reduccion total actual (dB; <= 0 al reducir) a una frecuencia, interpolada entre bins: la interfaz la dibuja sobre la curva rosa en vivo
    float publishedLevel (int bi) const noexcept { return pubLevel[(size_t) bi].load (std::memory_order_relaxed) - 200.f; }   // para el medidor del mando THR
    float publishedDb (double f) const noexcept
    {
        const double pos = std::clamp (f * (double) kN / std::max (1.0, fs), 0.0, (double) kBins - 1.001);
        const int k = (int) pos; const float fr = (float) (pos - (double) k);
        return pubDb[(size_t) k].load (std::memory_order_relaxed) * (1.f - fr) + pubDb[(size_t) k + 1].load (std::memory_order_relaxed) * fr;
    }

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (int i = 0; i < kN; ++i) win[(size_t) i] = 0.5f - 0.5f * (float) std::cos (2.0 * 3.14159265358979323846 * i / kN);
        buildFft();
        reset();
    }
    void reset()
    {
        for (int c = 0; c < 2; ++c)
        {
            inRing[(size_t) c].assign (kN, 0.f);
            acc[(size_t) c].assign (kN, 0.f);
            extRing.assign (kN, 0.f);
            autoRef.fill (-60.f);
            out[(size_t) c].assign (kN + kHop * 2, 0.f);   // cola de salida
        }
        wp = 0; sinceFrame = 0; outRead = 0; outFill = kHop;   // la cola arranca con kHop ceros: con los fotogramas que empiezan en kHop la latencia total es kN
        for (auto& s : smooth) s.assign (kBins, 0.f);
        sustain.fill (0.0);
        for (auto& v : pubDb) v.store (0.f, std::memory_order_relaxed);
    }

    // procesa en el sitio; numCh = 1 o 2; los detectores usan la suma de ambos canales (la reducción es igual en los dos: no mueve la imagen)
    // ext = entrada de sidechain externa (puede ser nullptr); ext[0] y ext[1] pueden apuntar al mismo canal
    void process (float* const* ch, int numCh, int n, const std::array<SpBand, kMaxBands>& bands, const float* const* ext = nullptr)
    {
        cfg = &bands; haveExt = ext != nullptr;
        for (int i = 0; i < n; ++i)
        {
            for (int c = 0; c < numCh; ++c) inRing[(size_t) c][(size_t) wp] = ch[c][i];
            if (haveExt) extRing[(size_t) wp] = 0.5f * (ext[0][i] + ext[1][i]);
            wp = (wp + 1) % kN;
            if (++sinceFrame >= kHop) { sinceFrame = 0; frame (numCh); }
            for (int c = 0; c < numCh; ++c)
            {
                const float y = out[(size_t) c][(size_t) outRead];
                ch[c][i] = y;
            }
            outRead = (outRead + 1) % (int) out[0].size();
            --outFill;
        }
    }

private:
    using Cx = std::complex<float>;
    double fs = 48000.0;
    std::array<float, kN> win {};
    std::array<std::vector<float>, 2> inRing, acc, out;
    std::vector<float> extRing;
    bool haveExt = false;
    std::array<float, kMaxBands> autoRef {};
    std::array<std::atomic<float>, kMaxBands> pubLevel {};   // nivel (dB, +200) que ve cada banda: el maximo en su zona; 0 = sin dato
    std::array<std::atomic<float>, kBins> pubDb {};   // reduccion total del ultimo fotograma (para dibujarla)
    int wp = 0, sinceFrame = 0, outRead = 0, outFill = 0;
    std::array<std::vector<float>, kMaxBands> smooth;   // reducción (dB, <= 0) suavizada en el tiempo, por banda y por bin
    std::array<double, kMaxBands> sustain {};   // reduccion sostenida por banda (0..1) para el release automatico
    const std::array<SpBand, kMaxBands>* cfg = nullptr;

    // ---- FFT compleja radix-2 (kN puntos) ----
    std::array<Cx, kN / 2> tw {};
    std::array<int, kN> rev {};
    void buildFft()
    {
        for (int i = 0; i < kN / 2; ++i) tw[(size_t) i] = std::polar (1.f, (float) (-2.0 * 3.14159265358979323846 * i / kN));
        int bits = 0; while ((1 << bits) < kN) ++bits;
        for (int i = 0; i < kN; ++i) { int r = 0; for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b); rev[(size_t) i] = r; }
    }
    void fft (std::array<Cx, kN>& a, bool inverse) const
    {
        for (int i = 0; i < kN; ++i) if (rev[(size_t) i] > i) std::swap (a[(size_t) i], a[(size_t) rev[(size_t) i]]);
        for (int len = 2; len <= kN; len <<= 1)
        {
            const int half = len / 2, step = kN / len;
            for (int i = 0; i < kN; i += len)
                for (int j = 0; j < half; ++j)
                {
                    Cx w = tw[(size_t) (j * step)]; if (inverse) w = std::conj (w);
                    const Cx u = a[(size_t) (i + j)], v = a[(size_t) (i + j + half)] * w;
                    a[(size_t) (i + j)] = u + v; a[(size_t) (i + j + half)] = u - v;
                }
        }
        if (inverse) for (auto& v : a) v /= (float) kN;
    }

public:
    // peso (0..1) de la zona de una banda en una frecuencia (la interfaz lo usa para dibujar la sombra)
    static double zoneWeight (const SpBand& b, double f)
    {
        if ((b.lo > 20.0 && f < b.lo) || (b.hi < 20000.0 && f > b.hi)) return 0.0;   // 20..20000 = sin limite (el borde no recorta el shelf)
        const double oct = std::log2 (std::max (f, 1.0) / std::max (b.freq, 1.0));

        double w;
        if (b.shape == 1 || b.shape == 2)   // shelf: escalon suave centrado en la frecuencia (como la curva real del shelf, mitad de efecto en la esquina)
            w = 1.0 / (1.0 + std::exp ((b.shape == 1 ? 2.75 : -2.75) * oct));
        else
        {
            // campana: misma forma que la respuesta de una campana de esa Q (lorentziana en u = Q (f/f0 - f0/f)); mitad de efecto en los bordes de la Q
            const double r = std::max (f, 1.0) / std::max (b.freq, 1.0), u = std::max (0.1, b.q) * (r - 1.0 / r);
            w = 1.0 / (1.0 + u * u);
        }
        if (b.curveW)
        {
            const double pos = std::clamp (std::log2 (std::max (f, 20.0) / 20.0) / std::log2 (1000.0), 0.0, 1.0) * (double) (SpBand::kCw - 1);
            const int i0 = std::min ((int) pos, SpBand::kCw - 2); const double fr = pos - (double) i0;
            const double shape = (double) b.cw[i0] * (1.0 - fr) + (double) b.cw[i0 + 1] * fr;
            w = b.cwBlend * shape + (1.0 - b.cwBlend) * w;
        }
        // bordes del rango con 1/3 de octava de transición
        double edge = 1.0;
        const double eo = 1.0 / 3.0;
        const double dl = std::log2 (f / std::max (b.lo, 1.0)), dh = std::log2 (std::max (b.hi, 1.0) / f);
        if (dl < eo && b.lo > 20.0) edge = std::min (edge, dl / eo);
        if (dh < eo && b.hi < 20000.0) edge = std::min (edge, dh / eo);
        return w * std::clamp (edge, 0.0, 1.0);
    }

private:
    void frame (int numCh)
    {
        std::array<std::array<Cx, kN>, 2> X;
        for (int c = 0; c < numCh; ++c)
            for (int i = 0; i < kN; ++i)
                X[(size_t) c][(size_t) i] = Cx (inRing[(size_t) c][(size_t) ((wp + i) % kN)] * win[(size_t) i], 0.f);
        for (int c = 0; c < numCh; ++c) fft (X[(size_t) c], false);

        bool any = false, anyExt = false;
        for (auto& bd : *cfg) { any = any || bd.active; anyExt = anyExt || (bd.active && bd.useExt && haveExt); }

        std::array<float, kBins> gdb {};   // reducción total en dB por bin (<= 0)
        if (any)
        {
            // niveles en dBFS (un seno a plena escala da 0 dB en su bin) de la entrada y, si hace falta, de la entrada externa
            constexpr float norm = (float) kN / 4.f;
            std::array<float, kBins> L {}, Le {}, tiltDb {};
            std::array<double, kBins + 1> cum {}, cumE {};
            for (int k = 0; k < kBins; ++k)
            {
                float p = std::norm (X[0][(size_t) k]);
                if (numCh > 1) p = 0.5f * (p + std::norm (X[1][(size_t) k]));
                L[(size_t) k] = 20.f * std::log10 (std::sqrt (p) / norm + 1e-9f);
                if (k > 0) tiltDb[(size_t) k] = 3.f * (float) std::log2 ((double) k * fs / kN / 1000.0);
                cum[(size_t) k + 1] = cum[(size_t) k] + L[(size_t) k];
            }
            std::array<Cx, kN> E;
            if (anyExt)
            {
                for (int i = 0; i < kN; ++i) E[(size_t) i] = Cx (extRing[(size_t) ((wp + i) % kN)] * win[(size_t) i], 0.f);
                fft (E, false);
                for (int k = 0; k < kBins; ++k) { Le[(size_t) k] = 20.f * std::log10 (std::abs (E[(size_t) k]) / norm + 1e-9f); cumE[(size_t) k + 1] = cumE[(size_t) k] + Le[(size_t) k]; }
            }
            auto avgOf = [&] (const std::array<double, kBins + 1>& cs, int k, int w) { const int a = std::max (0, k - w), b = std::min (kBins - 1, k + w); return (float) ((cs[(size_t) b + 1] - cs[(size_t) a]) / (b - a + 1)); };

            const double hopSec = (double) kHop / fs;
            for (int bi = 0; bi < kMaxBands; ++bi)
            {
                const auto& b = (*cfg)[(size_t) bi];
                auto& sm = smooth[(size_t) bi];
                if (! b.active) { std::fill (sm.begin(), sm.end(), 0.f); pubLevel[(size_t) bi].store (0.f, std::memory_order_relaxed); continue; }
                const bool ext = b.useExt && haveExt;
                const auto& Ls = ext ? Le : L; const auto& cs = ext ? cumE : cum;
                const int m = (int) std::lround ((1.0 - std::clamp (b.density, 0.0, 1.0)) * 6.0);   // densidad baja = zonas anchas (nivel suavizado entre bins)
                const double ca = std::exp (-hopSec / std::max (0.001, b.attMs * 0.001));
                const double cr = std::exp (-hopSec / (b.autoRel ? 0.04 + 0.5 * sustain[(size_t) bi] : std::max (0.001, b.relMs * 0.001)));
                const bool autoThr = b.autoThr;
                const double slope = b.expand ? std::max (0.0, b.ratio - 1.0) : 1.0 - 1.0 / std::max (1.0, b.ratio), knee = std::max (0.0, b.kneeDb);

                // sidechain libre: un único nivel (dB) de la banda scFreq/scQ para todo el fotograma
                double scOver = 0.0; float lvMax = -200.f;   // lvMax: nivel mas alto de la zona de la banda (para el medidor del THR)
                if (b.scFree)
                {
                    const double bw = 2.0 * std::asinh (1.0 / (2.0 * std::max (0.1, b.scQ))) / std::log (2.0);
                    const int k0 = std::max (1, (int) std::floor (b.scFreq * std::pow (2.0, -bw * 0.5) * kN / fs)), k1 = std::min (kBins - 1, std::max (k0, (int) std::ceil (b.scFreq * std::pow (2.0, bw * 0.5) * kN / fs)));
                    double pw = 0.0;
                    for (int k = k0; k <= k1; ++k) pw += std::pow (10.0, (Ls[(size_t) k] + (b.tilt ? tiltDb[(size_t) k] : 0.f)) / 10.0);
                    const float lvl = (float) (10.0 * std::log10 (pw + 1e-12));
                    float& ref = autoRef[(size_t) bi];
                    const double cf = std::exp (-hopSec / 2.0);   // referencia lenta (2 s) para el modo automático
                    ref = (float) (cf * ref + (1.0 - cf) * lvl);
                    scOver = autoThr ? lvl - (ref + 3.0) : lvl - b.thrDb; lvMax = lvl;
                }
                std::array<double, kBins> tg {};
                for (int k = 1; k < kBins; ++k)
                {
                    const double f = (double) k * fs / kN;
                    const double w = zoneWeight (b, f);
                    double target = 0.0;
                    if (w > 1e-3)
                    {
                        double over;
                        if (b.scFree) over = scOver;
                        else
                        {
                            const float lv = Ls[(size_t) k];
                            if (w > 0.3) lvMax = std::max (lvMax, lv + (b.tilt ? tiltDb[(size_t) k] : 0.f));
                            over = autoThr ? lv - avgOf (cs, k, std::max (3, (int) std::lround (k * 0.14))) - 6.0 : lv + (b.tilt ? tiltDb[(size_t) k] : 0.f) - b.thrDb;
                        }
                        if (b.expand) over = -over;     // expandir: actua por debajo del umbral
                        double e;
                        if (knee > 0.0 && over > -knee * 0.5 && over < knee * 0.5) e = (over + knee * 0.5) * (over + knee * 0.5) / (2.0 * knee);
                        else e = std::max (0.0, over);
                        target = (b.depthDb < 0.0 ? -1.0 : 1.0) * std::min (std::abs (b.depthDb), e * slope) * w;   // depthDb < 0 recorta, > 0 realza
                    }
                    tg[(size_t) k] = target;
                }
                pubLevel[(size_t) bi].store (lvMax > -150.f ? lvMax + 200.f : 0.f, std::memory_order_relaxed);
                // densidad: baja = la reducción se extiende a los bins vecinos (zonas anchas); alta = solo el bin que supera el umbral
                if (m > 0 && ! b.expand)   // (al expandir no se extiende: la reducción caería sobre los bins fuertes)
                {
                    std::array<double, kBins> d = tg;
                    for (int k = 1; k < kBins; ++k)
                    {
                        const int wdt = std::max (m, (int) std::lround (k * 0.02 * m));
                        double mn = 0.0;
                        for (int j = std::max (1, k - wdt); j <= std::min (kBins - 1, k + wdt); ++j)
                        {   const double v = tg[(size_t) j] * (1.0 - 0.5 * std::abs (j - k) / (wdt + 1));
                            if (std::abs (v) > std::abs (mn)) mn = v; }
                        d[(size_t) k] = mn;
                    }
                    tg = d;
                }
                double peakRed = 0.0;
                for (int k = 1; k < kBins; ++k)
                {
                    const double cur = sm[(size_t) k];
                    const double c = std::abs (tg[(size_t) k]) > std::abs (cur) ? ca : cr;      // más efecto = ataque; menos = release
                    sm[(size_t) k] = (float) (c * cur + (1.0 - c) * tg[(size_t) k]);
                    gdb[(size_t) k] += sm[(size_t) k];
                    peakRed = std::max (peakRed, (double) std::abs (sm[(size_t) k]));
                }
                sustain[(size_t) bi] += (std::clamp (peakRed / std::max (0.5, (double) std::abs (b.depthDb)), 0.0, 1.0) - sustain[(size_t) bi]) * (1.0 - std::exp (-hopSec / 0.6));   // reduccion sostenida (para el release automatico)
            }
        }
        else
            for (int bi = 0; bi < kMaxBands; ++bi) std::fill (smooth[(size_t) bi].begin(), smooth[(size_t) bi].end(), 0.f);

        for (int k = 0; k < kBins; ++k) pubDb[(size_t) k].store (std::clamp (gdb[(size_t) k], -60.f, 30.f), std::memory_order_relaxed);
        for (int c = 0; c < numCh; ++c)
        {
            auto& x = X[(size_t) c];
            for (int k = 0; k < kBins; ++k)
            {
                const float g = std::pow (10.f, std::clamp (gdb[(size_t) k], -60.f, 30.f) / 20.f);
                x[(size_t) k] *= g;
                if (k > 0 && k < kN / 2) x[(size_t) (kN - k)] = std::conj (x[(size_t) k]);
            }
            fft (x, true);
            auto& a = acc[(size_t) c];
            for (int i = 0; i < kN; ++i) a[(size_t) i] += x[(size_t) i].real() * win[(size_t) i] * (1.f / 1.5f);   // Hann^2 a 75 % de solape suma 1.5
            // los primeros kHop muestras ya están completas: pasan a la cola de salida
            auto& o = out[(size_t) c];
            const int osz = (int) o.size();
            int wpos = (outRead + outFill) % osz;
            for (int i = 0; i < kHop; ++i) { o[(size_t) wpos] = a[(size_t) i]; wpos = (wpos + 1) % osz; }
            std::move (a.begin() + kHop, a.end(), a.begin());
            std::fill (a.end() - kHop, a.end(), 0.f);
        }
        outFill += kHop;
        if (numCh == 1) { /* el segundo canal no se usa */ }
    }
};
} // namespace titq
