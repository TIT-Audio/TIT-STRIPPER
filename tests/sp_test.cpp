// Prueba de la dinámica espectral (SP): identidad con latencia fija y reducción de un tono que sobresale (sin JUCE)
#include "../q/SpectralDyn.h"
#include <cstdio>
#include <cstdlib>
using namespace titq;
static int fails = 0;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf ("FALLO: "); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)
int main()
{
    const double fs = 48000.0; const int n = 48000 * 3;
    std::vector<float> L (n), R (n), l0, r0;
    srand (1);
    for (int i = 0; i < n; ++i)
    {
        const float noise = ((rand() / (float) RAND_MAX) - 0.5f) * 0.1f;
        const float tone = 0.2f * (float) std::sin (2.0 * 3.14159265 * 2000.0 * i / fs);
        L[(size_t) i] = noise + tone; R[(size_t) i] = noise * 0.8f + tone;
    }
    l0 = L; r0 = R;
    std::array<SpBand, SpectralEngine::kMaxBands> bands;
    // 1) sin bandas activas: copia exacta con latencia kN
    {
        SpectralEngine e; e.prepare (fs);
        auto a = L, b = R; float* p[2] = { a.data(), b.data() };
        for (int pos = 0; pos < n; pos += 300) { float* q[2] = { a.data() + pos, b.data() + pos }; e.process (q, 2, std::min (300, n - pos), bands); }
        double err = 0; for (int i = SpectralEngine::latency() + 100; i < n; ++i) err = std::max (err, (double) std::abs (a[(size_t) i] - l0[(size_t) (i - SpectralEngine::latency())]));
        std::printf ("identidad: error max %.2e\n", err);
        CHECK (err < 1e-4, "identidad con latencia %d", SpectralEngine::latency());
        (void) p;
    }
    // 2) banda activa alrededor de 2 kHz: el tono baja claramente, el ruido casi no
    {
        SpectralEngine e; e.prepare (fs);
        bands[0].active = true; bands[0].freq = 2000; bands[0].q = 0.7; bands[0].autoThr = true; bands[0].depthDb = -18; bands[0].ratio = 10; bands[0].attMs = 5; bands[0].relMs = 50;
        auto a = L, b = R;
        for (int pos = 0; pos < n; pos += 256) { float* q[2] = { a.data() + pos, b.data() + pos }; e.process (q, 2, std::min (256, n - pos), bands); }
        auto rms = [&] (const std::vector<float>& v, int i0, int i1) { double s = 0; for (int i = i0; i < i1; ++i) s += v[(size_t) i] * v[(size_t) i]; return std::sqrt (s / (i1 - i0)); };
        const double before = rms (l0, 100000, 140000), after = rms (a, 100000 + 2048, 140000 + 2048);
        std::printf ("rms antes %.4f despues %.4f (%.1f dB)\n", before, after, 20 * std::log10 (after / before));
        CHECK (after < before * 0.85, "el tono debe bajar");
        // fuera de la zona (200 Hz): sin tono ni cambio apreciable -> prueba con ruido sin tono
    }
    // 3) umbral absoluto: el tono (-14 dBFS) queda por encima de -30 dB: baja; con umbral -10 dB no toca nada
    for (double thr : { -30.0, -10.0 })
    {
        SpectralEngine e; e.prepare (fs);
        std::array<SpBand, SpectralEngine::kMaxBands> bb;
        bb[0].active = true; bb[0].freq = 2000; bb[0].q = 0.7; bb[0].thrDb = thr; bb[0].depthDb = -18; bb[0].ratio = 10; bb[0].attMs = 5; bb[0].relMs = 50;
        auto a = L, b = R;
        for (int pos = 0; pos < n; pos += 256) { float* q[2] = { a.data() + pos, b.data() + pos }; e.process (q, 2, std::min (256, n - pos), bb); }
        double s0 = 0, s1 = 0; for (int i = 100000; i < 140000; ++i) { s0 += l0[(size_t) i] * l0[(size_t) i]; s1 += a[(size_t) (i + 2048)] * a[(size_t) (i + 2048)]; }
        const double dB = 10 * std::log10 (s1 / s0);
        std::printf ("umbral %.0f dB: cambio %.1f dB\n", thr, dB);
        CHECK (thr < -20 ? dB < -3.0 : dB > -0.5, "umbral absoluto %.0f", thr);
    }
    // 4) expandir con umbral -30: los bins de ruido (muy por debajo) bajan; el tono (por encima) no
    {
        SpectralEngine e; e.prepare (fs);
        std::array<SpBand, SpectralEngine::kMaxBands> bb;
        bb[0].active = true; bb[0].expand = true; bb[0].freq = 8000; bb[0].q = 0.4; bb[0].thrDb = -40; bb[0].depthDb = -18; bb[0].ratio = 4; bb[0].attMs = 5; bb[0].relMs = 50;
        auto a = L, b = R;
        for (int pos = 0; pos < n; pos += 256) { float* q[2] = { a.data() + pos, b.data() + pos }; e.process (q, 2, std::min (256, n - pos), bb); }
        double s0 = 0, s1 = 0; for (int i = 100000; i < 140000; ++i) { s0 += l0[(size_t) i] * l0[(size_t) i]; s1 += a[(size_t) (i + 2048)] * a[(size_t) (i + 2048)]; }
        std::printf ("expandir: cambio %.1f dB (el tono de 2 kHz fuera de zona domina)\n", 10 * std::log10 (s1 / s0));
        CHECK (std::abs (10 * std::log10 (s1 / s0)) < 1.0, "expandir no debe tocar el tono");
    }
    // 5) sidechain libre en 2 kHz con umbral absoluto: el nivel de esa banda dispara la reduccion de la zona
    {
        SpectralEngine e; e.prepare (fs);
        std::array<SpBand, SpectralEngine::kMaxBands> bb;
        bb[0].active = true; bb[0].scFree = true; bb[0].scFreq = 2000; bb[0].scQ = 2; bb[0].freq = 2000; bb[0].q = 0.7; bb[0].thrDb = -30; bb[0].depthDb = -12; bb[0].ratio = 10; bb[0].attMs = 5; bb[0].relMs = 50;
        auto a = L, b = R;
        for (int pos = 0; pos < n; pos += 256) { float* q[2] = { a.data() + pos, b.data() + pos }; e.process (q, 2, std::min (256, n - pos), bb); }
        double s0 = 0, s1 = 0; for (int i = 100000; i < 140000; ++i) { s0 += l0[(size_t) i] * l0[(size_t) i]; s1 += a[(size_t) (i + 2048)] * a[(size_t) (i + 2048)]; }
        std::printf ("sidechain libre: cambio %.1f dB\n", 10 * std::log10 (s1 / s0));
        CHECK (10 * std::log10 (s1 / s0) < -3.0, "el sidechain libre debe disparar la reduccion");
    }
    // 6) rango positivo = realza: con umbral -30 el tono sube
    {
        SpectralEngine e; e.prepare (fs);
        std::array<SpBand, SpectralEngine::kMaxBands> bb;
        bb[0].active = true; bb[0].freq = 2000; bb[0].q = 0.7; bb[0].thrDb = -30; bb[0].depthDb = 9; bb[0].ratio = 10; bb[0].attMs = 5; bb[0].relMs = 50;
        auto a = L, b = R;
        for (int pos = 0; pos < n; pos += 256) { float* q[2] = { a.data() + pos, b.data() + pos }; e.process (q, 2, std::min (256, n - pos), bb); }
        double s0 = 0, s1 = 0; for (int i = 100000; i < 140000; ++i) { s0 += l0[(size_t) i] * l0[(size_t) i]; s1 += a[(size_t) (i + 2048)] * a[(size_t) (i + 2048)]; }
        std::printf ("realzar: cambio %.1f dB\n", 10 * std::log10 (s1 / s0));
        CHECK (10 * std::log10 (s1 / s0) > 3.0, "el rango positivo debe realzar");
    }
    // 7) densidad: baja = zona mas ancha -> mas reduccion total que con densidad alta (mismo tono + ruido)
    {
        double ch[2];
        for (int k = 0; k < 2; ++k)
        {
            SpectralEngine e; e.prepare (fs);
            std::array<SpBand, SpectralEngine::kMaxBands> bb;
            bb[0].active = true; bb[0].freq = 2000; bb[0].q = 0.7; bb[0].thrDb = -30; bb[0].depthDb = -18; bb[0].ratio = 10; bb[0].attMs = 5; bb[0].relMs = 50; bb[0].density = k == 0 ? 0.0 : 1.0;
            auto a = L, b = R;
            for (int pos = 0; pos < n; pos += 256) { float* q[2] = { a.data() + pos, b.data() + pos }; e.process (q, 2, std::min (256, n - pos), bb); }
            double s0 = 0, s1 = 0; for (int i = 100000; i < 140000; ++i) { s0 += l0[(size_t) i] * l0[(size_t) i]; s1 += a[(size_t) (i + 2048)] * a[(size_t) (i + 2048)]; }
            ch[k] = 10 * std::log10 (s1 / s0);
        }
        std::printf ("densidad 0: %.1f dB, densidad 100: %.1f dB\n", ch[0], ch[1]);
        CHECK (ch[0] <= ch[1] + 0.01, "densidad baja debe actuar sobre una zona mas ancha");
    }
    // 8) zona copiada de una curva con hueco en los medios (tipo BOOBTEC): el peso sigue el hueco, un shelf simple no llegaria
    {
        SpBand sb; sb.active = true; sb.shape = 1; sb.freq = 100.0; sb.curveW = true; sb.cwBlend = 1.0;
        for (int k = 0; k < SpBand::kCw; ++k) { const double f = 20.0 * std::pow (1000.0, k / 95.0); sb.cw[k] = (float) std::exp (-std::pow (std::log2 (f / 500.0), 2.0)); }
        SpBand sh = sb; sh.curveW = false;
        const double wc = SpectralEngine::zoneWeight (sb, 500.0), ws = SpectralEngine::zoneWeight (sh, 500.0), wf = SpectralEngine::zoneWeight (sb, 10000.0);
        std::printf ("zona de curva: 500 Hz %.2f (shelf %.2f), 10 kHz %.2f\n", wc, ws, wf);
        CHECK (wc > 0.95 && ws < 0.05 && wf < 0.01, "el peso del SP debe seguir la curva (hueco de medios)");
    }
    std::printf (fails ? "HAY FALLOS\n" : "Todas las pruebas de SP han pasado.\n");
    return fails ? 1 : 0;
}
