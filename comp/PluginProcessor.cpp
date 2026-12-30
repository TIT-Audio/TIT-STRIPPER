#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "ApThrust.h"

using namespace titc;

TitCompProcessor::TitCompProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "TITCOMP", createLayout())
{
    for (int pg = 0; pg < titc::kNumPages; ++pg)
        for (int b = 0; b < titc::kNumBands; ++b)
        {
            auto& p = bandPtrs[(size_t) pg][(size_t) b];
            p.used = apvts.getRawParameterValue (pidp (pg, b, "used")); p.on = apvts.getRawParameterValue (pidp (pg, b, "on"));
            p.type = apvts.getRawParameterValue (pidp (pg, b, "type")); p.freq = apvts.getRawParameterValue (pidp (pg, b, "freq"));
            p.gain = apvts.getRawParameterValue (pidp (pg, b, "gain")); p.q = apvts.getRawParameterValue (pidp (pg, b, "q"));
            p.slope = apvts.getRawParameterValue (pidp (pg, b, "slope"));
        }
    lsnPtr[0] = apvts.getRawParameterValue ("lsn_l"); lsnPtr[1] = apvts.getRawParameterValue ("lsn_r"); lsnPtr[2] = apvts.getRawParameterValue ("lsn_m"); lsnPtr[3] = apvts.getRawParameterValue ("lsn_s");
    const auto def = defaultPresetFile();   // preset por defecto del usuario (si lo guardo)
    if (def.existsAsFile())
        if (auto xml = juce::XmlDocument::parse (def))
            if (xml->hasTagName (apvts.state.getType()))
                loadStateXml (*xml);
}

static float P (const juce::AudioProcessorValueTreeState& a, const char* id)
{
    return a.getRawParameterValue (id)->load();
}

titq::BandSettings TitCompProcessor::readBandSettings (int b, int page) const
{
    const auto& p = bandPtrs[(size_t) juce::jlimit (0, titc::kNumPages - 1, page)][(size_t) juce::jlimit (0, titc::kNumBands - 1, b)];
    titq::BandSettings s;
    s.on = p.used->load() > 0.5f && p.on->load() > 0.5f;
    s.type = juce::jlimit (0, (int) typeNames().size() - 1, (int) std::lround (p.type->load()));
    s.freq = p.freq->load();
    s.gain = p.gain->load();
    s.q    = p.q->load();
    s.slope = p.slope->load();
    return s;
}

Settings TitCompProcessor::readSettings() const
{
    Settings s;
    s.mode = juce::jlimit (0, (int) NumModes - 1, (int) std::lround (P (apvts, "mode")));
    s.thr = P (apvts, "thr");        s.ratio = P (apvts, "ratio");   s.knee = P (apvts, "knee");
    s.attackMs = P (apvts, "attack"); s.releaseMs = P (apvts, "release"); s.holdMs = P (apvts, "hold");
    s.range = P (apvts, "range");    s.link = P (apvts, "link") * 0.01;
    s.autoRel = P (apvts, "autorel") > 0.5f;
    s.fin = P (apvts, "fin"); s.fout = P (apvts, "fout"); s.pr = P (apvts, "pr"); s.gain = P (apvts, "gain");
    s.muTrim = P (apvts, "mutrim"); s.muThr = P (apvts, "muthr"); s.muAtt = P (apvts, "muatt"); s.muRec = P (apvts, "murec");
    s.dxComp = P (apvts, "dxcomp"); s.muMk = P (apvts, "mumk"); s.muFilt = P (apvts, "mufilt");
    s.slThr = P (apvts, "slthr"); s.slRatio = P (apvts, "slratio"); s.slFast = P (apvts, "slfast") > 0.5f; s.fetAll = P (apvts, "fetall") > 0.5f; s.optLimit = P (apvts, "optlimit") > 0.5f;
    s.apThr = P (apvts, "apthr"); s.apRatio = P (apvts, "apratio"); s.apKnee = juce::roundToInt (P (apvts, "apknee"));
    s.apThrust = juce::roundToInt (P (apvts, "apthrust")); s.apOld = P (apvts, "apold") > 0.5f;
    s.vin = P (apvts, "vin"); s.vthr = P (apvts, "vthr"); s.outParam = P (apvts, "out");
    if (s.mode == DIG) s.knee = P (apvts, "dknee");
    if (s.mode != Clean && s.mode != DIG && s.mode != UP) s.range = 60.0;
    constrain (s);
    derive (s);   // cada modo solo admite los valores del compresor original
    return s;
}

bool TitCompProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto& out = l.getMainOutputChannelSet();
    if (l.getMainInputChannelSet() != out) return false;
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()) return false;
    const auto& sc = l.getChannelSet (true, 1);
    return sc.isDisabled() || sc == juce::AudioChannelSet::stereo() || sc == juce::AudioChannelSet::mono();
}

void TitCompProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;

    for (size_t i = 0; i < osMain.size(); ++i)
    {
        osMain[i] = std::make_unique<juce::dsp::Oversampling<float>> (2, i + 1, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        osSc[i]   = std::make_unique<juce::dsp::Oversampling<float>> (2, i + 1, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        osMain[i]->initProcessing ((size_t) kChunk);
        osSc[i]->initProcessing ((size_t) kChunk);
    }

    const int maxDelay = (int) std::ceil (0.02 * sampleRate * 8.0) + 16;
    for (auto& d : delayBuf) d.assign ((size_t) maxDelay, 0.f);
    delayPos = 0;
    for (auto& b : bal) b.reset();
    optLpL = { 0.0, 0.0 }; optLpH = { 0.0, 0.0 }; optX1 = { 0.0, 0.0 };
    for (auto& c : colorTimbre) c.reset();
    det = { 0.0, 0.0 }; slRip = { 0.0, 0.0 }; opRip = { 0.0, 0.0 }; opRip2 = { 0.0, 0.0 }; opRipS = { 0.0, 0.0 }; xLp = { 0.0, 0.0 }; allPk = { 0.0, 0.0 }; allLp = { 0.0, 0.0 }; onPk = { 0.0, 0.0 }; onF = { -90.0, -90.0 }; onS = { -90.0, -90.0 };
    for (auto& pe : peakEst) pe.reset();
    scBuf.setSize (2, kChunk);
    for (auto& v : dryRing) v.assign (kRing, 0.f);
    dryPos = 0; lastGmix = 1.f;
    lsnBuf.assign (4096, 0.f);
    lastOutGain = juce::Decibels::decibelsToGain (P (apvts, "out"));
    lastAutoGain = 1.f; agIn = agInPre = agOut = agDb = 0.0; lastInGain = 1.f;
    for (auto& pg : bands) for (auto& b : pg) { b.eq.reset(); b.wasOn = false; b.lastFs = 0.0; }
    lastLatency = -1;
    setOversampling ((int) std::lround (P (apvts, "os")));
}

void TitCompProcessor::setOversampling (int idx)
{
    idx = juce::jlimit (0, 3, idx);
    currentOs = idx;
    osFactor = 1 << idx;
    osLatency = 0.0;
    if (idx > 0)
    {
        osMain[(size_t) idx - 1]->reset();
        osSc[(size_t) idx - 1]->reset();
        osLatency = (double) osMain[(size_t) idx - 1]->getLatencyInSamples();
    }
    for (auto& pg : bands) for (auto& b : pg) { b.eq.reset(); b.lastFs = 0.0; }
    for (auto& d : bal) d.reset();
    updateLatency();
}

void TitCompProcessor::updateLatency (int blockSamples)
{
    const int md = (int) std::lround (P (apvts, "mode"));
    const int look = (md == Clean || md == DIG || md == UP) ? juce::roundToInt (P (apvts, "look") * 0.001 * currentSampleRate.load()) : 0;
    const int total = juce::roundToInt (osLatency) + look;
    // Avisar al DAW en cada paso del Lookahead hace que reinicie el audio (la musica se congela mientras se mueve el mando):
    // solo se avisa cuando el valor lleva ~0.4 s sin cambiar. Al preparar (blockSamples = 0) se avisa al momento.
    if (blockSamples <= 0 || lastLatency < 0) { if (total != lastLatency) { lastLatency = total; setLatencySamples (total); } pendLat = total; pendSamples = 0; return; }
    if (total == lastLatency) { pendLat = total; pendSamples = 0; return; }
    if (total != pendLat) { pendLat = total; pendSamples = 0; }
    pendSamples += blockSamples;
    if (pendSamples >= (int) (0.4 * currentSampleRate.load())) { lastLatency = total; setLatencySamples (total); pendSamples = 0; }
}

void TitCompProcessor::updateBands (double osFs)
{
    for (int pg = 0; pg < kNumPages; ++pg)
        for (int b = 0; b < kNumBands; ++b)
        {
            auto& rt = bands[(size_t) pg][(size_t) b];
            const titq::BandSettings s = readBandSettings (b, pg);
            if (! s.on) { if (rt.wasOn) rt.eq.reset(); rt.wasOn = false; rt.active = false; continue; }
            if (! rt.wasOn) { rt.eq.reset(); rt.lastFs = 0.0; }
            rt.wasOn = true;
            if (rt.lastFs != osFs || s != rt.last)
            {
                rt.eq.design (s, osFs, 1.0);
                rt.last = s;
                rt.lastFs = osFs;
            }
            rt.active = true;
        }
}

void TitCompProcessor::processCore (juce::dsp::AudioBlock<float>& m, juce::dsp::AudioBlock<float>& sc,
                                    const Settings& s, bool listen, float mix, double lookMs)
{
    const int n = (int) m.getNumSamples();
    const int numCh = (int) m.getNumChannels();
    const double osFs = currentSampleRate.load() * osFactor;

    // EQ del sidechain (solo afecta a la detección): ST (L y R juntos) -> L / R por separado -> M / S
    bool pageLsn = false;
    {
        auto pageActive = [this] (int pg) { for (auto& rt : bands[(size_t) pg]) if (rt.active) return true; return false; };
        const bool aSt = pageActive (0), aL = pageActive (1), aR = pageActive (2), aM = pageActive (3), aS = pageActive (4);
        int lsn = lsnPtr[0]->load() > 0.5f ? 1 : lsnPtr[1]->load() > 0.5f ? 2 : lsnPtr[2]->load() > 0.5f ? 3 : lsnPtr[3]->load() > 0.5f ? 4 : 0;
        if (lsn == 2 && numCh < 2) lsn = 0;
        if ((lsn == 3 || lsn == 4) && numCh < 2 && lsn == 4) lsn = 0;
        if (n > (int) lsnBuf.size()) lsn = 0;
        if (aSt || aL || aR || aM || aS || lsn != 0)
        {
            auto run = [&] (int pg, int ch) { for (auto& rt : bands[(size_t) pg]) if (rt.active) rt.eq.process (sc.getChannelPointer ((size_t) ch), n, ch); };
            if (aSt) for (int ch = 0; ch < numCh; ++ch) run (0, ch);
            if (aL) run (1, 0);
            if (aR && numCh > 1) run (2, 1);
            if (lsn == 1) std::copy_n (sc.getChannelPointer (0), n, lsnBuf.data());
            if (lsn == 2) std::copy_n (sc.getChannelPointer (1), n, lsnBuf.data());
            if ((aM || aS || lsn >= 3) && numCh > 1)
            {   // Mid = (L+R)/2, Side = (L-R)/2: cada pagina tiene su propio estado (canal 0 = M, canal 1 = S)
                float* l = sc.getChannelPointer (0); float* r = sc.getChannelPointer (1);
                for (int i = 0; i < n; ++i) { const float mm = 0.5f * (l[i] + r[i]), ss = 0.5f * (l[i] - r[i]); l[i] = mm; r[i] = ss; }
                if (aM) run (3, 0);
                if (aS) run (4, 1);
                if (lsn == 3) std::copy_n (l, n, lsnBuf.data());
                if (lsn == 4) std::copy_n (r, n, lsnBuf.data());
                for (int i = 0; i < n; ++i) { const float mm = l[i], ss = r[i]; l[i] = mm + ss; r[i] = mm - ss; }
            }
            else if (numCh == 1)
            {
                if (aM) run (3, 0);
                if (lsn == 3) std::copy_n (sc.getChannelPointer (0), n, lsnBuf.data());
            }
            pageLsn = lsn != 0;
        }
    }

    if (s.mode == AP)
    {   // Thrust del compresor de bus API medido por frecuencia (D_frecuencias a 31.5 Hz..12 kHz con umbral bajo y ratio infinito, respecto a Normal): med = shelf +12.1 dB a 7.3 kHz y paso alto ~17 Hz; loud = shelf +16.4 dB a 4.8 kHz y shelf grave -16.5 dB a 87 Hz (+3.9 dB de ganancia)
        const auto thf = titc::apThrustFilter (s.apThrust, s.apOld, osFs);
        apHs.set (thf.hs); apHp.set (thf.lo); apEx1.set (thf.ex1); apEx2.set (thf.ex2);
        const float g = (float) std::pow (10.0, thf.gainDb / 20.0);
        for (int ch = 0; ch < numCh; ++ch)
        {
            float* d = sc.getChannelPointer ((size_t) ch);
            apHs.process (d, n, ch); apHp.process (d, n, ch); apEx1.process (d, n, ch); apEx2.process (d, n, ch);
            for (int i = 0; i < n; ++i) d[i] *= g;
        }
    }

    if (s.mode == MU && s.muFilt >= 25.0)
    {   // filtro de sidechain de TIT MU (paso alto de 12 dB/oct)
        // medido en un compresor variable-mu de referencia (Filter 100 y 250): ~15 dB/oct, equivalente a un 2o orden Butterworth con corte ~3.4 x el valor del mando (potencia 0.76) mas un 1er orden a 100 Hz
        const double fc = std::min (0.45 * osFs, 340.0 * std::pow (s.muFilt / 100.0, 0.76));
        muHp.set (titq::Biquad::highpass (osFs, fc, 0.7071));
        muHp1.set (titq::Biquad::firstOrderHP (osFs, 100.0));
        for (int ch = 0; ch < numCh; ++ch) { muHp.process (sc.getChannelPointer ((size_t) ch), n, ch); muHp1.process (sc.getChannelPointer ((size_t) ch), n, ch); }
    }

    const auto dt = detectorFor (s.mode);
    const double aDA = std::exp (-1.0 / (dt.atkMs * 0.001 * osFs));
    const double aDR = std::exp (-1.0 / (dt.relMs * 0.001 * osFs));
    const Coefs cc = makeCoefs (s, osFs);
    const auto os_ = s.mode == VCA ? vcaSide (s) : s.mode == DXX ? dxxSide() : optoSide();
    struct { double al, ah, gl, gh, ab; } optA { std::exp (-2.0 * 3.14159265358979 * os_.lfHz / osFs), std::exp (-2.0 * 3.14159265358979 * os_.hfHz / osFs), std::pow (10.0, os_.lfDb / 20.0), std::pow (10.0, os_.hfDb / 20.0), std::tan (3.14159265358979 * os_.hfHz / osFs) / (1.0 + std::tan (3.14159265358979 * os_.hfHz / osFs)) };

    const double opRipA = std::exp (-1.0 / ((s.mode == VCA ? 8.0e-3 : s.mode == AP ? 1.5e-3 : (s.mode == FET || s.mode == FETB) ? 0.42e-3 : 0.3e-3) * osFs));
    const double opRipS_A = std::exp (-1.0 / (0.2 * osFs));
    const double vcaRipK = 0.0428 / (std::max (s.releaseMs, 1.0) * 0.001 + 0.144);   // VCA: el 3er armonico del original de referencia baja con el release (100 Hz, 0 dBFS: -28/-31/-43 dB con 0.1/0.3/1.2 s) y sube con la reduccion
    const double opRipK = s.mode == VCA ? 0.15 : s.mode == AP ? 0.02 : (s.mode == FET || s.mode == FETB) ? (fetHigh (s) ? fetColor (s).ripK : 0.033) : 0.031;
    // FET / FET B: camino de distorsion por modulacion de ganancia (ver fetDistFor)
    const bool allDist = s.mode == FET || s.mode == FETB;
    const FetDist fd = fetDistFor (s);
    const double allRelA = std::exp (-1.0 / (fd.relMs * 1.0e-3 * osFs));
    const double allLpA  = std::exp (-1.0 / (fd.lpMs * 1.0e-3 * osFs));
    const double xLpA = std::exp (-1.0 / (1.0e-3 * osFs));
    const double onA1 = std::exp (-1.0 / (10.0e-3 * osFs)), onA2 = std::exp (-1.0 / (0.2e-3 * osFs)), onAF = std::exp (-1.0 / (0.05e-3 * osFs));   // reduccion rapida de arranque (FET / FET B, sin ALL)
    const double xLpB = std::exp (-2.0 * 3.14159265358979 * 61.4 / osFs);
    const double slRipA = 1.0 - std::exp (-1.0 / (0.1e-3 * osFs));

    const int dlen = (int) delayBuf[0].size();
    const int L = juce::jlimit (0, dlen - 2, juce::roundToInt (lookMs * 0.001 * osFs));

    double lev[2] = { -200.0, -200.0 };
    double grLast = 0.0, grBoost = 0.0;
    double blockPk = 0.0;

    for (int i = 0; i < n; ++i)
    {
        for (int ch = 0; ch < numCh; ++ch)
        {
            const double x = (double) sc.getSample (ch, i);
            blockPk = std::max (blockPk, std::abs (x));
            double xd = x;
            if (s.mode == OPTO || s.mode == VCA || s.mode == DXX)
            {   // detector no plano (graves mas sensibles, agudos algo menos): xd = x + (gl-1)*pasa-bajos + (gh-1)*pasa-altos
                optLpL[(size_t) ch] = optA.al * optLpL[(size_t) ch] + (1.0 - optA.al) * x;
                if (s.mode == OPTO)
                    optLpH[(size_t) ch] = optA.ah * optLpH[(size_t) ch] + (1.0 - optA.ah) * x;
                else
                {   // VCA / DXX: filtro de un polo bilineal (la respuesta no depende de la frecuencia de muestreo interna)
                    optLpH[(size_t) ch] = optA.ab * (x + optX1[(size_t) ch]) + (1.0 - 2.0 * optA.ab) * optLpH[(size_t) ch];
                    optX1[(size_t) ch] = x;
                }
                xd = x + (optA.gl - 1.0) * optLpL[(size_t) ch] + (optA.gh - 1.0) * (x - optLpH[(size_t) ch]);
            }
            const double p = s.mode == VARI ? peakEst[(size_t) ch].power (x) : xd * xd;
            det[(size_t) ch] = (p > det[(size_t) ch]) ? aDA * det[(size_t) ch] + (1.0 - aDA) * p
                                                      : aDR * det[(size_t) ch] + (1.0 - aDR) * p;
            lev[ch] = 10.0 * std::log10 (det[(size_t) ch] + 1.0e-12) + dt.offsetDb;
        }
        const double mx = numCh > 1 ? std::max (lev[0], lev[1]) : lev[0];

        for (int ch = 0; ch < numCh; ++ch)
        {
            const double own = lev[ch];
            const double linked = s.link * mx + (1.0 - s.link) * own;
            const double gr = gainReductionDb (linked, s);
            double e = step (bal[(size_t) ch], gr, cc);
            if (s.mode == SL)
            {   // el original deja pasar un 4 % de la reduccion instantanea (suavizada 0.1 ms): da el 3er armonico al comprimir medido (-47 / -69 / -90 dB a 100 Hz / 1 kHz / 5 kHz)
                slRip[(size_t) ch] += slRipA * (gr - slRip[(size_t) ch]);
                e += 0.04 * (slRip[(size_t) ch] - e);
            }
            if (allDist)
            {
                const double px = (double) sc.getSample (ch, i);
                allPk[(size_t) ch] = std::max (std::abs (px) * (1.0 + fd.asym * (px > 0.0 ? 1.0 : -1.0)), allPk[(size_t) ch] * allRelA);
                const double levp = 20.0 * std::log10 (allPk[(size_t) ch] + 1.0e-9) + 3.01 + dt.offsetDb;
                const double grp = fd.levelBased ? levp : gainReductionDb (levp, s);
                allLp[(size_t) ch] = allLpA * allLp[(size_t) ch] + (1.0 - allLpA) * grp;
                const double fac = fd.g0 > 0.0 ? 1.0 - std::exp (-std::max (e, 0.0) / fd.g0) : 1.0;
                const double gate = fd.lvT < -900.0 ? 1.0 : 1.0 / (1.0 + std::exp (-(levp - fd.lvT) / fd.lvW));
                double dv = grp - allLp[(size_t) ch];
                { const double cl = s.mode == FETB ? 3.0 : 2.0; dv = std::clamp (dv, -cl, cl); }   // solo el rizado del pico (FET <2 dB, FET B <3 dB; con tonos no cambia los armonicos); con una subida de nivel (ataque de un bombo, voz) la diferencia con la media de ~120 ms sumaba hasta 8-20 dB de reduccion durante 100-200 ms y el sonido se hundia o se comia el transitorio
                e += fd.gain * fac * gate * dv;
                if (! s.fetAll)
                {   // arranque del golpe (bombo): el original aplasta el click inicial 4-6 dB en el primer milisegundo; la diferencia entre el pico (50 us) y su media de 0.2 ms, por encima de 3 dB (los tonos estables no pasan: sin cambio en los armonicos), suma reduccion durante ~1 ms. Medido con bombos en el 1176 FET y Rev A: error de forma del transitorio 1.5-2.8 dB -> 0.8-1.5 dB
                    onPk[(size_t) ch] = std::max (std::abs (px), onPk[(size_t) ch] * onA1);
                    const double lq = 20.0 * std::log10 (onPk[(size_t) ch] + 1.0e-9);
                    onF[(size_t) ch] = onAF * onF[(size_t) ch] + (1.0 - onAF) * lq;
                    onS[(size_t) ch] = onA2 * onS[(size_t) ch] + (1.0 - onA2) * lq;
                    const double d2 = std::clamp (onF[(size_t) ch] - onS[(size_t) ch] - 3.0, 0.0, 12.0);
                    e += 1.2 * d2 / (1.0 + std::exp (-(lq + 30.0) / 3.0));
                }
            }
            else if (s.mode == OPTO || s.mode == VCA || s.mode == AP || s.mode == FET || s.mode == FETB)
            {   // detector rapido que deja pasar parte de la reduccion instantanea (3er armonico al comprimir): OPTO 0.3 ms/6 % (-37 / -50 / -60 dB a 100 Hz / 1 kHz / 5 kHz), VCA 1 ms/15 % (-35 / -53 / -66 dB a nivel medio), AP 2 polos de 1.5 ms/2 % (-53 / -92 / -117 dB), FET/FET B 1 ms/3 % (-47 / -66 / -78 dB a 100 Hz / 1 kHz / 5 kHz)
                const double px = (double) sc.getSample (ch, i);
                // FET/FET B: detector rapido asimetrico (media onda): da los armonicos pares y los impares del original (100 Hz: -42/-47/-51/-54 dB para H2..H5 en FET B)
                const double asym = (s.mode == FET || s.mode == FETB) ? std::max (0.0, 1.0 + (fetHigh (s) ? fetColor (s).asym : 0.85) * (px > 0.0 ? 1.0 : -1.0)) : 1.0;
                opRip[(size_t) ch] = opRipA * opRip[(size_t) ch] + (1.0 - opRipA) * px * px * asym;
                double rp = opRip[(size_t) ch];
                if (s.mode == AP) { opRip2[(size_t) ch] = opRipA * opRip2[(size_t) ch] + (1.0 - opRipA) * rp; rp = opRip2[(size_t) ch]; }   // API: filtro de 2 polos (3er armonico cae ~40 dB de 100 Hz a 1 kHz)
                if (s.mode == VCA)
                {   // modulacion proporcional a la reduccion (medido a varios attack/release): detector rapido (8 ms) frente a su media lenta (0.2 s)
                    opRipS[(size_t) ch] = opRipS_A * opRipS[(size_t) ch] + (1.0 - opRipS_A) * px * px;
                    e += vcaRipK * e * (rp / (opRipS[(size_t) ch] + 1.0e-9) - 1.0);
                }
                else
                e += opRipK * (s.mode == VCA ? std::pow (opRip[(size_t) ch] / 0.063 + 1.0e-9, 0.2) : 1.0) * (gainReductionDb (10.0 * std::log10 (rp + 1.0e-12) + dt.offsetDb, s) - e);
            }
            grLast = std::max (grLast, e); grBoost = std::max (grBoost, -e);

            auto& d = delayBuf[(size_t) ch];
            d[(size_t) delayPos] = m.getSample (ch, i);
            int rp = delayPos - L; if (rp < 0) rp += dlen;
            double cp = colorPre (s, (double) d[(size_t) rp]);
            if (s.mode == VARI || s.mode == VCA)
            {   // el 2o armonico de los graves del original (100 Hz: -57..-33 dB, 14-19 dB mas que a 1 kHz): modulacion de ganancia con la senal filtrada (1 ms)
                xLp[(size_t) ch] = xLpA * xLp[(size_t) ch] + (1.0 - xLpA) * (double) sc.getSample (ch, i);
                if (s.mode == VARI) cp *= 1.0 + 0.05 * std::pow (s.colA, 0.4) * xLp[(size_t) ch];
                else cp *= 1.0 + 0.0003 * xLp[(size_t) ch] / std::pow (std::max (opRip[(size_t) ch], 1.0e-3), 0.875);   // VCA: 2o armonico de graves (-53 / -66 / -76 dB a 100 Hz, baja con el nivel), medido en el compresor de bus de referencia
            }
            if (s.mode == FETB)
            {   // 2o armonico de los graves de FET B (100 Hz: -40.5 dB, 14 dB mas que a 1 kHz): modulacion de ganancia con la senal filtrada (paso bajo ~61 Hz), normalizada por el nivel (medido en el original)
                xLp[(size_t) ch] = xLpB * xLp[(size_t) ch] + (1.0 - xLpB) * (double) sc.getSample (ch, i);
                // (el 2o armonico de graves ya sale del detector asimetrico)
            }
            const float delayed = (float) cp;

            const float g = (float) std::exp (-e * 0.11512925464970229);
            float out = delayed + mix * (delayed * g - delayed);
            if (pageLsn) out = lsnBuf[(size_t) i];   // escucha de una pagina del EQ (L, R, M o S)
            else if (listen) out = sc.getSample (ch, i);
            m.setSample (ch, i, out);
        }
        if (++delayPos >= dlen) delayPos = 0;
    }
    grIsBoost.store (s.mode == UP, std::memory_order_relaxed);
    double grOut = s.mode == UP ? grBoost : grLast;
    if (s.mode == FET || s.mode == FETB)
    {   // solo el medidor: con la entrada en silencio el FET real recoge la aguja rapido (no queda la cola lenta de la reduccion); el audio no cambia
        if (blockPk < 1.0e-4) grDispFet = std::min (grLast, grDispFet * std::exp (-(double) n / (0.04 * osFs)));
        else grDispFet = grLast;
        grOut = grDispFet;
    }
    else grDispFet = grLast;
    grDb.store ((float) grOut, std::memory_order_relaxed);
}

void TitCompProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    auto main = getBusBuffer (buffer, false, 0);
    const int numCh = std::min (main.getNumChannels(), 2);
    const int total = main.getNumSamples();
    if (numCh == 0 || total == 0) return;

    const int osIdx = juce::jlimit (0, 3, (int) std::lround (P (apvts, "os")));
    if (osIdx != currentOs) setOversampling (osIdx);
    updateLatency (total);

    auto* scBus = getBus (true, 1);
    const bool extAvailable = scBus != nullptr && scBus->isEnabled();
    extScActive.store (extAvailable, std::memory_order_relaxed);
    const bool useExt = extAvailable && P (apvts, "scsrc") > 0.5f;
    juce::AudioBuffer<float> ext;
    if (extAvailable) ext = getBusBuffer (buffer, true, 1);

    {   // Input general (-20 ... +20 dB, 0 = sin cambio): entra a todo el plugin (medidores, analizador, compresor y la entrada del Mix general; con Mix 0 tambien se oye, como un fader de entrada)
        {   // el Autogain escucha la entrada ANTES del Input: asi iguala la salida al nivel original (compresion e Input incluidos)
            double pre = 0.0; for (int ch = 0; ch < numCh; ++ch) { const double r = (double) main.getRMSLevel (ch, 0, total); pre += r * r; }
            pre /= (double) numCh; const double a0 = std::exp (-(double) total / (currentSampleRate.load() * 2.0));
            agInPre = a0 * agInPre + (1.0 - a0) * pre;
        }
        const float gi = juce::Decibels::decibelsToGain (P (apvts, "gin"));
        if (std::abs (gi - 1.f) > 1.0e-6f || std::abs (lastInGain - 1.f) > 1.0e-6f)
            main.applyGainRamp (0, total, lastInGain, gi);
        lastInGain = gi;
    }

    {
        float pk = 0.f;
        for (int ch = 0; ch < numCh; ++ch) pk = std::max (pk, main.getMagnitude (ch, 0, total));
        inDb.store (juce::Decibels::gainToDecibels (pk, -120.f), std::memory_order_relaxed);
    }
    analyzerPre.push (main.getReadPointer (0), numCh > 1 ? main.getReadPointer (1) : main.getReadPointer (0), total);
    if (extAvailable && specScOn.load (std::memory_order_relaxed) && ext.getNumChannels() > 0)
        analyzerSc.push (ext.getReadPointer (0), ext.getNumChannels() > 1 ? ext.getReadPointer (1) : ext.getReadPointer (0), total);

    // Mix general: guardo la entrada para mezclarla al final con la salida (la entrada se retrasa lo mismo que la latencia del plugin)
    const int dryCh = std::min (numCh, 2);
    for (int ch = 0; ch < dryCh; ++ch)
    {
        const float* r = main.getReadPointer (ch); auto& rb = dryRing[(size_t) ch];
        for (int i = 0; i < total; ++i) rb[(size_t) ((dryPos + i) & (kRing - 1))] = r[i];
    }

    Settings s = readSettings();
    // potencia media de entrada (suavizada ~2 s): para Autogain y para Auto Threshold
    const double fsHost = currentSampleRate.load();
    double inMs = 0.0;
    for (int ch = 0; ch < numCh; ++ch) { const double r = (double) main.getRMSLevel (ch, 0, total); inMs += r * r; }
    inMs /= (double) numCh;
    const double aSm = std::exp (-(double) total / (fsHost * 2.0));
    agIn = aSm * agIn + (1.0 - aSm) * inMs;
    if (agIn > 1.0e-7) autoBase = 10.0 * std::log10 (agIn);   // (seno a fondo de escala = -3 dB)
    const bool autoThr = P (apvts, "autothr") > 0.5f && (s.mode == Clean || s.mode == DIG || s.mode == UP);
    autoThrBase.store (autoThr ? (float) autoBase : 0.f, std::memory_order_relaxed);
    if (autoThr) s.thr = std::clamp (s.thr + autoBase, -90.0, 6.0);
    if (s.mode != lastMode)
    {   // al cambiar de modo, las dos ramas de la balistica parten del mismo valor y la memoria se reinicia: la reduccion no salta
        for (auto& b : bal) { b.ef = b.es = b.e; b.mem = 0.0; b.hold = 0; }
        if (lastMode >= 0) { agSnap = true; agFastLeft = (int) (fsHost * 2.5); }   // Autogain: tras el cambio de modo, si la salida suena mas fuerte la correccion baja enseguida (sin susto)
        lastMode = s.mode;
    }
    const bool msMode = P (apvts, "ms") > 0.5f;
    const bool listen = P (apvts, "sclisten") > 0.5f;
    const bool freeMode = (s.mode == Clean || s.mode == DIG || s.mode == UP), mixMode = (s.mode == Clean || s.mode == DIG || s.mode == UP || s.mode == VARI || s.mode == VCA || s.mode == MU || s.mode == DXX);
    const float mix = mixMode ? juce::jlimit (0.f, 1.f, P (apvts, "mix") * 0.01f) : 1.f;
    const double lookMs = freeMode ? (double) P (apvts, "look") : 0.0;
    const float newOutGain = juce::Decibels::decibelsToGain ((float) s.makeupDb);
    const double osFs = currentSampleRate.load() * osFactor;

    int pos = 0;
    while (pos < total)
    {
        const int n = std::min (kChunk, total - pos);

        for (int ch = 0; ch < numCh; ++ch)
        {
            const float* src = (useExt && ext.getNumChannels() > 0)
                                   ? ext.getReadPointer (std::min (ch, ext.getNumChannels() - 1)) + pos
                                   : main.getReadPointer (ch) + pos;
            scBuf.copyFrom (ch, 0, src, n);
        }

        updateBands (osFs);

        // Mid/Side: se codifica la senal y el sidechain, se comprime en M y S, y se decodifica al final
        const bool midSide = msMode && numCh == 2;
        if (midSide)
        {
            auto enc = [n] (float* l, float* r)
            {
                for (int i = 0; i < n; ++i) { const float a = l[i], b = r[i]; l[i] = 0.5f * (a + b); r[i] = 0.5f * (a - b); }
            };
            enc (main.getWritePointer (0) + pos, main.getWritePointer (1) + pos);
            enc (scBuf.getWritePointer (0), scBuf.getWritePointer (1));
        }

        juce::dsp::AudioBlock<float> mainBlk (main.getArrayOfWritePointers(), (size_t) numCh, (size_t) pos, (size_t) n);
        juce::dsp::AudioBlock<float> scBlk (scBuf.getArrayOfWritePointers(), (size_t) numCh, 0, (size_t) n);

        if (osIdx == 0)
            processCore (mainBlk, scBlk, s, listen, mix, lookMs);
        else
        {
            auto up   = osMain[(size_t) osIdx - 1]->processSamplesUp (mainBlk);
            auto upSc = osSc  [(size_t) osIdx - 1]->processSamplesUp (scBlk);
            processCore (up, upSc, s, listen, mix, lookMs);
            osMain[(size_t) osIdx - 1]->processSamplesDown (mainBlk);
        }

        if (midSide)
        {
            float* l = main.getWritePointer (0) + pos; float* r = main.getWritePointer (1) + pos;
            for (int i = 0; i < n; ++i) { const float m = l[i], sd = r[i]; l[i] = m + sd; r[i] = m - sd; }
        }

        const float g0 = lastOutGain + (newOutGain - lastOutGain) * (float) pos / (float) total;
        const float g1 = lastOutGain + (newOutGain - lastOutGain) * (float) (pos + n) / (float) total;
        main.applyGainRamp (pos, n, g0, g1);
        for (int ch = 0; ch < numCh; ++ch)
        {
            float* w = main.getWritePointer (ch) + pos;
            for (int i = 0; i < n; ++i) w[i] = (float) colorTimbre[(size_t) ch].process (colorPost (s, (double) w[i]), timbreFor (s.mode), currentSampleRate.load());
        }
        pos += n;
    }
    lastOutGain = newOutGain;

    {   // Autogain: lleva la potencia de salida a la de entrada (medida en ~2 s); apagado = ganancia 1
        double outMs = 0.0;
        for (int ch = 0; ch < numCh; ++ch) { const double r = (double) main.getRMSLevel (ch, 0, total); outMs += r * r; }
        outMs /= (double) numCh;
        const bool snapNow = agSnap;
        if (agSnap) { if (outMs > agOut) agOut = outMs; agSnap = false; }   // cambio de modo: la medida de salida se pone al nivel real del modo nuevo si es mas alto (si es mas bajo, todo sigue como siempre)
        agOut = aSm * agOut + (1.0 - aSm) * outMs;
        const bool agOn = P (apvts, "autogain") > 0.5f;
        const double target = (agOn && agInPre > 1.0e-8 && agOut > 1.0e-10) ? std::clamp (10.0 * std::log10 (agInPre / agOut), -24.0, 24.0) : 0.0;
        if (snapNow && target < agDb) agDb = target;   // en el propio bloque del cambio, si hay que bajar, baja de golpe
        const double agTau = (agFastLeft > 0 && target < agDb) ? 0.04 : 0.3;   // solo tras un cambio de modo y solo hacia abajo la correccion baja rapido; subir y el resto, igual que siempre
        if (agFastLeft > 0) agFastLeft = std::max (0, agFastLeft - total);
        agDb += (target - agDb) * (1.0 - std::exp (-(double) total / (fsHost * agTau)));
        if (! agOn && std::abs (agDb) < 0.01) agDb = 0.0;
        const float ag1 = juce::Decibels::decibelsToGain ((float) agDb);
        autogainDb.store ((float) agDb, std::memory_order_relaxed);
        if (std::abs (ag1 - lastAutoGain) > 1.0e-6f || std::abs (ag1 - 1.f) > 1.0e-6f)
            main.applyGainRamp (0, total, lastAutoGain, ag1);
        lastAutoGain = ag1;
    }

    {   // Mix general: 0 = senal sin pasar por el compresor, 100 = solo la procesada
        const float gm = juce::jlimit (0.f, 1.f, P (apvts, "gmix") * 0.01f);
        if (gm < 0.9999f || lastGmix < 0.9999f)
            for (int ch = 0; ch < dryCh; ++ch)
            {
                float* w = main.getWritePointer (ch); const auto& rb = dryRing[(size_t) ch];
                for (int i = 0; i < total; ++i)
                {
                    const float g = lastGmix + (gm - lastGmix) * (float) (i + 1) / (float) total;
                    const float dry = rb[(size_t) ((dryPos + i - lastLatency) & (kRing - 1))];
                    w[i] = dry + g * (w[i] - dry);
                }
            }
        lastGmix = gm;
        dryPos = (dryPos + total) & (kRing - 1);
    }

    {
        float pk = 0.f;
        for (int ch = 0; ch < numCh; ++ch) pk = std::max (pk, main.getMagnitude (ch, 0, total));
        outDb.store (juce::Decibels::gainToDecibels (pk, -120.f), std::memory_order_relaxed);
    }
    analyzerPost.push (main.getReadPointer (0), numCh > 1 ? main.getReadPointer (1) : main.getReadPointer (0), total);
}

juce::AudioProcessorEditor* TitCompProcessor::createEditor() { return new TitCompEditor (*this); }

void TitCompProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty ("titVersion", 3, nullptr);     // version del formato del estado (para que los presets antiguos sigan abriendo)
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void TitCompProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
            loadStateXml (*xml);
}

void TitCompProcessor::loadStateXml (const juce::XmlElement& xml)
{
    auto vt = juce::ValueTree::fromXml (xml);
    if ((int) vt.getProperty ("titVersion", 0) < 3)
        for (auto c : vt)
            if (c.getProperty ("id").toString() == "muthr")
                c.setProperty ("value", 10.0 - (double) c.getProperty ("value", 8.0), nullptr);   // antes 10 = maxima compresion; ahora 0 (MIN) = maxima compresion
    vt.setProperty ("titVersion", 3, nullptr);
    apvts.replaceState (vt);
}

