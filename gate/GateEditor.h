#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "GateProcessor.h"

class ScEqView;

class GateEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit GateEditor (GateProcessor&);
    ~GateEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void setEmbedded (bool e) { embedded = e; repaint(); }   // dentro de TIT STRIPPER: el fondo lo pinta la ventana del strip
    bool embedded = false;

private:
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

    struct Laf : juce::LookAndFeel_V4
    {
        Laf();
        void drawLabel (juce::Graphics&, juce::Label&) override;
        void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    };

    struct Knob
    {
        juce::Slider s;
        juce::Label l;
        std::unique_ptr<SliderAtt> att;
    };

    void timerCallback() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    int curveNodeAt (juce::Point<float>) const;
    juce::Point<float> curveNodePos (int n) const;   // 0 = Threshold (arrastre horizontal), 1 = Range (arrastre vertical)
    float dbAtX (float x) const;
    float dbAtY (float y) const;
    void setGateParam (const char* id, float v);
    int curveNode = -1;
    juce::Rectangle<float> curveArea() const;
    juce::Rectangle<float> meterArea() const;

    GateProcessor& proc;
    Laf laf;
    juce::Image background;
    double scale = 1.0;

    static constexpr int kNumKnobs = 11;
    std::array<Knob, kNumKnobs> knobs;
    juce::ComboBox scSrcBox;
    juce::ToggleButton listenBtn { "SC Listen" };
    std::unique_ptr<ScEqView> eqView;
    juce::ToggleButton scEqBtn { "SC EQ On" };
    std::unique_ptr<ButtonAtt> scEqAtt;
    juce::Label scWarn;
    std::unique_ptr<ComboAtt> scSrcAtt;
    std::unique_ptr<ButtonAtt> listenAtt;

    float grShown = 0.f, inShown = -120.f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GateEditor)
};
