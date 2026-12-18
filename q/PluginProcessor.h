#pragma once
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "TitSpectrum.h"
#include "ClickConfig.h"
#include "LinearPhaseEngine.h"
#include "SpectralDyn.h"
#include "SoloBand.h"

class TitQProcessor : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
    bool spRunning() const noexcept { return spActiveFlag.load(); }
    float spReductionDb (double f) const noexcept { return spActiveFlag.load() ? spEngine.publishedDb (f) : 0.f; }   // para dibujar el SP en vivo
    TitQProcessor();
    ~TitQProcessor() override { cancelPendingUpdate(); }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "TIT Q"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return tailSeconds.load(); }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    titq::BandSettings readBandSettings (int band) const;
    titq::SpBand readSpBand (int band) const;     // ajustes SP de una banda (la interfaz los usa para dibujar la sombra)

    // ---- ajustes globales (fichero TITSTRIPPER_EQ.settings, "clave = valor") ----
    static juce::File settingsFile();
    static juce::String settingStr (const juce::String& key, const juce::String& def);
    static void setSettingStr (const juce::String& key, const juce::String& v);
    static int  settingInt (const juce::String& key, int def) { return settingStr (key, juce::String (def)).getIntValue(); }
    static void setSettingInt (const juce::String& key, int v) { setSettingStr (key, juce::String (v)); }

    // ---- deshacer / rehacer: instantáneas de todos los parámetros (la interfaz llama a historyPoll unas veces por segundo) ----
    void historyPoll();
    bool historyUndo();
    bool historyRedo();
    bool canUndo() const;
    bool canRedo() const { return histPos >= 0 && histPos + 1 < (int) hist.size(); }
    // ---- A/B: dos ajustes completos para comparar (no se guardan en el proyecto) ----
    int  abSlot() const { return abCur; }
    void abSwitch();                  // guarda el ajuste actual en su ranura y carga el de la otra
    void abCopyToOther();             // copia el ajuste actual a la otra ranura

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<double> currentSampleRate { 44100.0 };
    // cuánto está actuando la dinámica en cada banda (0..1); la interfaz lo lee para mover la curva
    std::array<std::atomic<float>, titq::kNumBands> dynAmount {};
    std::array<std::atomic<float>, titq::kNumBands> dynLevelDb {};   // nivel (dB) que ve el detector de cada banda dinamica (-200 = nada): medidor del mando THR
    float spLevelDb (int b) const noexcept { return spActiveFlag.load() ? spEngine.publishedLevel (b) : -200.f; }
    // analizador FFT (entrada y salida) y estado de la entrada de sidechain externa
    std::atomic<bool> analyzerOn { true };           // boton M: con el medidor apagado no se alimenta el analizador (ahorra CPU)
    std::atomic<float> soloGainDb { 0.f };     // ganancia de escucha del Solo (dB, -30..+30); no se guarda con el proyecto
    titspec::StereoFeed analyzerPre, analyzerPost, analyzerSc;   // analyzerSc: entrada de sidechain externo (solo si se pide verla)
    std::atomic<int>  specViewMode { 0 };   // analizador: 0 = antes y despues (transparente), 1 = solo despues
    std::atomic<bool> specScOn { false };   // analizador: ver tambien la senal que entra por el sidechain externo   // el motor calibrado (igual que TIT METER) corre en la interfaz
    std::atomic<bool> extScActive { false };

    // comportamiento configurable de clics (se carga del preset .json marcado como Default)
    titq::ClickConfig clickConfig;
    juce::String clickPresetName;

private:
    static constexpr int kChunk = 32; // el EQ dinámico actualiza coeficientes cada 32 muestras
    static constexpr int kSoloChunk = 4096;   // trozo máximo del solo en fase lineal (tamaño de reserva del anillo)

    struct ParamPtrs
    {
        std::atomic<float> *used, *on, *type, *freq, *gain, *q, *slope, *boost, *atten, *solo,
                           *dyn, *dyndir, *range, *thr, *ratio, *attack, *release, *knee,
                           *scsrc, *scfree, *scfreq, *scq, *chmode, *autorel, *autothr, *spautothr, *spautorel,
                           *sp, *spthr, *spdepth, *spratio, *spknee, *spatt, *sprel, *spdens, *splo, *sphi, *spdir, *spsrc, *spscfree, *spscfreq, *spscq, *sptilt;
    };

    struct BandRuntime
    {
        titq::EqBand eq;
        titq::BandSettings last;
        double lastDyn = -1.0;
        titq::Biquad detector;
        double detF = -1.0, detQ = -1.0;
        float g1 = 0.f, g2 = 0.f;   // release automatico (como TIT MB): primera y segunda etapa del seguidor
        float slowAmt = 0.f;  // reduccion sostenida (suavizado lento): el release automatico se alarga cuando la reduccion dura
        float amount = 0.f; // 0..1 cuánto actúa la banda dinámica
        double ms = 0.0;    // energía media (RMS al cuadrado) del detector
        double autoAvg = -200.0;   // nivel medio lento (dB) para el umbral automatico de Dynamic
        float fade = 0.f, fadeStart = 0.f, fadeEnd = 0.f;   // fundido de encendido/apagado de la banda (sin clics)
        double sFreq = -1.0, sSlope = 0.0;                  // frecuencia y pendiente suavizadas (filtros de corte)
        int sType = -1;
        int chmode = 0;                                     // 0 Stereo, 1 Mid, 2 Side, 3 Left, 4 Right
        titq::BandSettings effNow;                          // ajustes con la dinámica aplicada (los usa la fase lineal)
        double scaleNow = 1.0;
    };

    // dinamica espectral (SP): una sola pasada STFT para todas las bandas con SP; solo anade latencia mientras alguna banda la usa
    void runSpectral (juce::AudioBuffer<float>& main, int numCh, int total, const juce::AudioBuffer<float>* ext);
    void setBaseLatency (int samples);
    void handleAsyncUpdate() override;
    titq::SpectralEngine spEngine;
    std::array<titq::SpBand, titq::SpectralEngine::kMaxBands> spBands;
    // forma real de la curva de una banda BOOBTEC para el SP (se recalcula solo cuando cambian sus ajustes)
    struct SpCurve { titq::BandSettings set; bool dynOn = false; float range = 0.f; double fs = 0.0; bool valid = false; double peak = 0.0; float cw[titq::SpBand::kCw] = {}; };
    std::array<SpCurve, titq::SpectralEngine::kMaxBands> spCurve;
    void fillSpCurve (int b, titq::SpBand& sb);
    bool spActive = false;
    std::atomic<bool> spActiveFlag { false };
    std::atomic<int> baseLatency { 0 };

    void setOversampling (int index, bool updateLatency = true);
    void updateBands (const float* intL, const float* intR, const float* extL, const float* extR, int n);
    void processBands (juce::dsp::AudioBlock<float>& block);

    std::array<ParamPtrs, titq::kNumBands> ptrs {};
    std::array<BandRuntime, titq::kNumBands> bands;
    std::atomic<float> *osParam = nullptr, *outParam = nullptr, *phaseParam = nullptr, *lpqParam = nullptr;

    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, 3> oversamplers;
    int currentOs = 0, osFactor = 1;

    titq::Biquad soloFilter;
    float soloGainSm = 1.f;                                   // ganancia del solo ya aplicada (rampa entre bloques)
    titq::SoloBand soloBp;
    titq::EqBand soloEq; titq::BandSettings soloEqSet; double soloEqFs = 0.0, soloEqScale = 1.0; bool soloEqOk = false;   // solo de las curvas con forma propia          // solo de una banda (paso banda de lados casi verticales); soloFilter se usa solo en los cortes
    double soloF = -1.0, soloQ = -1.0; int soloKind = -1;
    juce::AudioBuffer<float> dryChunk;
    float lastOutGain = 1.f;

    // historial y A/B
    std::vector<std::vector<float>> hist;
    int histPos = -1;
    std::vector<float> histPending;
    juce::uint32 histPendingTime = 0;
    juce::String abXml[2];
    int abCur = 0;
    std::vector<float> snapshotValues() const;
    void applyValues (const std::vector<float>& v);
    static bool sameValues (const std::vector<float>& a, const std::vector<float>& b);
    void commitPending();
    void loadStateXml (const juce::String& xml);

    // autogain: compara la energía de entrada y de salida (media de ~2 s) y compensa la diferencia que mete el ecualizador
    std::atomic<float>* agParam = nullptr;
    double agPre = 0.0, agPost = 0.0, preBlockMs = 0.0;
    float agLast = 1.f;

    // lookahead (la señal se retrasa; los detectores de la dinámica ven la entrada sin retrasar) y anchura estéreo global
    static constexpr int kLaRing = 8192;
    std::array<std::array<float, kLaRing>, 2> laRing {};
    int laWrite = 0, laCur = 0; static constexpr int kLaFade = 512; int laFrom = 0, laSet = 0, laFadePos = kLaFade;   // el retardo cambia con un fundido cruzado de kLaFade muestras entre el valor anterior y el nuevo (sin clics y sin cambio de tono)
    int laApplied = 0, laSettle = 0;   // retardo que se oye ahora (sigue a laCur cuando el mando lleva ~0,15 s quieto)
    int laQuiet = 0; bool laReportPending = false;   // aviso de latencia al host con debounce
    std::atomic<int> laLatency { 0 };
    std::atomic<float> *laParam = nullptr, *widthParam = nullptr;
    float lastWidth = 1.f;
    void lookaheadDelay (juce::AudioBuffer<float>& main, int numCh, int start, int n);
    void applyWidth (juce::AudioBuffer<float>& main, int numCh, int total);
    void applyAutoGain (juce::AudioBuffer<float>& main, int numCh, int total, float outGain);

    // fase lineal
    void enterLinear (int quality);
    titq::LinearPhaseEngine lpEngine;
    bool linearActive = false;                       // solo se toca desde el hilo de audio (y prepareToPlay)
    std::atomic<double> tailSeconds { 0.0 };
    std::array<std::vector<float>, 2> soloRing;      // entrada retrasada para el solo en fase lineal
    int soloWrite = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TitQProcessor)
};
