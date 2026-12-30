#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "TitSpectrum.h"

class TitCompProcessor : public juce::AudioProcessor
{
public:
    TitCompProcessor();
    ~TitCompProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "TIT COMP"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    // Carga un estado guardado (proyecto o preset) migrando los formatos antiguos: version < 3 tenia el Threshold de TIT MU invertido
    void loadStateXml (const juce::XmlElement& xml);
    std::unique_ptr<juce::XmlElement> currentStateXml() { auto st = apvts.copyState(); st.setProperty ("titVersion", 3, nullptr); return st.createXml(); }
    void setStateInformation (const void*, int) override;

    titq::BandSettings readBandSettings (int band, int page = 0) const;
    struct BandPtrs { std::atomic<float> *used = nullptr, *on = nullptr, *type = nullptr, *freq = nullptr, *gain = nullptr, *q = nullptr, *slope = nullptr; };
    std::atomic<float>* lsnPtr[4] { nullptr, nullptr, nullptr, nullptr };
    std::array<std::array<BandPtrs, titc::kNumBands>, titc::kNumPages> bandPtrs {};   // punteros a los parametros de cada banda (se buscan una vez: buscarlos por nombre en cada bloque de 32 muestras hacia lenta la exportacion)
    titc::Settings readSettings() const;          // ajustes efectivos (ya acotados a lo que permite cada modo); los usa tambien el grafico de rodilla

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<double> currentSampleRate { 44100.0 };
    double grDispFet = 0.0;                        // medidor de reduccion del FET (cae rapido con la entrada en silencio)
    std::atomic<float> grDb { 0.f };              // reducción de ganancia actual (dB, >= 0)
    std::atomic<float> inDb { -120.f }, outDb { -120.f };   // picos de entrada y salida (dBFS)
    std::atomic<bool> extScActive { false };
    std::atomic<bool> grIsBoost { false };        // modo UPWARD: grDb es un aumento de ganancia
    std::atomic<float> autoThrBase { 0.f };       // Auto Threshold: nivel medio de entrada (dB) que se suma al Threshold (0 con el interruptor apagado)
    std::atomic<float> autogainDb { 0.f };        // Autogain: correccion aplicada ahora (dB)
    std::atomic<int>  specViewMode { 1 };   // analizador: 0 = antes y despues (transparente), 1 = solo despues (por defecto)
    std::atomic<bool> specScOn { false };   // analizador: ver tambien la senal del sidechain externo
    titspec::StereoFeed analyzerSc;
    titspec::StereoFeed analyzerPre, analyzerPost;   // el motor calibrado (igual que TIT METER) corre en la interfaz

private:
    static constexpr int kChunk = 32;

    struct BandRt
    {
        titq::EqBand eq;
        titq::BandSettings last;
        double lastFs = 0.0;
        bool wasOn = false, active = false;
    };

    void setOversampling (int index);
    void updateLatency (int blockSamples = 0);
    void updateBands (double osFs);
    void processCore (juce::dsp::AudioBlock<float>& m, juce::dsp::AudioBlock<float>& sc,
                      const titc::Settings& s, bool listen, float mix, double lookMs);

    std::array<std::array<BandRt, titc::kNumBands>, titc::kNumPages> bands;   // paginas ST, L, R, M, S
    static constexpr int kRing = 1 << 16;
    std::array<std::vector<float>, 2> dryRing;   // entrada reciente (para el Mix general)
    int dryPos = 0; float lastGmix = 1.f; float lastInGain = 1.f;
    std::vector<float> lsnBuf;   // senal de la pagina del EQ que se escucha (L, R, M o S)
    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, 3> osMain, osSc;
    int currentOs = 0, osFactor = 1, lastLatency = -1, pendLat = -1, pendSamples = 0;
    double osLatency = 0.0;

    std::array<std::vector<float>, 2> delayBuf;
    int delayPos = 0;
    std::array<titc::Ballistics, 2> bal;
    std::array<titc::Timbre, 2> colorTimbre;
    titq::Biquad apHs, apHp, apEx1, apEx2;   // filtro del detector de AP TIT (Thrust): shelf de agudos + paso alto
    titq::Biquad muHp, muHp1;   // filtro de sidechain de TIT MU: 2o orden + 1er orden (medido en un compresor variable-mu de referencia)
    std::array<double, 2> det { 0.0, 0.0 };
    std::array<double, 2> optLpL { 0.0, 0.0 }, optLpH { 0.0, 0.0 }, optX1 { 0.0, 0.0 };   // TUBE TIT: filtros del detector (graves y agudos)
    std::array<double, 2> slRip { 0.0, 0.0 };   // SL TIT: parte rapida de la reduccion (el 3er armonico comprimiendo del original)
    std::array<double, 2> opRip { 0.0, 0.0 }, opRip2 { 0.0, 0.0 }, opRipS { 0.0, 0.0 }, xLp { 0.0, 0.0 }, allPk { 0.0, 0.0 }, allLp { 0.0, 0.0 }, onPk { 0.0, 0.0 }, onF { -90.0, -90.0 }, onS { -90.0, -90.0 };   // TUBE TIT: detector rapido (3er armonico comprimiendo)
    std::array<titc::PeakEst, 2> peakEst;

    juce::AudioBuffer<float> scBuf;
    float lastOutGain = 1.f, lastAutoGain = 1.f;
    double agIn = 0.0, agInPre = 0.0, agOut = 0.0, agDb = 0.0, autoBase = -30.0;   // Autogain / Auto Threshold: potencias medias suavizadas (~2 s)
    bool agSnap = false; int agFastLeft = 0;   // Autogain: proteccion tras cambiar de modo
    int lastMode = -1;   // para unificar el estado de la balistica al cambiar de modo (sin saltos)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TitCompProcessor)
};
