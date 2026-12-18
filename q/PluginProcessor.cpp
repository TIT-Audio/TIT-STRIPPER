#include "PluginProcessor.h"
#include <map>
static_assert (titq::kLpBands == titq::kNumBands, "kLpBands debe ser igual a kNumBands");
static_assert (titq::SpectralEngine::kMaxBands == titq::kNumBands, "kMaxBands debe ser igual a kNumBands");
#include "PluginEditor.h"

using namespace titq;

TitQProcessor::TitQProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "TITQ", createLayout())
{
    for (int b = 0; b < kNumBands; ++b)
    {
        auto get = [&] (const char* n) { return apvts.getRawParameterValue (pid (b, n)); };
        auto& p = ptrs[(size_t) b];
        p.used = get ("used"); p.on = get ("on");       p.type = get ("type");   p.freq = get ("freq");   p.gain = get ("gain");
        p.q = get ("q");         p.slope = get ("slope"); p.boost = get ("boost"); p.atten = get ("atten");
        p.solo = get ("solo");   p.dyn = get ("dyn");     p.dyndir = get ("dyndir"); p.range = get ("range");
        p.thr = get ("thr");     p.ratio = get ("ratio");
        p.attack = get ("attack"); p.release = get ("release"); p.knee = get ("knee");
        p.scsrc = get ("scsrc"); p.scfree = get ("scfree"); p.scfreq = get ("scfreq"); p.scq = get ("scq"); p.chmode = get ("chmode"); p.autorel = get ("autorel"); p.autothr = get ("autothr"); p.spautothr = get ("spautothr"); p.spautorel = get ("spautorel");
        p.sp = get ("sp"); p.spthr = get ("spthr"); p.spdepth = get ("spdepth"); p.spratio = get ("spratio"); p.spknee = get ("spknee");
        p.spatt = get ("spatt"); p.sprel = get ("sprel"); p.spdens = get ("spdens"); p.splo = get ("splo"); p.sphi = get ("sphi");
        p.spdir = get ("spdir"); p.spsrc = get ("spsrc"); p.spscfree = get ("spscfree"); p.spscfreq = get ("spscfreq"); p.spscq = get ("spscq"); p.sptilt = get ("sptilt");
    }
    for (auto& a : dynAmount) a.store (0.f);
    for (auto& a : dynLevelDb) a.store (-200.f);
    osParam  = apvts.getRawParameterValue ("os");
    outParam = apvts.getRawParameterValue ("out");
    agParam  = apvts.getRawParameterValue ("autogain");
    laParam  = apvts.getRawParameterValue ("lookahead");
    widthParam = apvts.getRawParameterValue ("width");
    if (settingInt ("autogain", 0) == 1) apvts.getParameter ("autogain")->setValue (1.f);   // Ajustes: autogain encendido al crear una instancia nueva
    phaseParam = apvts.getRawParameterValue ("phase");
    lpqParam   = apvts.getRawParameterValue ("lpq");

    // preset de clics marcado como Default (si algo falla, valores de fábrica)
    clickConfig = ClickConfig::loadDefault (clickPresetName);
}

BandSettings TitQProcessor::readBandSettings (int b) const
{
    const auto& p = ptrs[(size_t) b];
    BandSettings s;
    s.on = p.used->load() > 0.5f && p.on->load() > 0.5f;   // una banda no creada nunca procesa
    s.type = juce::jlimit (0, (int) NumBandTypes - 1, (int) std::lround (p.type->load()));
    s.freq = p.freq->load();  s.gain = p.gain->load();   s.q = p.q->load();
    s.slope = p.slope->load(); s.boost = p.boost->load(); s.atten = p.atten->load();
    return s;
}

bool TitQProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto& out = l.getMainOutputChannelSet();
    if (l.getMainInputChannelSet() != out) return false;
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()) return false;
    const auto& sc = l.getChannelSet (true, 1);
    return sc.isDisabled() || sc == juce::AudioChannelSet::stereo() || sc == juce::AudioChannelSet::mono();
}

void TitQProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;

    for (size_t i = 0; i < oversamplers.size(); ++i)
    {
        oversamplers[i] = std::make_unique<juce::dsp::Oversampling<float>> (
            2, i + 1, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        oversamplers[i]->initProcessing ((size_t) kChunk);
    }

    dryChunk.setSize (2, kChunk);
    spEngine.prepare (sampleRate); spActive = false;   // spActiveFlag NO se toca: al reiniciar el host por el cambio de latencia, hacerlo provocaba un bucle de reinicios
    soloFilter.reset();
    soloBp.reset(); soloEq.reset(); soloEqOk = false;
    soloF = soloQ = -1.0; soloKind = -1;
    lastOutGain = juce::Decibels::decibelsToGain (outParam->load());
    agPre = agPost = 0.0; agLast = 1.f;

    for (int i = 0; i < kNumBands; ++i)
    {
        auto& b = bands[(size_t) i];
        b.eq.reset(); b.detector.reset(); b.lastDyn = -1.0; b.detF = -1.0; b.amount = 0.f; b.ms = 0.0;
        b.fade = b.fadeStart = b.fadeEnd = readBandSettings (i).on ? 1.f : 0.f;   // sin fundido al cargar una sesión
        b.sFreq = -1.0; b.sType = -1;
    }
    linearActive = phaseParam->load() > 0.5f;
    setOversampling ((int) std::lround (osParam->load()), ! linearActive);

    // fase lineal: el motor reserva su memoria aquí; en modo Linear la latencia es la de su filtro
    lpEngine.prepare (sampleRate);
    for (auto& v : soloRing) v.assign ((size_t) lpLatency (3, sampleRate) + kSoloChunk + 8, 0.f);
    soloWrite = 0;
    if (linearActive) enterLinear (juce::jlimit (0, 3, (int) std::lround (lpqParam->load())));
    else tailSeconds.store (0.0);
}

void TitQProcessor::enterLinear (int quality)
{
    lpEngine.setQuality (quality);
    const int lat = lpEngine.latencySamples();
    setBaseLatency (lat);
    tailSeconds.store ((double) lat / std::max (1.0, currentSampleRate.load()));
}

void TitQProcessor::setOversampling (int idx, bool updateLatency)
{
    idx = juce::jlimit (0, 3, idx);
    currentOs = idx;
    osFactor = 1 << idx;

    if (idx > 0) oversamplers[(size_t) idx - 1]->reset();
    if (updateLatency)      // en fase lineal la latencia es la del filtro lineal: no se toca aquí (si no, cada prepareToPlay la cambiaría dos veces y el DAW se reinicia en bucle)
        setBaseLatency (idx > 0 ? juce::roundToInt (oversamplers[(size_t) idx - 1]->getLatencyInSamples()) : 0);

    for (auto& b : bands) { b.eq.reset(); b.lastDyn = -1.0; } // fuerza rediseño con la nueva frecuencia de muestreo
}

void TitQProcessor::updateBands (const float* intL, const float* intR, const float* extL, const float* extR, int n)
{
    const double fs = currentSampleRate.load();
    const double osFs = fs * osFactor;
    const double chunkSec = (double) n / fs;

    // señales de detección en mono: interna (la entrada) y externa (la única entrada de sidechain, si está conectada)
    float monoInt[kChunk], sideInt[kChunk], monoExt[kChunk];
    for (int i = 0; i < n; ++i) { monoInt[i] = 0.5f * (intL[i] + intR[i]); sideInt[i] = 0.5f * (intL[i] - intR[i]); }
    const bool haveExt = (extL != nullptr && extR != nullptr);
    if (haveExt)
        for (int i = 0; i < n; ++i) monoExt[i] = 0.5f * (extL[i] + extR[i]);

    for (int b = 0; b < kNumBands; ++b)
    {
        auto& rt = bands[(size_t) b];
        auto& p = ptrs[(size_t) b];
        const BandSettings s = readBandSettings (b);
        rt.chmode = juce::jlimit (0, 4, (int) std::lround (p.chmode->load()));

        // fundido de ~8 ms al crear / encender / apagar / borrar una banda (evita clics)
        rt.fadeStart = rt.fade;
        rt.fade = s.on ? (float) std::min (1.0, (double) rt.fade + chunkSec / 0.008)
                       : (float) std::max (0.0, (double) rt.fade - chunkSec / 0.008);
        rt.fadeEnd = rt.fade;

        const bool dynOn = s.on && p.dyn->load() > 0.5f && ! typeHasNoGain (s.type);
        const double rangeDb = (double) p.range->load();

        if (dynOn)
        {
            // ---- fuente "Band N": esta banda actúa cuando la banda N está actuando (su actividad dinámica es el detector) ----
            const int srcSel = (int) std::lround (p.scsrc->load());
            const int follow = srcSel - 1;                               // 1..kNumBands -> banda (follow-1)
            double target = 0.0;
            if (srcSel >= 2 && follow - 1 != b)
            {
                const auto& rtSrc = bands[(size_t) (follow - 1)];
                target = (double) rtSrc.amount;
                rt.ms = 0.0;
            }
            else
            {
                // ---- detector ----
                // frecuencia de escucha: la de la banda, o libre (desacoplada) si "Free SC" está activado
                double f, q;
                if (p.scfree->load() > 0.5f)
                {
                    f = juce::jlimit (20.0, 0.49 * fs, (double) p.scfreq->load());
                    q = juce::jlimit (0.1, 20.0, (double) p.scq->load());
                }
                else
                {
                    f = juce::jlimit (20.0, 0.49 * fs, (double) s.freq);
                    if (s.type == APTIT)
                        q = juce::jlimit (0.3, 10.0, apTitQ ((double) s.gain));
                    else
                        q = (s.type == Bell || s.type == SLTIT || s.type == TIT250 || s.type == Notch || s.type == BandPass || s.type == AllPass) ? juce::jlimit (0.3, 10.0, (double) s.q) : 0.7;
                }
                if (f != rt.detF || q != rt.detQ) { rt.detector.set (Biquad::bandpass (fs, f, q)); rt.detF = f; rt.detQ = q; }

                // fuente: Internal o External (si no hay entrada externa conectada, usa la interna)
                const bool useExt = haveExt && (int) std::lround (p.scsrc->load()) == 1;
                // la banda escucha la parte de la senal en la que actua (Mid, Side, L o R); el sidechain externo es siempre mono
                const float* internalSrc = rt.chmode == 2 ? sideInt : (rt.chmode == 3 ? intL : (rt.chmode == 4 ? intR : monoInt));
                const float* src = useExt ? monoExt : internalSrc;
                float tmp[kChunk];
                std::copy (src, src + n, tmp);
                rt.detector.process (tmp, n, 0);

                // RMS suavizado (ventana ~3 ciclos de la frecuencia de escucha, entre 5 y 50 ms)
                const double tau = juce::jlimit (0.005, 0.05, 3.0 / f);
                const double k = 1.0 - std::exp (-1.0 / (fs * tau));
                for (int i = 0; i < n; ++i) rt.ms += k * ((double) tmp[i] * tmp[i] - rt.ms);
                const double levelDb = 10.0 * std::log10 (rt.ms + 1.0e-12);
                dynLevelDb[(size_t) b].store ((float) levelDb, std::memory_order_relaxed);

                // ---- compresor / expansor con soft knee ----
                // Above: actúa cuando el nivel SUPERA el umbral (estándar).
                // Below: actúa cuando el nivel CAE POR DEBAJO del umbral (modo upward).
                // Con el signo de Range salen las cuatro combinaciones: compresión, expansión, compresión upward y expansión upward.
                const bool below = p.dyndir->load() > 0.5f;
                if (rt.autoAvg < -150.0) rt.autoAvg = levelDb;   // umbral automatico: sigue el nivel medio (~1,5 s) y actua 3 dB por encima de el
                else rt.autoAvg += (std::max (levelDb, -90.0) - rt.autoAvg) * (1.0 - std::exp (-chunkSec / 1.5));
                const double thr = p.autothr->load() > 0.5f ? rt.autoAvg + 3.0 : (double) p.thr->load(), ratio = std::max (1.0f, p.ratio->load()), knee = p.knee->load();
                const double over = below ? (thr - levelDb) : (levelDb - thr);
                double gr = 0.0;
                if (knee > 0.01 && 2.0 * std::abs (over) <= knee)
                {
                    const double x = over + knee * 0.5;
                    gr = (1.0 - 1.0 / ratio) * x * x / (2.0 * knee);
                }
                else if (over > 0.0)
                    gr = (1.0 - 1.0 / ratio) * over;

                // la banda llega a su Range completo cuando la reducción alcanza |Range| dB
                const double span = std::abs (rangeDb);
                target = span > 0.01 ? juce::jlimit (0.0, 1.0, gr / span) : 0.0;

            }

            const double aT = std::max (0.1, (double) p.attack->load()) * 0.001;
            const bool autoRel = p.autorel->load() > 0.5f;
            if (autoRel)
            {
                // release automatico igual que en TIT MB: dos etapas; rapido tras golpes cortos (80 ms + 15 ms) y lento (900 ms + 180 ms) cuando la accion se mantiene
                const double spanDb = std::abs (rangeDb);
                const double sus = (double) rt.slowAmt;
                const double r1 = 0.080 + (0.900 - 0.080) * sus, r2 = 0.015 + (0.180 - 0.015) * sus;
                const double c1 = target > (double) rt.g1 ? std::exp (-chunkSec / aT) : std::exp (-chunkSec / r1);
                rt.g1 = (float) (target + c1 * ((double) rt.g1 - target));
                if (rt.g1 >= rt.g2) rt.g2 = rt.g1;
                else rt.g2 = (float) ((double) rt.g1 + std::exp (-chunkSec / r2) * ((double) rt.g2 - (double) rt.g1));
                rt.amount = rt.g2;
                rt.slowAmt += (float) ((((double) rt.g2 * spanDb > 0.5) ? 1.0 - (double) rt.slowAmt : -(double) rt.slowAmt) * (1.0 - std::exp (-chunkSec / 0.4)));
            }
            else
            {
                const double coef = std::exp (-chunkSec / (target > rt.amount ? aT : std::max (1.0, (double) p.release->load()) * 0.001));
                rt.amount = (float) (coef * rt.amount + (1.0 - coef) * target);
                rt.g1 = rt.g2 = rt.amount;
                rt.slowAmt += (rt.amount - rt.slowAmt) * (float) (1.0 - std::exp (-chunkSec / 0.6));
            }
        }
        else
        {
            rt.amount = 0.f; rt.slowAmt = 0.f; rt.g1 = rt.g2 = 0.f;
            rt.ms = 0.0; dynLevelDb[(size_t) b].store (-200.f, std::memory_order_relaxed);
        }

        dynAmount[(size_t) b].store (rt.amount, std::memory_order_relaxed);

        // filtros de corte: la frecuencia (en escala logarítmica) y la pendiente se acercan al valor pedido en ~20 ms,
        // así mover el corte o cambiar el slope no produce clics
        BandSettings sm = s;
        if (s.type == LowCut || s.type == HighCut || isSltitCut (s.type))
        {
            if (rt.sType != s.type || rt.sFreq < 0.0)
            {
                rt.sFreq = (double) s.freq;
                rt.sSlope = (double) s.slope;
            }
            else
            {
                const double a = 1.0 - std::exp (-chunkSec / 0.02);
                rt.sFreq = std::exp (std::log (rt.sFreq) + a * (std::log ((double) s.freq) - std::log (rt.sFreq)));
                rt.sSlope += a * ((double) s.slope - rt.sSlope);
                if (std::abs (std::log (rt.sFreq / (double) s.freq)) < 1.0e-4) rt.sFreq = (double) s.freq;
                if (std::abs (rt.sSlope - (double) s.slope) < 0.01) rt.sSlope = (double) s.slope;
            }
            sm.freq = (float) rt.sFreq;
            sm.slope = (float) rt.sSlope;
        }
        else
            rt.sFreq = -1.0;
        rt.sType = s.type;

        BandSettings eff;
        const double scale = applyDynamics (sm, dynOn, rangeDb, (double) rt.amount, eff);
        rt.effNow = eff; rt.scaleNow = scale;
        if (! linearActive && (rt.lastDyn < 0.0 || eff != rt.last || scale != rt.lastDyn))
        {
            rt.eq.design (eff, osFs, scale, n * osFactor);   // rampa de coeficientes muestra a muestra durante el trozo
            rt.last = eff;
            rt.lastDyn = scale;
        }
    }
}

void TitQProcessor::processBands (juce::dsp::AudioBlock<float>& block)
{
    // Todas las bandas se encadenan en 64 bits (double) y solo se redondea a float al final del trozo: sin redondeos intermedios entre bandas
    const int n = (int) block.getNumSamples();
    const int numCh = (int) block.getNumChannels();
    double buf[2][kChunk * 8];
    double dry[kChunk * 8];                      // un trozo como maximo (32 muestras x oversampling x8)
    for (int ch = 0; ch < numCh; ++ch)
    {
        const float* src = block.getChannelPointer ((size_t) ch);
        for (int i = 0; i < n; ++i) buf[ch][i] = (double) src[i];
    }

    for (auto& b : bands)
    {
        if (b.fadeStart <= 0.f && b.fadeEnd <= 0.f)   // banda no creada / apagada del todo: no se procesa
        {
            b.eq.reset();
            continue;
        }

        const bool steady = (b.fadeStart >= 1.f && b.fadeEnd >= 1.f);

        // aplica el filtro de la banda a un trozo de senal (con fundido si la banda se esta encendiendo o apagando)
        auto run = [&] (double* data, int stateCh)
        {
            if (steady) { b.eq.process (data, n, stateCh); return; }
            std::copy (data, data + n, dry);
            b.eq.process (data, n, stateCh);
            for (int i = 0; i < n; ++i)
            {
                const double w = (double) b.fadeStart + ((double) b.fadeEnd - (double) b.fadeStart) * (double) (i + 1) / (double) n;
                data[i] = dry[i] + w * (data[i] - dry[i]);
            }
        };

        const int mode = numCh == 2 ? b.chmode : 0;
        if (mode == 0)                                   // Stereo: L y R
        {
            for (int ch = 0; ch < numCh; ++ch) run (buf[ch], ch);
        }
        else if (mode == 3 || mode == 4)                 // solo Left o solo Right
        {
            run (buf[mode - 3], mode - 3);
        }
        else                                             // Mid o Side: se codifica, se filtra una sola parte y se decodifica
        {
            double m[kChunk * 8], sd[kChunk * 8];
            for (int i = 0; i < n; ++i) { m[i] = 0.5 * (buf[0][i] + buf[1][i]); sd[i] = 0.5 * (buf[0][i] - buf[1][i]); }
            if (mode == 1) run (m, 0); else run (sd, 1);
            for (int i = 0; i < n; ++i) { buf[0][i] = m[i] + sd[i]; buf[1][i] = m[i] - sd[i]; }
        }
    }

    for (int ch = 0; ch < numCh; ++ch)
    {
        float* dst = block.getChannelPointer ((size_t) ch);
        for (int i = 0; i < n; ++i) dst[i] = (float) buf[ch][i];
    }
}

void TitQProcessor::setBaseLatency (int samples)
{
    baseLatency.store (samples);
    setLatencySamples (samples + laLatency.load() + (spActiveFlag.load() ? titq::SpectralEngine::latency() : 0));
}
void TitQProcessor::handleAsyncUpdate()
{
    setLatencySamples (baseLatency.load() + laLatency.load() + (spActiveFlag.load() ? titq::SpectralEngine::latency() : 0));
}

titq::SpBand TitQProcessor::readSpBand (int b) const
{
    const auto& p = ptrs[(size_t) b];
    SpBand s;
    const int type = juce::jlimit (0, (int) NumBandTypes - 1, (int) std::lround (p.type->load()));
    s.active = p.used->load() > 0.5f && p.on->load() > 0.5f && p.sp->load() > 0.5f && ! typeHasNoGain (type);
    s.shape = (type == LowShelf || type == SLTITLowShelf || type == APTITLowShelf || type == BOOBTEC) ? 1
            : (type == HighShelf || type == SLTITHighShelf || type == APTITHighShelf || type == TITSKY || type == BOOBTECHigh) ? 2 : 0;
    s.freq = p.freq->load(); s.q = (type == APTIT) ? apTitQ (p.gain->load()) : p.q->load();
    if (type == LowShelf || type == HighShelf || type == TiltShelf || type == TiltFlat || isSltitShelf (type) || isApShelf (type) || type == TITSKY || isBoobtec (type)) s.q = 0.5;
    s.lo = 20.0; s.hi = 20000.0;   // la zona del SP la marca solo la Q de la curva (los parametros splo/sphi ya no se usan)
    s.thrDb = p.spthr->load(); s.depthDb = p.spdepth->load(); s.ratio = p.spratio->load(); s.kneeDb = p.spknee->load();
    s.autoThr = p.spautothr->load() > 0.5f; s.autoRel = p.spautorel->load() > 0.5f;
    s.attMs = p.spatt->load(); s.relMs = p.sprel->load(); s.density = p.spdens->load() * 0.01;
    s.expand = p.spdir->load() > 0.5f; s.useExt = p.spsrc->load() > 0.5f; s.scFree = p.spscfree->load() > 0.5f;
    s.scFreq = p.spscfreq->load(); s.scQ = p.spscq->load(); s.tilt = p.sptilt->load() > 0.5f;
    return s;
}

void TitQProcessor::fillSpCurve (int b, titq::SpBand& sb)
{   // BOOBTEC no es un shelf: su curva tiene realce Y hueco. El SP copia la forma real (|curva| / pico), igual que la sombra que dibuja la interfaz
    sb.curveW = false;
    if (! sb.active) return;
    const auto s = readBandSettings (b);
    if (! isBoobtec (s.type)) return;
    auto& c = spCurve[(size_t) b];
    const bool dynOn = s.on && ptrs[(size_t) b].dyn->load() > 0.5f;
    const float range = ptrs[(size_t) b].range->load();
    if (! c.valid || c.set != s || c.dynOn != dynOn || c.range != range || c.fs != currentSampleRate)
    {
        BandSettings still; const double sc = applyDynamics (s, dynOn, (double) range, 0.0, still);
        EqBand eb; eb.design (still, currentSampleRate, sc);
        double m[titq::SpBand::kCw]; double pk = 0.0;
        for (int k = 0; k < titq::SpBand::kCw; ++k)
        {
            const double f = 20.0 * std::pow (1000.0, (double) k / (double) (titq::SpBand::kCw - 1));
            m[k] = std::abs (eb.magnitudeDb (f, currentSampleRate)); pk = std::max (pk, m[k]);
        }
        for (int k = 0; k < titq::SpBand::kCw; ++k) c.cw[k] = pk > 1.0e-6 ? (float) std::min (1.0, m[k] / pk) : 0.f;
        c.set = s; c.dynOn = dynOn; c.range = range; c.fs = currentSampleRate; c.peak = pk; c.valid = true;
    }
    if (c.peak <= 0.1) return;                       // ganancia casi nula: zona de la Q
    const double t = std::min (1.0, (c.peak - 0.1) / 0.9);
    sb.curveW = true; sb.cwBlend = t * t * (3.0 - 2.0 * t);
    std::copy (std::begin (c.cw), std::end (c.cw), std::begin (sb.cw));
}

void TitQProcessor::runSpectral (juce::AudioBuffer<float>& main, int numCh, int total, const juce::AudioBuffer<float>* ext)
{
    bool any = false;
    for (int b = 0; b < kNumBands; ++b)
    {
        spBands[(size_t) b] = readSpBand (b);
        fillSpCurve (b, spBands[(size_t) b]);
        any = any || spBands[(size_t) b].active;
    }
    if (any != spActive) { spActive = any; spEngine.reset(); }
    if (spActiveFlag.exchange (any) != any)
        triggerAsyncUpdate();      // la latencia cambia solo mientras alguna banda usa SP (y solo si el estado cambia de verdad)
    if (! spActive) return;
    float* ch[2] = { main.getWritePointer (0), numCh > 1 ? main.getWritePointer (1) : main.getWritePointer (0) };
    const float* ex[2] = { nullptr, nullptr };
    if (ext != nullptr && ext->getNumChannels() > 0) { ex[0] = ext->getReadPointer (0); ex[1] = ext->getNumChannels() > 1 ? ext->getReadPointer (1) : ex[0]; }
    spEngine.process (ch, std::min (numCh, 2), total, spBands, ex[0] != nullptr ? ex : nullptr);
}

void TitQProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    auto main = getBusBuffer (buffer, false, 0);
    const int numCh = std::min (main.getNumChannels(), 2);
    const int total = main.getNumSamples();
    if (numCh == 0 || total == 0) return;

    const int osIdx = juce::jlimit (0, 3, (int) std::lround (osParam->load()));
    const int lpq = juce::jlimit (0, 3, (int) std::lround (lpqParam->load()));
    if (phaseParam->load() > 0.5f)
    {
        if (! linearActive)
        {
            linearActive = true;
            lpEngine.reset();
            for (auto& v : soloRing) std::fill (v.begin(), v.end(), 0.f);
            enterLinear (lpq);
        }
        else if (lpq != lpEngine.getQuality())
            enterLinear (lpq);
    }
    else if (linearActive)
    {
        linearActive = false;
        tailSeconds.store (0.0);
        setOversampling (osIdx);                    // vuelve a los filtros normales (y a su latencia)
    }
    else if (osIdx != currentOs)
        setOversampling (osIdx);

    // sidechain externo: una sola entrada por instancia, compartida por todas las bandas que la elijan
    auto* scBus = getBus (true, 1);
    const bool extAvailable = scBus != nullptr && scBus->isEnabled();
    extScActive.store (extAvailable, std::memory_order_relaxed);
    juce::AudioBuffer<float> sc;
    if (extAvailable) sc = getBusBuffer (buffer, true, 1);

    // analizador: señal de entrada (pre)
    if (analyzerOn.load (std::memory_order_relaxed)) analyzerPre.push (main.getReadPointer (0), numCh > 1 ? main.getReadPointer (1) : main.getReadPointer (0), total);
    if (extAvailable && specScOn.load (std::memory_order_relaxed) && analyzerOn.load (std::memory_order_relaxed) && sc.getNumChannels() > 0)
        analyzerSc.push (sc.getReadPointer (0), sc.getNumChannels() > 1 ? sc.getReadPointer (1) : sc.getReadPointer (0), total);
    {   // lookahead: si cambia, se vacía el retardo y se avisa del cambio de latencia
        const int laNew = juce::jlimit (0, kLaRing - 16, juce::roundToInt (laParam->load() * 0.001 * currentSampleRate.load()));
        if (laNew != laCur)
        {   // el mando se mueve: se anota el valor nuevo, pero el retardo del audio NO cambia mientras se arrastra (cada cambio con musica sonando suena a flanger)
            laCur = laNew; laLatency.store (laNew);
            laQuiet = 0; laReportPending = true; laSettle = 0;
        }
        if (laApplied != laCur)
        {   // cuando el mando lleva un momento quieto, el audio pasa al retardo nuevo con UN solo fundido cruzado
            laSettle += total;
            if (laSettle >= (int) (0.15 * currentSampleRate.load()))
            {
                if (laApplied == 0 && laSet <= 0 && laFadePos >= kLaFade) for (auto& r : laRing) r.fill (0.f);   // solo al encender (el anillo no se escribia mientras estaba apagado)
                laApplied = laCur;
            }
        }
        if (laReportPending)
        {   // y el host solo se entera cuando el valor lleva ~0,4 s quieto (avisar en cada paso de la ruleta hace que reinicie el audio)
            laQuiet += total;
            if (laQuiet >= (int) (0.4 * currentSampleRate.load())) { laReportPending = false; triggerAsyncUpdate(); }
        }
    }
    {   // energía media de la entrada (para el autogain)
        double s = 0.0;
        for (int ch = 0; ch < numCh; ++ch) { const float* r = main.getReadPointer (ch); for (int i = 0; i < total; ++i) s += (double) r[i] * r[i]; }
        preBlockMs = total > 0 && numCh > 0 ? s / ((double) total * numCh) : 0.0;
    }

    // solo (la banda con índice menor que esté en solo)
    int soloBand = -1;
    for (int b = 0; b < kNumBands; ++b)
        if (ptrs[(size_t) b].solo->load() > 0.5f && ptrs[(size_t) b].used->load() > 0.5f && ptrs[(size_t) b].on->load() > 0.5f) { soloBand = b; break; }

    const double fs = currentSampleRate.load();
    const float newOutGain = juce::Decibels::decibelsToGain (outParam->load());

    // filtro de paso de banda del solo (frecuencia y Q de la banda en solo)
    auto prepareSolo = [&]
    {
        const auto s = readBandSettings (soloBand);
        const double f = juce::jlimit (20.0, 0.49 * fs, (double) s.freq);
        double q = 0.5;
        if (s.type == APTIT)
            q = juce::jlimit (0.3, 10.0, apTitQ ((double) s.gain));
        else if (s.type == Bell || s.type == SLTIT || s.type == TIT250 || s.type == Notch || s.type == BandPass || s.type == AllPass)
            q = juce::jlimit (0.025, 40.0, (double) s.q);   // el solo llega a la Q minima y maxima de la banda; las curvas con Q propia siguen la Q que se pone
        // en los cortes el solo escucha lo que se quita (Low Cut: por debajo de la frecuencia; High Cut: por encima), no una banda alrededor
        const int kind = (s.type == LowCut || s.type == SLTITLowCut) ? 1 : ((s.type == HighCut || s.type == SLTITHighCut) ? 2 : 0);
        if (kind != 0) q = 0.7071;
        // curvas con forma propia (shelves, tilt, BOOBTEC, TIT SKY...): el solo es lo que la banda anade a la señal (banda - original), con su propia forma
        const bool shaped = kind == 0 && (s.type == LowShelf || s.type == HighShelf || s.type == TiltShelf || s.type == TiltFlat || isBoobtec (s.type) || s.type == TITSKY
                                          || isSltitShelf (s.type) || isApShelf (s.type));
        if (shaped && (! soloEqOk || ! (soloEqSet == s) || soloEqFs != fs))
        {
            soloEq.design (s, fs, 1.0);
            double pk = 0.0;
            for (int k = 0; k < 160; ++k) pk = std::max (pk, std::abs (std::pow (10.0, soloEq.magnitudeDb (20.0 * std::pow (1000.0, k / 159.0), fs) / 20.0) - 1.0));
            soloEqScale = pk > 0.006 ? 1.0 / pk : 0.0;      // pico de la diferencia a 1 (como el paso banda); con ganancia casi nula no hay nada que escuchar
            soloEqSet = s; soloEqFs = fs; soloEqOk = true; soloKind = -1;
        }
        const int kindUse = (shaped && soloEqScale > 0.0) ? 3 : kind;
        if (kindUse == 3) { if (soloKind != 3) { soloEq.reset(); soloKind = 3; } }
        else if (f != soloF || q != soloQ || kindUse != soloKind)
        {
            if (kindUse == 0) soloBp.design (fs, f, shaped ? 1.0 : q);   // banda: paso banda con los lados casi verticales (solo suena lo que esta dentro de la banda)
            else              soloFilter.set (kindUse == 1 ? Biquad::lowpass (fs, f, q) : Biquad::highpass (fs, f, q));
            soloF = f; soloQ = q; soloKind = kindUse;
        }
    };

    // el solo respeta el canal de la banda: Stereo = L y R, Mid = solo el mid (en ambos lados), Side = solo el side, L / R = solo ese canal
    auto soloProc = [&] (float* x, int n, int ch)
    {
        if (soloKind == 0) soloBp.process (x, n, ch);
        else if (soloKind == 3)
        {   // lo que anade la banda: (banda(x) - x) normalizado
            float tmp[256]; const float sc = (float) soloEqScale;
            for (int o = 0; o < n; o += 256)
            {
                const int m = std::min (256, n - o);
                std::copy (x + o, x + o + m, tmp); soloEq.process (tmp, m, ch);
                for (int i = 0; i < m; ++i) x[o + i] = (tmp[i] - x[o + i]) * sc;
            }
        }
        else soloFilter.process (x, n, ch);
    };
    auto soloApplyRaw = [&] (float* L, float* R, int n)
    {
        const int mode = R != nullptr ? juce::jlimit (0, 4, (int) std::lround (ptrs[(size_t) soloBand].chmode->load())) : 0;
        if (mode == 0)      { soloProc (L, n, 0); if (R != nullptr) soloProc (R, n, 1); }
        else if (mode == 3) { soloProc (L, n, 0); std::fill (R, R + n, 0.f); }
        else if (mode == 4) { soloProc (R, n, 1); std::fill (L, L + n, 0.f); }
        else if (mode == 1) { for (int i = 0; i < n; ++i) L[i] = 0.5f * (L[i] + R[i]); soloProc (L, n, 0); std::copy (L, L + n, R); }
        else                { for (int i = 0; i < n; ++i) L[i] = 0.5f * (L[i] - R[i]); soloProc (L, n, 1); for (int i = 0; i < n; ++i) R[i] = -L[i]; }
    };
    // ganancia de escucha del solo (dB), con rampa dentro del bloque para evitar clics
    auto soloApply = [&] (float* L, float* R, int n)
    {
        soloApplyRaw (L, R, n);
        const float target = juce::Decibels::decibelsToGain (juce::jlimit (-30.f, 30.f, soloGainDb.load()));
        const float g0 = soloGainSm;
        if (g0 == 1.f && target == 1.f) return;
        for (int i = 0; i < n; ++i)
        {
            const float g = g0 + (target - g0) * (float) (i + 1) / (float) n;
            L[i] *= g; if (R != nullptr) R[i] *= g;
        }
        soloGainSm = target;
    };

    if (linearActive)
    {
        // 1) dinámica y detectores sobre la entrada, trozo a trozo (la señal aún no se ha tocado)
        for (int pos = 0; pos < total; pos += kChunk)
        {
            const int n = std::min (kChunk, total - pos);
            const float* extL = nullptr; const float* extR = nullptr;
            if (extAvailable && sc.getNumChannels() > 0)
            {
                extL = sc.getReadPointer (0) + pos;
                extR = (sc.getNumChannels() > 1 ? sc.getReadPointer (1) : sc.getReadPointer (0)) + pos;
            }
            updateBands (main.getReadPointer (0) + pos, (numCh > 1 ? main.getReadPointer (1) : main.getReadPointer (0)) + pos, extL, extR, n);
        }

        lookaheadDelay (main, numCh, 0, total);

        // 2) estado de las bandas -> filtro nuevo (se diseña en otro hilo y entra con un fundido)
        LpSnapshot snap;
        snap.mixed = phaseParam->load() > 1.5f;
        for (int b = 0; b < kNumBands; ++b)
        {
            const auto& rt = bands[(size_t) b];
            if (rt.fade <= 0.f) continue;
            auto& e = snap.band[(size_t) b];
            e.active = true; e.eff = rt.effNow; e.scale = rt.scaleNow; e.fade = rt.fade; e.chmode = numCh == 2 ? rt.chmode : 0;
        }
        lpEngine.update (snap, total, isNonRealtime());

        // 3) convolución (en trozos para el solo, que necesita la entrada retrasada)
        const int delay = lpEngine.latencySamples();
        const int ring = (int) soloRing[0].size();
        float* wl = main.getWritePointer (0);
        float* wr = numCh > 1 ? main.getWritePointer (1) : nullptr;
        if (soloBand >= 0) prepareSolo();

        for (int off = 0; off < total; off += kSoloChunk)
        {
            const int n = std::min (kSoloChunk, total - off);
            for (int i = 0; i < n; ++i)
            {
                const int w = (soloWrite + i) % ring;
                soloRing[0][(size_t) w] = wl[off + i];
                if (numCh > 1) soloRing[1][(size_t) w] = wr[off + i];
            }
            lpEngine.process (wl + off, wr != nullptr ? wr + off : nullptr, numCh, n);
            if (soloBand >= 0)
            {
                for (int ch = 0; ch < numCh; ++ch)
                {
                    float* d = main.getWritePointer (ch) + off;
                    for (int i = 0; i < n; ++i)
                        d[i] = soloRing[(size_t) ch][(size_t) (((soloWrite + i - delay) % ring + ring) % ring)];
                }
                soloApply (wl + off, wr != nullptr ? wr + off : nullptr, n);
            }
            soloWrite = (soloWrite + n) % ring;
        }

        main.applyGainRamp (0, total, lastOutGain, newOutGain);
        lastOutGain = newOutGain;
        runSpectral (main, numCh, total, extAvailable ? &sc : nullptr);
        applyWidth (main, numCh, total);
    applyAutoGain (main, numCh, total, newOutGain);
        if (analyzerOn.load (std::memory_order_relaxed)) analyzerPost.push (main.getReadPointer (0), numCh > 1 ? main.getReadPointer (1) : main.getReadPointer (0), total);
        return;
    }

    int pos = 0;
    while (pos < total)
    {
        const int n = std::min (kChunk, total - pos);

        const float* extL = nullptr; const float* extR = nullptr;
        if (extAvailable && sc.getNumChannels() > 0)
        {
            extL = sc.getReadPointer (0) + pos;
            extR = (sc.getNumChannels() > 1 ? sc.getReadPointer (1) : sc.getReadPointer (0)) + pos;
        }
        const float* intL = main.getReadPointer (0) + pos;
        const float* intR = (numCh > 1 ? main.getReadPointer (1) : main.getReadPointer (0)) + pos;

        updateBands (intL, intR, extL, extR, n);
        lookaheadDelay (main, numCh, pos, n);          // los detectores ya vieron la entrada sin retrasar

        if (soloBand >= 0)
            for (int ch = 0; ch < numCh; ++ch)
                dryChunk.copyFrom (ch, 0, main, ch, pos, n);

        juce::dsp::AudioBlock<float> block (main.getArrayOfWritePointers(), (size_t) numCh, (size_t) pos, (size_t) n);

        if (osIdx == 0)
            processBands (block);
        else
        {
            auto& os = *oversamplers[(size_t) osIdx - 1];
            auto up = os.processSamplesUp (block);
            processBands (up);
            os.processSamplesDown (block);
        }

        if (soloBand >= 0)
        {
            prepareSolo();
            for (int ch = 0; ch < numCh; ++ch)
                main.copyFrom (ch, pos, dryChunk, ch, 0, n);
            soloApply (main.getWritePointer (0) + pos, numCh > 1 ? main.getWritePointer (1) + pos : nullptr, n);
        }

        // ganancia de salida con rampa
        const float g0 = lastOutGain + (newOutGain - lastOutGain) * (float) pos / (float) total;
        const float g1 = lastOutGain + (newOutGain - lastOutGain) * (float) (pos + n) / (float) total;
        main.applyGainRamp (pos, n, g0, g1);

        pos += n;
    }
    lastOutGain = newOutGain;
    runSpectral (main, numCh, total, extAvailable ? &sc : nullptr);
    applyWidth (main, numCh, total);
    applyAutoGain (main, numCh, total, newOutGain);

    // analizador: señal de salida (post)
    if (analyzerOn.load (std::memory_order_relaxed)) analyzerPost.push (main.getReadPointer (0), numCh > 1 ? main.getReadPointer (1) : main.getReadPointer (0), total);
}

juce::AudioProcessorEditor* TitQProcessor::createEditor() { return new TitQEditor (*this); }

juce::File TitQProcessor::settingsFile()
{ return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("TIT Audio").getChildFile ("TITSTRIPPER_EQ.settings"); }

// El archivo de ajustes se lee UNA vez y se guarda en memoria (se vuelve a leer como mucho cada 0,5 s para recoger cambios de otras instancias).
// Antes cada consulta abria el archivo en disco: la interfaz lo hacia decenas de veces por segundo y por eso iba a trompicones.
namespace
{
    juce::CriticalSection settingsLock;
    juce::StringArray settingsLines;
    std::map<juce::String, juce::String> settingsMap;   // clave (en minusculas) -> valor, ya partido: la consulta es una busqueda, no un recorrido de texto
    juce::uint32 settingsLoadedAt = 0;
    juce::Time settingsStamp;
    bool settingsLoaded = false;

    void rebuildSettingsMap()
    {
        settingsMap.clear();
        for (auto& l : settingsLines)
            if (l.contains ("=")) settingsMap[l.upToFirstOccurrenceOf ("=", false, false).trim().toLowerCase()] = l.fromFirstOccurrenceOf ("=", false, false).trim();
    }
    void refreshSettings (bool force)
    {
        const auto now = juce::Time::getMillisecondCounter();
        if (! force && settingsLoaded && now - settingsLoadedAt < 500u) return;
        settingsLoadedAt = now;
        auto f = TitQProcessor::settingsFile();
        const auto stamp = f.existsAsFile() ? f.getLastModificationTime() : juce::Time();
        if (! force && settingsLoaded && stamp == settingsStamp) return;   // el archivo no ha cambiado: no se lee de disco
        settingsLines = f.existsAsFile() ? juce::StringArray::fromLines (f.loadFileAsString()) : juce::StringArray();
        settingsStamp = stamp; settingsLoaded = true;
        rebuildSettingsMap();
    }
}

juce::String TitQProcessor::settingStr (const juce::String& key, const juce::String& def)
{
    const juce::ScopedLock sl (settingsLock);
    refreshSettings (false);
    const auto it = settingsMap.find (key.trim().toLowerCase());
    return it != settingsMap.end() ? it->second : def;
}
void TitQProcessor::setSettingStr (const juce::String& key, const juce::String& v)
{
    const juce::ScopedLock sl (settingsLock);
    auto f = settingsFile(); f.getParentDirectory().createDirectory();
    refreshSettings (true);
    juce::StringArray out; bool done = false;
    for (auto& l : settingsLines)
    { if (l.upToFirstOccurrenceOf ("=", false, false).trim().equalsIgnoreCase (key)) { out.add (key + " = " + v); done = true; } else if (l.isNotEmpty()) out.add (l); }
    if (! done) out.add (key + " = " + v);
    f.replaceWithText (out.joinIntoString ("\n") + "\n");
    settingsLines = juce::StringArray::fromLines (out.joinIntoString ("\n")); settingsLoaded = true; settingsLoadedAt = juce::Time::getMillisecondCounter();
    settingsStamp = f.getLastModificationTime(); rebuildSettingsMap();
}

void TitQProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty ("titVersion", 2, nullptr);     // version del formato del estado (para que los presets antiguos sigan abriendo)
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void TitQProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

// ---------------------------------------------------------------- lookahead y anchura
void TitQProcessor::lookaheadDelay (juce::AudioBuffer<float>& main, int numCh, int start, int n)
{
    const int target = laApplied;
    if (target <= 0 && laSet <= 0 && laFadePos >= kLaFade) return;
    constexpr int mask = kLaRing - 1;
    int eFrom = laFrom, eSet = laSet, ePos = laFadePos;
    for (int ch = 0; ch < std::min (numCh, 2); ++ch)
    {
        float* d = main.getWritePointer (ch) + start;
        auto& r = laRing[(size_t) ch];
        int w = laWrite, from = laFrom, set = laSet, fp = laFadePos;
        for (int i = 0; i < n; ++i, ++w)
        {
            if (fp >= kLaFade && set != target) { from = set; set = target; fp = 0; }   // nuevo valor: fundido cruzado desde el retardo anterior
            r[(size_t) (w & mask)] = d[i];
            const float b = r[(size_t) ((w - set) & mask)];
            if (fp >= kLaFade) d[i] = b;
            else { const float a = r[(size_t) ((w - from) & mask)]; d[i] = a + (b - a) * ((float) fp / (float) kLaFade); ++fp; }
        }
        eFrom = from; eSet = set; ePos = fp;
    }
    laFrom = eFrom; laSet = eSet; laFadePos = ePos;
    laWrite = (laWrite + n) & mask;
}

void TitQProcessor::applyWidth (juce::AudioBuffer<float>& main, int numCh, int total)
{
    const float w = widthParam->load() * 0.01f;
    if (numCh < 2 || total <= 0 || (w == 1.f && lastWidth == 1.f)) { lastWidth = w; return; }
    float* l = main.getWritePointer (0); float* r = main.getWritePointer (1);
    for (int i = 0; i < total; ++i)
    {
        const float g = lastWidth + (w - lastWidth) * (float) (i + 1) / (float) total;
        const float m = 0.5f * (l[i] + r[i]), s = 0.5f * (l[i] - r[i]) * g;
        l[i] = m + s; r[i] = m - s;
    }
    lastWidth = w;
}

// ---------------------------------------------------------------- autogain
void TitQProcessor::applyAutoGain (juce::AudioBuffer<float>& main, int numCh, int total, float outGain)
{
    if (total <= 0 || numCh <= 0) return;
    double s = 0.0;
    for (int ch = 0; ch < numCh; ++ch) { const float* r = main.getReadPointer (ch); for (int i = 0; i < total; ++i) s += (double) r[i] * r[i]; }
    const double post = s / ((double) total * numCh) / ((double) outGain * outGain + 1.0e-20);   // sin la ganancia de salida
    const double a = 1.0 - std::exp (-(double) total / (currentSampleRate.load() * 2.0));
    if (preBlockMs > 1.0e-9) { agPre += a * (preBlockMs - agPre); agPost += a * (post - agPost); }
    float target = 1.f;
    if (agParam->load() > 0.5f && agPre > 1.0e-9 && agPost > 1.0e-9)
        target = (float) juce::jlimit (0.25, 4.0, std::sqrt (agPre / agPost));
    const float next = agLast + (target - agLast) * 0.25f;
    if (next != 1.f || agLast != 1.f) main.applyGainRamp (0, total, agLast, next);
    agLast = next;
}

// ---------------------------------------------------------------- deshacer / rehacer
std::vector<float> TitQProcessor::snapshotValues() const
{
    std::vector<float> v;
    for (auto* p : getParameters()) v.push_back (p->getValue());
    return v;
}

bool TitQProcessor::sameValues (const std::vector<float>& a, const std::vector<float>& b)
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) if (std::abs (a[i] - b[i]) > 1.0e-4f) return false;
    return true;
}

void TitQProcessor::applyValues (const std::vector<float>& v)
{
    const auto& ps = getParameters();
    for (size_t i = 0; i < ps.size() && i < v.size(); ++i)
        if (std::abs (ps[i]->getValue() - v[i]) > 1.0e-6f)
        {
            ps[i]->beginChangeGesture();
            ps[i]->setValueNotifyingHost (v[i]);
            ps[i]->endChangeGesture();
        }
}

void TitQProcessor::commitPending()
{
    if (hist.empty() || sameValues (histPending, hist[(size_t) histPos])) return;
    hist.resize ((size_t) histPos + 1);      // lo que se podía rehacer se descarta
    hist.push_back (histPending);
    if (hist.size() > 300) hist.erase (hist.begin());
    histPos = (int) hist.size() - 1;
}

void TitQProcessor::historyPoll()
{
    const auto cur = snapshotValues();
    if (hist.empty()) { hist.push_back (cur); histPos = 0; histPending = cur; return; }
    const auto now = juce::Time::getMillisecondCounter();
    if (! sameValues (cur, histPending)) { histPending = cur; histPendingTime = now; }
    else if (! sameValues (histPending, hist[(size_t) histPos]) && now - histPendingTime > 400) commitPending();   // el cambio se da por terminado cuando se queda quieto
}

bool TitQProcessor::canUndo() const
{
    if (hist.empty()) return false;
    return histPos > 0 || ! sameValues (histPending, hist[(size_t) histPos]);
}

bool TitQProcessor::historyUndo()
{
    if (hist.empty()) return false;
    historyPoll();
    commitPending();                         // lo último que se hizo entra en el historial antes de volver atrás
    if (histPos <= 0) return false;
    --histPos;
    applyValues (hist[(size_t) histPos]);
    histPending = hist[(size_t) histPos];
    return true;
}

bool TitQProcessor::historyRedo()
{
    if (! canRedo()) return false;
    ++histPos;
    applyValues (hist[(size_t) histPos]);
    histPending = hist[(size_t) histPos];
    return true;
}

// ---------------------------------------------------------------- A/B
void TitQProcessor::loadStateXml (const juce::String& xmlText)
{
    if (auto xml = juce::XmlDocument::parse (xmlText))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

void TitQProcessor::abSwitch()
{
    abXml[abCur] = apvts.copyState().toXmlString();
    abCur ^= 1;
    if (abXml[abCur].isEmpty()) abXml[abCur] = abXml[abCur ^ 1];   // la primera vez, B parte igual que A
    loadStateXml (abXml[abCur]);
}

void TitQProcessor::abCopyToOther()
{
    abXml[abCur] = apvts.copyState().toXmlString();
    abXml[abCur ^ 1] = abXml[abCur];
}

