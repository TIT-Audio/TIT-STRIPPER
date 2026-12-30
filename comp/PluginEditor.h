#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

class TitCompEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit TitCompEditor (TitCompProcessor&);
    ~TitCompEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void setEmbedded (bool e) { embedded = e; repaint(); }   // dentro de TIT STRIPPER: el fondo lo pinta la ventana del strip
    bool embedded = false;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

    struct TitLaf : juce::LookAndFeel_V4
    {
        TitLaf();
        void drawLabel (juce::Graphics&, juce::Label&) override;
        void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
        void drawComboBox (juce::Graphics&, int w, int h, bool down, int, int, int, int, juce::ComboBox&) override;
        void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
        juce::Font getComboBoxFont (juce::ComboBox& b) override { return juce::Font (juce::FontOptions (b.getHeight() <= 20 ? (float) b.getHeight() * 0.62f : 15.f)); }
        juce::Font getTextButtonFont (juce::TextButton& b, int h) override { return juce::Font (juce::FontOptions (h <= 20 ? (float) h * 0.62f : juce::jmin (15.f, (float) h * 0.6f))); (void) b; }
    };

    // Slider cuyo recorrido (de tope a tope) se acota a [lo, hi]: el mando llega al tope justo en el primer y el ultimo valor reales del original
    struct LimitedSlider : juce::Slider
    {
        double lo = -1.0, hi = -1.0;    // hi <= lo: sin acotar
        int detent = 0;                 // 2: AP TIT Ratio, solo las 7 posiciones del original (1.5, 2, 3, 4, 6, 10, inf) repartidas por igual
        std::vector<double> steps;      // mandos de pasos fijos (VCA ataque/release/ratio, FET ratio...): el mando solo toma estos valores, sin pasos intermedios ni parpadeo
        bool limited() const noexcept { return hi > lo; }
        double snapStep (double v) const
        {
            double best = steps[0];
            for (double t : steps) if (std::abs (std::log (std::max (1.0e-9, v) / t)) < std::abs (std::log (std::max (1.0e-9, v) / best))) best = t;
            return best;
        }
        double valueToProportionOfLength (double v) override
        {
            if (detent == 2)
            {
                static const double ap[] = { 1.5, 2.0, 3.0, 4.0, 6.0, 10.0, 100.0 };
                int b = 0; for (int i = 1; i < 7; ++i) if (std::abs (v - ap[i]) < std::abs (v - ap[b])) b = i;
                return b / 6.0;
            }
            if (! steps.empty()) v = snapStep (v);
            if (! limited()) return juce::Slider::valueToProportionOfLength (v);
            const double pl = juce::Slider::valueToProportionOfLength (lo), ph = juce::Slider::valueToProportionOfLength (hi);
            return juce::jlimit (0.0, 1.0, (juce::Slider::valueToProportionOfLength (juce::jlimit (lo, hi, v)) - pl) / (ph - pl));
        }
        double proportionOfLengthToValue (double p) override
        {
            if (detent == 2) { static const double ap[] = { 1.5, 2.0, 3.0, 4.0, 6.0, 10.0, 100.0 }; return ap[juce::jlimit (0, 6, juce::roundToInt (p * 6.0))]; }
            if (! limited()) { const double v0 = juce::Slider::proportionOfLengthToValue (p); return steps.empty() ? v0 : snapStep (v0); }
            const double pl = juce::Slider::valueToProportionOfLength (lo), ph = juce::Slider::valueToProportionOfLength (hi);
            const double v = juce::jlimit (lo, hi, juce::Slider::proportionOfLengthToValue (pl + juce::jlimit (0.0, 1.0, p) * (ph - pl)));
            return steps.empty() ? v : snapStep (v);
        }
    };

    struct Knob
    {
        LimitedSlider s;
        juce::Label l;
        std::unique_ptr<SliderAtt> att;
    };

    void timerCallback() override;
    void selectBand (int b);
    void updateEnabledStates();
    void applyModePreset (int mode);
    void enforceModeLimits();
    void configureSlots (int mode);
    void layoutKnobs();
    static juce::File presetDir();
    void refreshPresets();
    void loadPreset (const juce::String& name);
    void askSavePreset();
    void savePreset (const juce::String& name);
    void showPresetMenu();

    bool isBandUsed (int b) const;
    bool isBandOn (int b) const;
    int  firstFreeBand() const;
    float dbRange() const;
    void setParam (const juce::String& id, float realValue);
    void setParamGesture (const juce::String& id, float realValue);
    void toggleParam (const juce::String& id);
    void resetBandParams (int b);
    int  createBand (float freq, float gainDb, int typeIndex, float slope);
    int  createBandAt (juce::Point<float> pos);
    void deleteBand (int b);

    juce::Rectangle<float> displayArea() const;      // mitad izquierda: EQ del sidechain
    juce::Rectangle<float> kneeArea() const;         // mitad derecha: curva de compresion (rodilla)
    void paintKnee (juce::Graphics&);
    juce::Rectangle<float> kneePlot() const;
    juce::Point<float> kneeToXY (float inDb, float outDb) const;
    juce::Point<float> kneeFromXY (juce::Point<float>) const;
    void kneeHandles (std::array<juce::Point<float>, 4>& pos, std::array<bool, 4>& avail) const;
    void snapshotTick();
    juce::String snapState() const;
    void restoreState (const juce::String&);
    void undo(); void redo(); void toggleAB();
    juce::Rectangle<float> meterArea() const;
    float freqToX (float f) const;
    float xToFreq (float x) const;
    float dbToY (float db) const;
    float yToDb (float y) const;
    bool nodeDraggableInGain (int type) const { return type != titq::LowCut && type != titq::HighCut; }
    juce::Point<float> nodePosition (int b) const;
    int findNode (juce::Point<float> p) const;
    void buildSpectrumPaths (const titspec::StereoSpectrum& sp, juce::Path& line, juce::Path& fill) const;

    TitCompProcessor& proc;
    TitLaf laf;
    juce::Image background;
    double scale = 1.0;
    double viewFs = 44100.0;

    juce::ComboBox osBox, modeBox, scSrcBox, dbBox, typeBox, presetBox, msBox;
    juce::TextButton savePresetBtn { "Save" }, presetMenuBtn { "..." };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ToggleButton listenBtn { "SC Listen" }, onBtn { "On" }, autoBtn { "Auto" }, autoGainBtn { "Autogain" }, autoThrBtn { "Auto Thr" }, fastBtn { "Fast Attack" }, allBtn { "ALL" }, optLimBtn { "Limit" }, oldBtn { "Type Old" };
    juce::TextButton kneeBtn { "Knee Hard" }, loudBtn { "Thrust Med" };
    juce::TextButton abBtn { "A" }, undoBtn { "<" }, redoBtn { ">" };
    juce::TextButton deleteBtn { "Delete" };
    juce::Label scWarn;
    std::unique_ptr<ComboAtt> osAtt, modeAtt, scSrcAtt, dbAtt, typeAtt, msAtt;
    std::unique_ptr<ButtonAtt> listenAtt, onAtt, autoAtt, autoGainAtt, autoThrAtt, fastAtt, allAtt, optLimAtt, oldAtt;

    int selected = 0;
    float slopeWheelAcc = 0.f;   // acumulador de la rueda del raton sobre el EQ (cambia el slope de la banda)
    int page = 0;   // pagina del EQ del sidechain: 0 ST (L+R), 1 L, 2 R, 3 M, 4 S
    juce::String pid (int band, const char* name) const { return titc::pidp (page, band, name); }
    void setPage (int p);
    juce::Slider eqMixKnob, eqInKnob;
    juce::ToggleButton eqLsnBtn { "Listen" };
    std::unique_ptr<SliderAtt> eqMixAtt, eqInAtt;
    std::unique_ptr<ButtonAtt> eqLsnAtt;
    std::array<juce::TextButton, titc::kNumBands> bandButtons;

    enum { kThr, kRatio, kKnee, kAttack, kRelease, kHold, kLook, kRange, kLink, kMix, kOut, kFreq, kGain, kQ, kSlope, kNumKnobs };
    std::array<Knob, kNumKnobs> knobs;

    std::array<titq::EqBand, titc::kNumBands> viewBands;
    int dragBand = -1;
    int lastModeSeen = -1;
    juce::uint32 lastCreateMs = 0;
    float grShown = 0.f, inShown = -120.f, outShown = -120.f;
    int slotMode = -1, slotCount = 8, prevMode = -1;
    unsigned visMask = 0;
    int kneeHandle = -1;                          // asa del grafico de rodilla que se esta arrastrando (0 umbral, 1 rodilla, 2 ratio)
    std::vector<juce::String> history; int histPos = 0; juce::String pendingSnap;
    juce::String abState[2]; int abCur = 0;

    titspec::StereoSpectrum specPre, specPost, specSc; double specFs = 0;
    juce::Colour anaCol { 0xffff2e9a }; bool anaCustom = false; int anaAlphaPct = 65;   // color y opacidad del analizador (menu de ajustes, como TIT METER)
    void saveViewCfg();
    bool specFft = true;                         // FFT (curva) o barritas (RTA), como en TIT METER; se recuerda entre sesiones
    juce::TextButton specModeBtn { "FFT" };
    int tick = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TitCompEditor)
};
