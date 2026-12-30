#include "PluginEditor.h"
#include "TitLang.h"
#include <BinaryData.h>

using namespace titc;

static const juce::Colour kPink  (0xffff2e9a);
static const juce::Colour kPink2 (0xffff7ac0);
static const char* kKnobIds[]   = { "thr", "ratio", "knee", "attack", "release", "hold", "look", "range", "link", "mix", "out", "freq", "gain", "q", "slope" };
static juce::String tr (const char* es, const char* en) { return titlang::tr (es, en); }
static const char* kKnobNames[] = { "Threshold", "Ratio", "Knee", "Attack", "Release", "Hold", "Lookahead", "Range", "Link", "Mix", "Out",
                                    "EQ Freq", "EQ Gain", "EQ Q", "EQ Slope" };

static const float kFreqLabels[] = { 20.f, 40.f, 60.f, 80.f, 100.f, 200.f, 300.f, 400.f, 500.f, 600.f, 700.f, 800.f, 900.f,
                                     1000.f, 2000.f, 3000.f, 4000.f, 5000.f, 6000.f, 7000.f, 8000.f, 9000.f, 10000.f, 20000.f, 21000.f };
static const int kNumFreqLabels = (int) (sizeof (kFreqLabels) / sizeof (float));
static const float kMaxFreq = 21000.f;

static juce::String fmtFreq (float f)
{
    return f >= 1000.f ? juce::String ((int) std::lround (f / 1000.f)) + "k" : juce::String ((int) std::lround (f));
}
static juce::String fmtDb (float db)
{
    const juce::String num = juce::String (std::abs (db), std::abs (db) == std::floor (std::abs (db)) ? 0 : 1);
    return db > 0.f ? "+" + num : (db < 0.f ? "-" + num : num);
}

// Rótulos y botones: caja casi transparente, borde rosa fino y letra clara con sombra suave (se ve el fondo y se lee bien)
void TitCompEditor::TitLaf::drawLabel (juce::Graphics& g, juce::Label& l)
{
    g.fillAll (l.findColour (juce::Label::backgroundColourId).withAlpha (0.f));
    if (l.isBeingEdited()) return;
    const auto b = l.getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (juce::Colour (0xff10040b).withAlpha (0.30f));
    g.fillRoundedRectangle (b, 4.f);
    g.setColour (kPink.withAlpha (0.55f));
    g.drawRoundedRectangle (b, 4.f, 1.f);
    const auto area = l.getLocalBounds().reduced (3, 0);
    g.setFont (getLabelFont (l).boldened());
    g.setColour (juce::Colours::black.withAlpha (0.85f));
    g.drawFittedText (l.getText(), area.translated (1, 1), l.getJustificationType(), 1, l.getMinimumHorizontalScale());
    g.setColour (juce::Colour (0xfffff0f8));
    g.drawFittedText (l.getText(), area, l.getJustificationType(), 1, l.getMinimumHorizontalScale());
}

void TitCompEditor::TitLaf::drawToggleButton (juce::Graphics& g, juce::ToggleButton& btn, bool highlighted, bool)
{
    const auto b = btn.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = btn.getToggleState();
    g.setColour (juce::Colour (0xff10040b).withAlpha (highlighted ? 0.42f : 0.30f));
    g.fillRoundedRectangle (b, 4.f);
    g.setColour (kPink.withAlpha (on ? 0.95f : 0.55f));
    g.drawRoundedRectangle (b, 4.f, 1.f);
    const float s = juce::jmin (16.f, b.getHeight() - 8.f);
    const juce::Rectangle<float> box (b.getX() + 6.f, b.getCentreY() - s * 0.5f, s, s);
    g.setColour (kPink2);
    g.drawRoundedRectangle (box, 3.f, 1.5f);
    if (on) { g.setColour (kPink); g.fillRoundedRectangle (box.reduced (3.f), 2.f); }
    const auto area = juce::Rectangle<int> ((int) (box.getRight() + 6.f), 0, juce::jmax (0, (int) (b.getRight() - box.getRight() - 8.f)), btn.getHeight());
    g.setFont (juce::Font (juce::FontOptions (b.getHeight() * 0.5f, juce::Font::bold)));
    g.setColour (juce::Colours::black.withAlpha (0.85f));
    g.drawFittedText (btn.getButtonText(), area.translated (1, 1), juce::Justification::centredLeft, 1);
    g.setColour (juce::Colour (0xfffff0f8));
    g.drawFittedText (btn.getButtonText(), area, juce::Justification::centredLeft, 1);
}

void TitCompEditor::TitLaf::drawComboBox (juce::Graphics& g, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox& box)
{
    if (! (bool) box.getProperties().getWithDefault ("noArrow", false)) { juce::LookAndFeel_V4::drawComboBox (g, w, h, down, bx, by, bw, bh, box); return; }
    const auto r = juce::Rectangle<float> (0.f, 0.f, (float) w, (float) h).reduced (0.5f);
    g.setColour (box.findColour (juce::ComboBox::backgroundColourId)); g.fillRoundedRectangle (r, 3.f);
    g.setColour (box.findColour (juce::ComboBox::outlineColourId)); g.drawRoundedRectangle (r, 3.f, 1.f);
}
void TitCompEditor::TitLaf::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    if ((bool) box.getProperties().getWithDefault ("noArrow", false)) { label.setBounds (1, 1, box.getWidth() - 2, box.getHeight() - 2); label.setJustificationType (juce::Justification::centred); label.setFont (getComboBoxFont (box)); }
    else juce::LookAndFeel_V4::positionComboBoxText (box, label);
}

TitCompEditor::TitLaf::TitLaf()
{
    const auto dark = juce::Colour (0xff14060f);
    setColour (juce::ResizableWindow::backgroundColourId, juce::Colour (0xff1b0a14));
    setColour (juce::Slider::rotarySliderFillColourId, kPink);
    setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff4a1530));
    setColour (juce::Slider::thumbColourId, kPink2);
    setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, juce::Colour (0xfffff0f8));
    setColour (juce::ComboBox::backgroundColourId, dark.withAlpha (0.62f));
    setColour (juce::ComboBox::textColourId, juce::Colours::white);
    setColour (juce::ComboBox::outlineColourId, kPink);
    setColour (juce::ComboBox::arrowColourId, kPink);
    setColour (juce::PopupMenu::backgroundColourId, dark);
    setColour (juce::PopupMenu::textColourId, juce::Colours::white);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, kPink);
    setColour (juce::TextButton::buttonColourId, dark);
    setColour (juce::TextButton::buttonOnColourId, kPink);
    setColour (juce::TextButton::textColourOffId, kPink2);
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
}

TitCompEditor::TitCompEditor (TitCompProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&laf);
    setWantsKeyboardFocus (true);
    background = juce::ImageCache::getFromMemory (BinaryData::background_jpg, BinaryData::background_jpgSize);

    osBox.addItemList (juce::StringArray { "OS: Off", "OS: 2x", "OS: 4x", "OS: 8x" }, 1);
    modeBox.addItemList (modeNames(), 1);
    scSrcBox.addItemList (juce::StringArray { tr ("SC: Interno", "SC: Internal"), tr ("SC: Externo", "SC: External") }, 1);
    msBox.addItemList (juce::StringArray { "ST", "L", "R", "M", "S" }, 1);   // paginas del EQ del sidechain
    msBox.setSelectedId (1, juce::dontSendNotification);
    msBox.setTooltip (tr ("Pagina del EQ: ST = L y R juntos, L, R, Mid o Side por separado", "EQ page: ST = L and R together, or L, R, Mid, Side on their own"));
    msBox.onChange = [this] { setPage (msBox.getSelectedId() - 1); };
    addAndMakeVisible (msBox);
    eqMixKnob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    eqMixKnob.setMouseDragSensitivity (600);
    eqMixKnob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    eqMixKnob.setPopupDisplayEnabled (true, true, this);
    eqMixKnob.setTooltip (tr ("Mix general: 0% = senal sin pasar por TIT COMP, 100% = solo la senal procesada", "Overall mix: 0% = signal bypassing TIT COMP, 100% = processed signal only"));
    addAndMakeVisible (eqMixKnob);
    eqInKnob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    eqInKnob.setMouseDragSensitivity (600);
    eqInKnob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    eqInKnob.setPopupDisplayEnabled (true, true, this);
    eqInKnob.setDoubleClickReturnValue (true, 0.0);
    eqInKnob.setTooltip (tr ("Input: sube o baja la senal que entra al compresor (-20 a +20 dB; 0 = sin cambio, en el centro). Tambien se oye con el Mix general al 0 % (como un fader de entrada)", "Input: raises or lowers the signal going into the compressor (-20 to +20 dB; 0 = unchanged, at the centre). It is also heard with the overall Mix at 0% (like an input fader)"));
    addAndMakeVisible (eqInKnob);
    eqLsnBtn.setTooltip (tr ("Escuchar lo que pasa en esta pagina (L, R, M o S) tras su EQ", "Listen to this page (L, R, M or S) after its EQ"));
    addAndMakeVisible (eqLsnBtn);
    {
        dbBox.getProperties().set ("noArrow", true);
        for (int v = 3; v <= 12; ++v) dbBox.addItem (juce::String (v), v - 2);
    }
    for (auto* c : { &osBox, &modeBox, &scSrcBox, &typeBox, &presetBox }) addAndMakeVisible (*c);   // dbBox ya no se ve: el rango de la grafica se elige en el menu de ajustes
    addAndMakeVisible (savePresetBtn);
    presetBox.setTextWhenNothingSelected ("Presets");
    presetBox.onChange = [this]
    {
        const auto name = presetBox.getText();
        if (presetBox.getSelectedId() > 0) loadPreset (name);
        presetBox.setSelectedId (0, juce::dontSendNotification);
        presetBox.setText ("", juce::dontSendNotification);
    };
    savePresetBtn.onClick = [this] { askSavePreset(); };
    addAndMakeVisible (presetMenuBtn);
    presetMenuBtn.onClick = [this] { showPresetMenu(); };
    refreshPresets();
    addAndMakeVisible (listenBtn); addAndMakeVisible (autoGainBtn); addAndMakeVisible (autoThrBtn); addAndMakeVisible (autoBtn); addAndMakeVisible (onBtn); addAndMakeVisible (deleteBtn);
    addChildComponent (fastBtn); addChildComponent (allBtn); addChildComponent (optLimBtn); addChildComponent (loudBtn); addChildComponent (oldBtn); addChildComponent (kneeBtn);
    kneeBtn.onClick = [this] { const int k = (juce::roundToInt (proc.apvts.getRawParameterValue ("apknee")->load()) + 1) % 3; setParamGesture ("apknee", (float) k); };
    loudBtn.onClick = [this] { const int k = (juce::roundToInt (proc.apvts.getRawParameterValue ("apthrust")->load()) + 1) % 3; setParamGesture ("apthrust", (float) k); };
    autoGainBtn.setTooltip (tr ("Autogain: iguala el nivel de salida al de entrada", "Autogain: matches the output level to the input level"));
    autoThrBtn.setTooltip (tr ("Auto Thr: el Threshold se mide respecto al nivel medio de la senal", "Auto Thr: the Threshold is relative to the average signal level"));
    for (auto* b : { &abBtn, &undoBtn, &redoBtn }) addAndMakeVisible (*b);
    abBtn.setTooltip (tr ("A/B: alterna entre dos ajustes", "A/B: switch between two settings"));
    undoBtn.setTooltip (tr ("Deshacer", "Undo")); redoBtn.setTooltip (tr ("Rehacer", "Redo"));
    abBtn.onClick = [this] { toggleAB(); };
    undoBtn.onClick = [this] { undo(); };
    redoBtn.onClick = [this] { redo(); };
    typeBox.addItemList (typeNames(), 1);

    osAtt     = std::make_unique<ComboAtt>  (proc.apvts, "os", osBox);
    modeAtt   = std::make_unique<ComboAtt>  (proc.apvts, "mode", modeBox);
    scSrcAtt  = std::make_unique<ComboAtt>  (proc.apvts, "scsrc", scSrcBox);
    eqMixAtt  = std::make_unique<SliderAtt> (proc.apvts, "gmix", eqMixKnob);
    eqInAtt   = std::make_unique<SliderAtt> (proc.apvts, "gin", eqInKnob);
    dbAtt     = std::make_unique<ComboAtt>  (proc.apvts, "dbrange", dbBox);
    listenAtt = std::make_unique<ButtonAtt> (proc.apvts, "sclisten", listenBtn);
    autoAtt   = std::make_unique<ButtonAtt> (proc.apvts, "autorel", autoBtn);
    autoGainAtt = std::make_unique<ButtonAtt> (proc.apvts, "autogain", autoGainBtn);
    autoThrAtt  = std::make_unique<ButtonAtt> (proc.apvts, "autothr", autoThrBtn);
    fastAtt     = std::make_unique<ButtonAtt> (proc.apvts, "slfast", fastBtn);
    allAtt      = std::make_unique<ButtonAtt> (proc.apvts, "fetall", allBtn);
    optLimAtt   = std::make_unique<ButtonAtt> (proc.apvts, "optlimit", optLimBtn);
    oldAtt      = std::make_unique<ButtonAtt> (proc.apvts, "apold", oldBtn);

    deleteBtn.onClick = [this] { deleteBand (selected); };

    scWarn.setText (tr ("No hay entrada de sidechain externo conectada", "No external sidechain input connected"), juce::dontSendNotification);
    scWarn.setColour (juce::Label::textColourId, juce::Colour (0xffffb040));
    scWarn.setJustificationType (juce::Justification::centred);
    addChildComponent (scWarn);

    for (int i = 0; i < titc::kNumBands; ++i)
    {
        auto& b = bandButtons[(size_t) i];
        b.setButtonText (juce::String (i + 1));
        b.setClickingTogglesState (true);
        b.setRadioGroupId (1001);
        b.onClick = [this, i] { selectBand (i); };
        addAndMakeVisible (b);
    }
    bandButtons[0].setToggleState (true, juce::dontSendNotification);

    for (int i = 0; i < kNumKnobs; ++i)
    {
        auto& k = knobs[(size_t) i];
        k.s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.s.setMouseDragSensitivity (600);   // arrastre mas fino y gradual (por defecto 250 px para el recorrido completo): la ruleta se mueve sin saltos
        k.s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 84, 16);
        addAndMakeVisible (k.s);
        k.l.setText (kKnobNames[i], juce::dontSendNotification);
        k.l.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (k.l);
        if (i >= kLink && i <= kOut)   // link, mix y out se enlazan una vez; los 8 primeros cambian con el modo y los del EQ con la banda
            k.att = std::make_unique<SliderAtt> (proc.apvts, kKnobIds[i], k.s);
    }

    lastModeSeen = prevMode = (int) std::lround (proc.apvts.getRawParameterValue ("mode")->load());
    configureSlots (lastModeSeen);
    history.push_back (snapState()); histPos = 0;
    eqLsnBtn.onClick = [this]   // solo una escucha de pagina a la vez
    {
        if (page <= 0) return;
        static const char* lid[] = { "", "lsn_l", "lsn_r", "lsn_m", "lsn_s" };
        if (eqLsnBtn.getToggleState()) for (int k = 1; k < titc::kNumPages; ++k) if (k != page) setParamGesture (lid[k], 0.f);
    };
    setPage (0);

    setResizable (true, true);
    setResizeLimits (880, 491, 1376, 768);
    getConstrainer()->setFixedAspectRatio (1376.0 / 768.0);
    setSize (1100, 614);
    {   // analizador: FFT (curva) o barritas (RTA); la eleccion se recuerda
        const auto f = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("TIT Audio").getChildFile ("TITSTRIPPER_analyzer.txt");
        specFft = ! (f.existsAsFile() && f.loadFileAsString().trim() == "bars");
        specModeBtn.setButtonText (specFft ? "FFT" : "RTA"); specModeBtn.setTooltip (tr ("Analizador: FFT (curva) o RTA (barritas)", "Analyzer: FFT (curve) or RTA (bars)"));
        specModeBtn.onClick = [this, f] { specFft = ! specFft; specModeBtn.setButtonText (specFft ? "FFT" : "RTA"); f.getParentDirectory().createDirectory(); f.replaceWithText (specFft ? "fft" : "bars"); repaint(); };
        // el boton FFT/RTA ya no se ve: se elige en el menu de ajustes
        const auto vf = f.getSiblingFile ("TITCOMP_analyzer_view.txt");   // que se ve en el analizador: "pre=0/1" (antes de la compresion) y "sc=0/1" (sidechain externo)
        const auto vt = vf.existsAsFile() ? vf.loadFileAsString() : juce::String();
        proc.specViewMode.store (vt.contains ("pre=1") ? 0 : 1);
        proc.specScOn.store (vt.contains ("sc=1"));
        for (auto& l : juce::StringArray::fromLines (vt))
        {
            if (l.startsWith ("col="))   { anaCol = juce::Colour ((juce::uint32) l.substring (4).getHexValue64()).withAlpha ((juce::uint8) 255); anaCustom = true; }
            if (l.startsWith ("alpha=")) anaAlphaPct = juce::jlimit (5, 100, l.substring (6).getIntValue());
        }
    }
    startTimerHz (60);
}

TitCompEditor::~TitCompEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void TitCompEditor::selectBand (int b)
{
    selected = b;
    bandButtons[(size_t) b].setToggleState (true, juce::dontSendNotification);
    typeAtt.reset(); onAtt.reset();
    typeAtt = std::make_unique<ComboAtt>  (proc.apvts, pid (b, "type"), typeBox);
    onAtt   = std::make_unique<ButtonAtt> (proc.apvts, pid (b, "on"), onBtn);
    for (int i = kFreq; i < kNumKnobs; ++i)
    {
        knobs[(size_t) i].att.reset();
        knobs[(size_t) i].att = std::make_unique<SliderAtt> (proc.apvts, pid (b, kKnobIds[i]), knobs[(size_t) i].s);
    }
    updateEnabledStates();
    repaint();
}

void TitCompEditor::setPage (int p)
{
    static const char* lid[] = { "", "lsn_l", "lsn_r", "lsn_m", "lsn_s" };
    const int newPage = juce::jlimit (0, titc::kNumPages - 1, p);
    const bool followLsn = page > 0 && newPage != page && proc.apvts.getRawParameterValue (lid[page])->load() > 0.5f;
    eqLsnAtt.reset();
    if (followLsn) { setParamGesture (lid[page], 0.f); if (newPage > 0) setParamGesture (lid[newPage], 1.f); }   // la escucha activa se va con la pagina elegida
    page = newPage;
    msBox.setSelectedId (page + 1, juce::dontSendNotification);
    if (page > 0)
    {
        eqLsnAtt = std::make_unique<ButtonAtt> (proc.apvts, lid[page], eqLsnBtn);
    }
    else eqLsnBtn.setToggleState (false, juce::dontSendNotification);
    eqLsnBtn.setEnabled (page > 0); eqLsnBtn.setVisible (page > 0);   // sin uso desaparece (no se atenua)
    int b = 0;
    for (int i = 0; i < titc::kNumBands; ++i) if (isBandUsed (i)) { b = i; break; }
    selectBand (b);
}

void TitCompEditor::updateEnabledStates()
{
    const bool used = isBandUsed (selected);
    const int type = (int) std::lround (proc.apvts.getRawParameterValue (pid (selected, "type"))->load());
    const bool isCut = (type == titq::LowCut || type == titq::HighCut);
    auto en = [] (juce::Component& c, bool e) { c.setEnabled (e); c.setVisible (e); };   // lo que no se usa desaparece (no se atenua)
    auto enK = [&en] (Knob& k, bool e) { en (k.s, e); en (k.l, e); };

    en (typeBox, used); en (onBtn, used); en (deleteBtn, used);
    enK (knobs[kFreq], used);
    enK (knobs[kGain], used && ! isCut);
    enK (knobs[kQ],    used && (type == titq::Bell || type == titq::LowShelf || type == titq::HighShelf || type == titq::TiltShelf));
    enK (knobs[kSlope], used && (type == titq::LowShelf || type == titq::HighShelf || isCut));

    const bool extSel = proc.apvts.getRawParameterValue ("scsrc")->load() > 0.5f;
    scWarn.setVisible (extSel && ! proc.extScActive.load());
    for (int b = 0; b < titc::kNumBands; ++b)
        bandButtons[(size_t) b].setVisible (isBandUsed (b));   // las bandas sin crear no se ven; se crean haciendo clic en el grafico
}

bool TitCompEditor::isBandUsed (int b) const { return proc.apvts.getRawParameterValue (pid (b, "used"))->load() > 0.5f; }
bool TitCompEditor::isBandOn (int b) const   { return isBandUsed (b) && proc.apvts.getRawParameterValue (pid (b, "on"))->load() > 0.5f; }
int TitCompEditor::firstFreeBand() const
{
    for (int b = 0; b < titc::kNumBands; ++b) if (! isBandUsed (b)) return b;
    return -1;
}
float TitCompEditor::dbRange() const { return 3.f + (float) std::lround (proc.apvts.getRawParameterValue ("dbrange")->load()); }

void TitCompEditor::setParam (const juce::String& id, float v)
{
    if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v));
}
void TitCompEditor::setParamGesture (const juce::String& id, float v)
{
    if (auto* p = proc.apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (v));
        p->endChangeGesture();
    }
}
void TitCompEditor::toggleParam (const juce::String& id)
{
    if (auto* p = proc.apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.f : 1.f);
        p->endChangeGesture();
    }
}

void TitCompEditor::resetBandParams (int b)
{
    static const char* ids[] = { "on", "type", "freq", "gain", "q", "slope", "used" };
    for (auto* id : ids)
        if (auto* p = proc.apvts.getParameter (pid (b, id)))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->getDefaultValue());
            p->endChangeGesture();
        }
}

int TitCompEditor::createBand (float freq, float gainDb, int typeIndex, float slope)
{
    const int b = firstFreeBand();
    if (b < 0) return -1;
    resetBandParams (b);
    setParamGesture (pid (b, "type"), (float) typeIndex);
    setParamGesture (pid (b, "freq"), freq);
    setParamGesture (pid (b, "gain"), gainDb);
    setParamGesture (pid (b, "slope"), slope);
    setParamGesture (pid (b, "on"), 1.f);
    setParamGesture (pid (b, "used"), 1.f);
    selectBand (b);
    return b;
}

int TitCompEditor::createBandAt (juce::Point<float> pos)
{
    const float f = xToFreq (pos.x);
    if (f >= 20.f && f <= 35.f)        return createBand (f, 0.f, titq::LowCut, 12.f);     // graves -> Low Cut
    if (f >= 17000.f && f <= 21000.f)  return createBand (f, 0.f, titq::HighCut, 12.f);    // agudos -> High Cut
    return createBand (f, yToDb (pos.y), titq::Bell, 12.f);
}

void TitCompEditor::deleteBand (int b)
{
    if (! isBandUsed (b)) return;
    resetBandParams (b);
    updateEnabledStates();
}

// Al elegir un modo se cargan sus valores de partida (después se pueden mover)
void TitCompEditor::applyModePreset (int mode)
{
    struct P { double ratio, knee, attack, release, hold; };
    static const P presets[NumModes] = {
        { 4.0,  6.0, 10.0,  120.0, 0.0 },   // Clean (no se toca)
        { 4.0,  4.0,  3.0,  300.0, 0.0 },   // VCA TIT (rodilla ~4 dB medida)
        { 4.0,  3.0,  0.02,  50.0, 0.0 },   // FET TIT (arranque: ataque y release al minimo)
        { 4.0,  3.0,  0.02,  50.0, 0.0 },   // FET TIT B (arranque: ataque y release al minimo)
        { 3.0, 12.0, 10.0, 1500.0, 0.0 },   // OP TIT
        { 6.5, 9.0,  1.5,  100.0, 0.0 },   // FAIR TIT (variable-mu medido)
        { 2.0, 20.0, 1.0,  500.0, 0.0 },   // TIT MU
        { 4.0,  0.0, 16.0, 100.0, 0.0 },   // DXX TIT
        { 4.0,  0.0, 10.0, 120.0, 0.0 },   // TIT DIGITAL (rodilla infinita fija)
        { 2.0, 10.0, 10.0, 200.0, 0.0 },   // UPWARD TIT
        { 4.0,  0.0, 44.0, 600.0, 0.0 },   // SL TIT (el ataque lo da Fast Attack)
        { 4.0,  0.0,  1.0, 200.0, 0.0 }    // AP TIT
    };
    if (mode < Clean || mode >= NumModes) return;
    setParamGesture ("out", 0.f);
    if (prevMode == UP && mode != UP) setParamGesture ("range", 60.f);   // el Range de UPWARD (aumento maximo) no se arrastra a los otros modos
    if (mode == Clean || mode == DIG) { setParamGesture ("thr", -18.f); if (mode == DIG) { setParamGesture ("dknee", 6.f); setParamGesture ("ratio", 4.f); setParamGesture ("attack", 10.f); setParamGesture ("release", 120.f); } return; }
    if (mode == VCA)  setParamGesture ("thr", 15.f);
    if (mode == FET || mode == FETB) { setParamGesture ("fin", 2.6f); setParamGesture ("fout", 32.2f); }
    if (mode == OPTO) { setParamGesture ("pr", 32.5f); setParamGesture ("gain", 30.8f); setParamGesture ("optlimit", 0.f); }
    if (mode == MU) { setParamGesture ("mutrim", 0.f); setParamGesture ("muthr", 10.f); setParamGesture ("muatt", 3.f); setParamGesture ("murec", 3.f);
                      setParamGesture ("mumk", 0.f); setParamGesture ("mufilt", 0.f); setParamGesture ("mix", 100.f); setParamGesture ("link", 100.f); }
    if (mode == DXX) { setParamGesture ("thr", -8.7f); setParamGesture ("dxcomp", 4.f); setParamGesture ("mix", 100.f); }
    if (mode == VARI) { setParamGesture ("vin", 16.f); setParamGesture ("vthr", 0.f); setParamGesture ("mix", 100.f); }
    if (mode == UP) { setParamGesture ("thr", -40.f); setParamGesture ("range", 12.f); setParamGesture ("mix", 100.f); setParamGesture ("link", 100.f); }
    if (mode == AP) { setParamGesture ("apthr", 10.f); setParamGesture ("apratio", 4.f); setParamGesture ("apknee", 0.f); setParamGesture ("apthrust", 0.f); setParamGesture ("apold", 0.f); }
    if (mode == SL) { setParamGesture ("slthr", 10.f); setParamGesture ("slratio", 4.f); setParamGesture ("slfast", 0.f); }
    if (mode == FET || mode == FETB) setParamGesture ("fetall", 0.f);
    const auto& p = presets[mode];
    setParamGesture ("ratio",   (float) p.ratio);
    setParamGesture ("knee",    (float) p.knee);
    setParamGesture ("attack",  (float) p.attack);
    setParamGesture ("release", (float) p.release);
    setParamGesture ("hold",    (float) p.hold);
    if (mode == AP) { setParamGesture ("attack", 30.f); setParamGesture ("release", 100.f); }   // arranque de AP TIT: Attack 30 ms, Release 0.1 s
    if (mode == VCA) { setParamGesture ("attack", 30.f); setParamGesture ("release", 100.f); }   // arranque de VCA TIT: Attack 30 ms, Release 0.1 s
    if (mode == SL) setParamGesture ("release", 100.f);                                       // arranque de SL TIT: Release 0.1 s
}

// Mandos visibles de cada modo (los de cada compresor original) y su texto
struct SlotSpec { const char* id; const char* label; int fmt; };
static std::vector<SlotSpec> slotSpecs (int mode)
{
    switch (mode)
    {
        case VCA:  return { { "thr", "Threshold", 0 }, { "ratio", "Ratio", 6 }, { "attack", "Attack", 0 }, { "release", "Release", 5 }, { "out", "Make-up", 0 }, { "mix", "Mix", 0 } };
        case FET:
        case FETB: return { { "fin", "Input", 0 }, { "fout", "Output", 0 }, { "attack", "Attack", 1 }, { "release", "Release", 2 }, { "ratio", "Ratio", 6 } };
        case OPTO: return { { "pr", "Peak Reduction", 0 }, { "gain", "Gain", 0 } };
        case VARI: return { { "vin", "Input Gain", 0 }, { "vthr", "Threshold", 0 }, { "release", "Time Constant", 3 }, { "out", "Output", 0 }, { "mix", "Mix", 0 } };
        case MU:   return { { "mutrim", "Input Trim", 0 }, { "muthr", "Threshold", 0 }, { "muatt", "Attack", 7 }, { "murec", "Recovery", 8 },
                            { "mumk", "Make Up", 0 }, { "mufilt", "Filter", 0 }, { "mix", "Mix", 0 }, { "link", "Stereo Link", 0 } };
        case DXX:  return { { "thr", "Threshold", 0 }, { "dxcomp", "Compression", 9 }, { "out", "Output Gain", 0 }, { "mix", "Mix", 0 } };
        case AP:   return { { "apthr", "Threshold", 0 }, { "attack", "Attack", 0 }, { "apratio", "Ratio", 9 }, { "release", "Release", 5 }, { "out", "Output", 0 } };
        case SL:   return { { "slthr", "Threshold", 0 }, { "slratio", "Ratio", 9 }, { "release", "Release", 5 }, { "out", "Make Up", 0 } };
        case UP:   return { { "thr", "Threshold", 0 }, { "ratio", "Ratio", 0 }, { "knee", "Knee", 0 }, { "attack", "Attack", 0 },
                            { "release", "Release", 0 }, { "hold", "Hold", 0 }, { "look", "Lookahead", 0 }, { "range", "Max Boost", 0 } };
        case DIG:  return { { "thr", "Threshold", 0 }, { "ratio", "Ratio", 0 }, { "dknee", "Knee", 10 }, { "attack", "Attack", 0 }, { "release", "Release", 0 }, { "hold", "Hold", 0 },
                            { "look", "Lookahead", 0 }, { "range", "Range", 0 } };
        default:   return { { "thr", "Threshold", 0 }, { "ratio", "Ratio", 0 }, { "knee", "Knee", 0 }, { "attack", "Attack", 0 },
                            { "release", "Release", 0 }, { "hold", "Hold", 0 }, { "look", "Lookahead", 0 }, { "range", "Range", 0 } };
    }
}

void TitCompEditor::configureSlots (int mode)
{
    slotMode = mode;
    const auto specs = slotSpecs (mode);
    slotCount = (int) specs.size();
    static const double tc[] = { 100.0, 200.0, 800.0, 1100.0, 1500.0, 2500.0 };
    for (int i = 0; i < 8; ++i)
    {
        auto& k = knobs[(size_t) i];
        k.att.reset();
        k.s.textFromValueFunction = nullptr;
        k.s.valueFromTextFunction = nullptr;
        if (i >= slotCount) { k.s.setVisible (false); k.l.setVisible (false); continue; }
        const auto& sp = specs[(size_t) i];
        k.att = std::make_unique<SliderAtt> (proc.apvts, sp.id, k.s);
        k.l.setText (sp.label, juce::dontSendNotification);
        k.s.setVisible (true); k.l.setVisible (true);
        k.s.setTextBoxIsEditable (sp.fmt == 0 || sp.fmt == 10);
        {   // recorrido de la ruleta = rango real del original en cada modo
            const juce::String id (sp.id);
            k.s.lo = k.s.hi = -1.0;
            k.s.detent = (mode == AP && id == "apratio") ? 2 : 0;
            k.s.steps.clear();
            if (mode == VCA)       { if (id == "attack") k.s.steps = { 0.1, 0.3, 1.0, 3.0, 10.0, 30.0 };  if (id == "release") k.s.steps = { 100.0, 300.0, 600.0, 1200.0 };  if (id == "ratio") k.s.steps = { 2.0, 4.0, 10.0 }; }
            else if ((mode == FET || mode == FETB) && id == "ratio") k.s.steps = { 4.0, 8.0, 12.0, 20.0 };
            else if (mode == VARI && id == "release") k.s.steps = { 100.0, 200.0, 800.0, 1100.0, 1500.0, 2500.0 };
            k.s.setMouseDragSensitivity ((k.s.detent != 0 || ! k.s.steps.empty()) ? 250 : 600);   // los mandos con pasos fijos se mueven mas rapido
            if (mode == VCA)       { if (id == "attack") { k.s.lo = 0.1;  k.s.hi = 30.0; }  if (id == "release") { k.s.lo = 100.0; k.s.hi = 1200.0; }  if (id == "ratio") { k.s.lo = 2.0; k.s.hi = 10.0; }  if (id == "thr") { k.s.lo = -15.0; k.s.hi = 15.0; } }
            else if (mode == FET || mode == FETB) { if (id == "attack") { k.s.lo = 0.02; k.s.hi = 0.8; }  if (id == "release") { k.s.lo = 50.0; k.s.hi = 1100.0; }  if (id == "ratio") { k.s.lo = 4.0; k.s.hi = 20.0; } }
            else if (mode == DXX) { if (id == "thr") { k.s.lo = -58.3; k.s.hi = -8.7; }  if (id == "out") { k.s.lo = -20.0; k.s.hi = 20.0; } }
            else if (mode == VARI) { if (id == "release") { k.s.lo = 100.0; k.s.hi = 2500.0; } }
            else if (mode == AP) { if (id == "attack") { k.s.lo = 0.03; k.s.hi = 30.0; }  if (id == "release") { k.s.lo = 50.0; k.s.hi = 3000.0; } }
            else if (mode == SL) { if (id == "release") { k.s.lo = 100.0; k.s.hi = 4000.0; }  if (id == "out") { k.s.lo = 0.0; k.s.hi = 24.0; } }
            if (k.s.limited() && (k.s.getValue() < k.s.lo || k.s.getValue() > k.s.hi))
                k.s.setValue (juce::jlimit (k.s.lo, k.s.hi, k.s.getValue()), juce::sendNotificationSync);
        }
        switch (sp.fmt)
        {
            case 1: k.s.textFromValueFunction = [] (double ms) { return juce::String (juce::roundToInt (juce::jlimit (0.02, 0.8, ms) * 1000.0)) + " us"; }; break;
            case 2: k.s.textFromValueFunction = [] (double ms) { return juce::String (juce::roundToInt (juce::jlimit (50.0, 1100.0, ms))) + " ms"; }; break;
            case 3: k.s.textFromValueFunction = [] (double ms)
                    { int best = 0; for (int j = 1; j < 6; ++j) if (std::abs (std::log (ms / tc[j])) < std::abs (std::log (ms / tc[best]))) best = j; return juce::String (best + 1); }; break;
            case 4: k.s.textFromValueFunction = [] (double db) { return juce::String (juce::jlimit (0.0, 100.0, (db + 24.0) / 48.0 * 100.0), 0); }; break;
            case 5: k.s.textFromValueFunction = [] (double ms) { return juce::String (ms / 1000.0, ms < 100.0 ? 2 : 1) + " s"; }; break;   // por debajo de 0.1 s se ven dos decimales (AP TIT llega a 0.05 s)
            case 7: k.s.textFromValueFunction = [] (double a)
                    {   // Attack del MU (5 posiciones medidas)
                        static const char* txt[] = { "1 fast", "2", "3", "4", "5 slow" };
                        return juce::String (txt[juce::jlimit (0, 4, juce::roundToInt (a))]); }; break;
            case 8: k.s.textFromValueFunction = [] (double r)
                    {   // Recovery del MU (5 posiciones medidas, rampa lineal)
                        static const char* txt[] = { "1 fast", "2", "3", "4", "5 slow" };
                        return juce::String (txt[juce::jlimit (0, 4, juce::roundToInt (r))]); }; break;
            case 10: k.s.textFromValueFunction = [] (double w) { return w >= 30.95 ? juce::String ("inf") : juce::String (w, 1) + " dB"; }; break;
            case 9: k.s.textFromValueFunction = [] (double r) { return r >= 99.0 ? juce::String ("inf") : juce::String (r, 1) + ":1"; }; break;
            case 6: k.s.textFromValueFunction = [] (double r) { return juce::String (r, 0) + ":1"; }; break;
            default: break;
        }
        k.s.updateText();
    }
    for (int i = kLink; i <= kOut; ++i)
    {
        const bool v = (mode == Clean || mode == DIG || mode == UP);
        knobs[(size_t) i].s.setVisible (v); knobs[(size_t) i].l.setVisible (v);
    }
    visMask = 0xffffffffu;
    layoutKnobs();
}

void TitCompEditor::layoutKnobs()
{
    auto S = [this] (int v) { return juce::roundToInt ((double) v * scale); };
    int vis = 0;
    for (int i = 0; i < 8; ++i) if (i < slotCount && knobs[(size_t) i].s.isVisible()) ++vis;
    int j = 0;
    for (int i = 0; i < 8; ++i)
    {
        const bool shown = i < slotCount && knobs[(size_t) i].s.isVisible();
        const int x = S (50 + (8 - vis) * 60 + (shown ? j++ : j) * 120);   // los mandos que no se pueden usar desaparecen y el resto se reparte
        const int y = S (362);
        knobs[(size_t) i].l.setFont (juce::Font (juce::FontOptions (13.f * (float) scale)));
        knobs[(size_t) i].l.setBounds (x, y - S (20), S (90), S (18));
        knobs[(size_t) i].s.setBounds (x, y, S (90), S (100));
    }
    // botones Auto Release (y Fast Attack del SL TIT) justo debajo del mando de release
    const auto specs = slotSpecs (slotMode);
    for (int i = 0; i < (int) specs.size() && i < 8; ++i)
        if (juce::String (specs[(size_t) i].id) == "ratio")
            allBtn.setBounds (knobs[(size_t) i].s.getX(), S (466), S (90), S (22));
        else if (juce::String (specs[(size_t) i].id) == "release")
        {
            autoBtn.setBounds (knobs[(size_t) i].s.getX(), S (466), S (90), S (22));
            fastBtn.setBounds (knobs[(size_t) i].s.getX(), S (466), S (110), S (22));
        }
}

// Refleja en los mandos lo que el modo permite (el procesador ya lo aplica siempre) y bloquea los que el original no tiene
void TitCompEditor::enforceModeLimits()
{
    auto raw = [this] (const char* id) { return (double) proc.apvts.getRawParameterValue (id)->load(); };
    titc::Settings s;
    s.mode = (int) std::lround (raw ("mode"));
    s.ratio = raw ("ratio"); s.knee = raw ("knee"); s.attackMs = raw ("attack"); s.releaseMs = raw ("release");
    s.holdMs = raw ("hold"); s.autoRel = raw ("autorel") > 0.5; s.slFast = raw ("slfast") > 0.5; s.fetAll = raw ("fetall") > 0.5; s.optLimit = raw ("optlimit") > 0.5;
    s.apKnee = (int) std::lround (raw ("apknee")); s.apThrust = (int) std::lround (raw ("apthrust"));
    titc::Settings c = s;
    titc::constrain (c);
    auto fix = [this] (const char* id, double a, double b) { if (std::abs (a - b) > 1.0e-3) setParamGesture (id, (float) b); };
    fix ("ratio", s.ratio, c.ratio); fix ("knee", s.knee, c.knee); fix ("attack", s.attackMs, c.attackMs);
    fix ("release", s.releaseMs, c.releaseMs); fix ("hold", s.holdMs, c.holdMs);
    if (s.autoRel != c.autoRel) setParamGesture ("autorel", c.autoRel ? 1.f : 0.f);
    if (s.mode == VCA)  { const double o = raw ("out"); fix ("out", o, juce::jlimit (-5.0, 15.0, o)); const double t = raw ("thr"); fix ("thr", t, juce::jlimit (-15.0, 15.0, t)); }
    if (s.mode == DXX)  { const double o = raw ("out"); fix ("out", o, juce::jlimit (-20.0, 20.0, o)); const double t = raw ("thr"); fix ("thr", t, juce::jlimit (-58.3, -8.7, t)); }
    if (s.mode == VARI) { const double o = raw ("out"); fix ("out", o, juce::jlimit (-20.0, 20.0, o)); }
    if (s.mode == SL)   { const double o = raw ("out"); fix ("out", o, juce::jlimit (0.0, 24.0, o)); }

    const auto lk = titc::locksFor (s.mode);
    auto en = [] (juce::Component& comp, bool e) { comp.setEnabled (e); comp.setAlpha (e ? 1.0f : 0.28f); };
    const auto specs = slotSpecs (s.mode);
    unsigned mask = 0;
    for (int i = 0; i < slotCount && i < (int) specs.size(); ++i)
    {
        const juce::String id (specs[(size_t) i].id);
        bool e = true;
        if (id == "attack") e = ! lk.attack;
        else if (id == "release") e = ! lk.release && ! c.autoRel;
        else if (id == "ratio") e = ! lk.ratio;
        else if (id == "knee") e = ! lk.knee;
        else if (id == "hold") e = ! lk.hold;
        mask |= (e ? 1u : 0u) << i;   // lo que el original no tiene o no se puede mover desaparece (no se atenua)
        knobs[(size_t) i].s.setVisible (e); knobs[(size_t) i].l.setVisible (e);
    }
    if (mask != visMask) { visMask = mask; layoutKnobs(); }
    autoBtn.setVisible (lk.autoRel);
    en (autoBtn, lk.autoRel);
    fastBtn.setVisible (s.mode == SL);
    allBtn.setVisible (s.mode == FET || s.mode == FETB);
    optLimBtn.setVisible (s.mode == OPTO);
    if (s.mode == OPTO) { auto S3 = [this] (int v) { return juce::roundToInt ((double) v * scale); }; optLimBtn.setBounds (S3 (60), S3 (466), S3 (110), S3 (22)); }
    loudBtn.setVisible (s.mode == AP); oldBtn.setVisible (s.mode == AP); kneeBtn.setVisible (s.mode == AP);
    if (s.mode == AP)
    {
        loudBtn.setButtonText (juce::String ("Thrust ") + (s.apThrust == 2 ? "Loud" : (s.apThrust == 1 ? "Med" : "Normal")));
        kneeBtn.setButtonText (juce::String ("Knee ") + (s.apKnee == 2 ? "Soft" : (s.apKnee == 1 ? "Med" : "Hard")));
        auto S2 = [this] (int v) { return juce::roundToInt ((double) v * scale); };
        loudBtn.setBounds (S2 (60), S2 (466), S2 (120), S2 (22)); oldBtn.setBounds (S2 (200), S2 (466), S2 (110), S2 (22)); kneeBtn.setBounds (S2 (330), S2 (466), S2 (110), S2 (22));
    }
}

void TitCompEditor::timerCallback()
{
    const int modeNow = (int) std::lround (proc.apvts.getRawParameterValue ("mode")->load());
    if (modeNow != lastModeSeen) { prevMode = lastModeSeen; lastModeSeen = modeNow; configureSlots (modeNow); applyModePreset (modeNow); }

    const int osIdx = juce::jlimit (0, 3, (int) std::lround (proc.apvts.getRawParameterValue ("os")->load()));
    viewFs = proc.currentSampleRate.load() * (double) (1 << osIdx);
    for (int b = 0; b < titc::kNumBands; ++b)
        viewBands[(size_t) b].design (proc.readBandSettings (b, page), viewFs, 1.0);

    if ((++tick & 1) == 0)
    {
        const double sr = proc.currentSampleRate.load();
        if (sr != specFs) { specFs = sr; specPre.prepare (sr); specPost.prepare (sr); specSc.prepare (sr); }
        specPre.feed (proc.analyzerPre);  specPre.update (17.f / 30.f);     // misma caida que TIT METER con Release 1000 ms (17 dB/s)
        specPost.feed (proc.analyzerPost); specPost.update (17.f / 30.f);
        if (proc.specScOn.load() && proc.extScActive.load()) { specSc.feed (proc.analyzerSc); specSc.update (17.f / 30.f); }
    }

    const float gr = proc.grDb.load();
    grShown += (gr > grShown ? 0.5f : 0.12f) * (gr - grShown);
    const float inNow = juce::jmax (-90.f, proc.inDb.load()), outNow = juce::jmax (-90.f, proc.outDb.load());
    inShown  += (inNow  > inShown  ? 0.6f : 0.08f) * (inNow  - inShown);
    outShown += (outNow > outShown ? 0.6f : 0.08f) * (outNow - outShown);

    enforceModeLimits();
    updateEnabledStates();
    snapshotTick();
    repaint (displayArea().getUnion (kneeArea()).getUnion (meterArea()).toNearestInt().expanded (24));
}

// ---------- geometría ----------
juce::Rectangle<float> TitCompEditor::displayArea() const
{
    const float s = (float) scale;
    return { 40.f * s, 184.f * s, 505.f * s, 106.f * s };   // mitad izquierda: EQ del sidechain
}
juce::Rectangle<float> TitCompEditor::kneeArea() const
{
    const float s = (float) scale;
    return { 555.f * s, 184.f * s, 505.f * s, 106.f * s };   // mitad derecha: curva de compresion (rodilla)
}
juce::Rectangle<float> TitCompEditor::kneePlot() const
{
    const float s = (float) scale;
    const auto a = kneeArea();
    return { a.getX() + 34.f * s, a.getY() + 8.f * s, a.getWidth() - 46.f * s, a.getHeight() - 24.f * s };
}
// entrada y salida en dB (-60..0) <-> pixeles
juce::Point<float> TitCompEditor::kneeToXY (float inDb, float outDb) const
{
    const auto p = kneePlot();
    return { p.getX() + p.getWidth() * (juce::jlimit (-60.f, 0.f, inDb) + 60.f) / 60.f,
             p.getBottom() - p.getHeight() * (juce::jlimit (-60.f, 0.f, outDb) + 60.f) / 60.f };
}
juce::Point<float> TitCompEditor::kneeFromXY (juce::Point<float> q) const
{
    const auto p = kneePlot();
    return { juce::jlimit (-60.f, 0.f, (q.x - p.getX()) / p.getWidth() * 60.f - 60.f),
             juce::jlimit (-60.f, 0.f, (p.getBottom() - q.y) / p.getHeight() * 60.f - 60.f) };
}
juce::Rectangle<float> TitCompEditor::meterArea() const   // medidor horizontal IN / GR / OUT, arriba
{
    const float s = (float) scale;
    return { 40.f * s, 46.f * s, 1020.f * s, 132.f * s };
}
float TitCompEditor::freqToX (float f) const
{
    const auto a = displayArea();
    return a.getX() + a.getWidth() * std::log (juce::jlimit (20.f, kMaxFreq, f) / 20.f) / std::log (kMaxFreq / 20.f);
}
float TitCompEditor::xToFreq (float x) const
{
    const auto a = displayArea();
    return 20.f * std::pow (kMaxFreq / 20.f, juce::jlimit (0.f, 1.f, (x - a.getX()) / a.getWidth()));
}
float TitCompEditor::dbToY (float db) const
{
    const auto a = displayArea();
    const float r = dbRange();
    return a.getCentreY() - juce::jlimit (-r, r, db) / r * (a.getHeight() * 0.5f);
}
float TitCompEditor::yToDb (float y) const
{
    const auto a = displayArea();
    const float r = dbRange();
    return juce::jlimit (-r, r, (a.getCentreY() - y) / (a.getHeight() * 0.5f) * r);
}
juce::Point<float> TitCompEditor::nodePosition (int b) const
{
    const auto s = proc.readBandSettings (b, page);
    return { freqToX (s.freq), dbToY (nodeDraggableInGain (s.type) ? s.gain : 0.f) };
}
int TitCompEditor::findNode (juce::Point<float> p) const
{
    int hit = -1;
    float best = 14.f * (float) scale;
    for (int b = 0; b < titc::kNumBands; ++b)
    {
        if (! isBandUsed (b)) continue;
        const float d = nodePosition (b).getDistanceFrom (p);
        if (d < best) { best = d; hit = b; }
    }
    return hit;
}

// ---------- gráfico de rodilla (mitad derecha) ----------
// Asas editables: 0 umbral, 1 y 2 bordes de la rodilla, 3 ratio. En los modos de rodilla fija solo se dibuja la curva.
static bool kneeEditable (int mode) { return mode == Clean || mode == DIG || mode == UP; }

void TitCompEditor::kneeHandles (std::array<juce::Point<float>, 4>& pos, std::array<bool, 4>& avail) const
{
    avail = { false, false, false, false };
    const auto st = proc.readSettings();
    if (! kneeEditable (st.mode)) return;
    const double thr = st.thr + (double) proc.autoThrBase.load();
    const double W = std::min (st.knee, 30.0);
    auto outAt = [&] (double x) { return (float) (x - gainReductionDb (x, st)); };
    pos[0] = kneeToXY ((float) thr, outAt (thr));  avail[0] = thr >= -60.0 && thr <= 0.0;
    pos[1] = kneeToXY ((float) (thr - W * 0.5), outAt (thr - W * 0.5)); avail[1] = st.knee < 30.95 && thr - W * 0.5 >= -60.0;
    pos[2] = kneeToXY ((float) (thr + W * 0.5), outAt (thr + W * 0.5)); avail[2] = st.knee < 30.95 && thr + W * 0.5 <= 0.0;
    if (st.mode == UP) { pos[3] = kneeToXY (-60.f, outAt (-60.0)); avail[3] = true; }   // ratio: extremo izquierdo de la curva (donde mas sube)
    else               { pos[3] = kneeToXY (0.f, outAt (0.0));     avail[3] = st.mode != DIG || st.knee < 30.95; }
}

void TitCompEditor::paintKnee (juce::Graphics& g)
{
    const float s = (float) scale;
    const auto area = kneeArea();
    g.setColour (juce::Colours::black.withAlpha (0.26f)); g.fillRoundedRectangle (area, 10.f * s);
    g.setColour (kPink.withAlpha (0.6f));                  g.drawRoundedRectangle (area, 10.f * s, 1.2f);
    const auto plot = kneePlot();
    const auto st = proc.readSettings();
    const double thr = st.thr + (double) proc.autoThrBase.load();

    g.setFont (10.f * s);
    for (int db = -60; db <= 0; db += 12)
    {
        const auto a = kneeToXY ((float) db, -60.f), b = kneeToXY ((float) db, 0.f);
        g.setColour (juce::Colours::white.withAlpha (db == 0 ? 0.28f : 0.08f)); g.drawVerticalLine ((int) a.x, plot.getY(), plot.getBottom());
        const auto c = kneeToXY (-60.f, (float) db);
        g.drawHorizontalLine ((int) c.y, plot.getX(), plot.getRight());
        g.setColour (juce::Colours::white.withAlpha (0.6f));
        g.drawText (juce::String (db), (int) (a.x - 14.f * s), (int) (plot.getBottom() + 2.f * s), (int) (28.f * s), (int) (12.f * s), juce::Justification::centred);
        g.drawText (juce::String (db), (int) (area.getX() + 2.f * s), (int) (c.y - 6.f * s), (int) (28.f * s), (int) (12.f * s), juce::Justification::centredRight);
        (void) b;
    }
    // sin compresion (1:1)
    {
        const auto a = kneeToXY (-60.f, -60.f), b = kneeToXY (0.f, 0.f);
        g.setColour (juce::Colours::white.withAlpha (0.25f)); g.drawLine (a.x, a.y, b.x, b.y, 1.f);
    }
    // zona de la rodilla
    if (st.knee > 0.05 && st.knee < 30.95 && kneeEditable (st.mode))
    {
        const auto a = kneeToXY ((float) (thr - st.knee * 0.5), 0.f), b = kneeToXY ((float) (thr + st.knee * 0.5), 0.f);
        g.setColour (kPink.withAlpha (0.12f)); g.fillRect (juce::Rectangle<float> (a.x, plot.getY(), std::max (1.f, b.x - a.x), plot.getHeight()));
    }
    // curva
    {
        juce::Path c;
        bool first = true;
        for (int i = 0; i <= 240; ++i)
        {
            const double x = -60.0 + 60.0 * (double) i / 240.0;
            const auto p = kneeToXY ((float) x, (float) (x - gainReductionDb (x, st)));
            if (first) { c.startNewSubPath (p); first = false; } else c.lineTo (p);
        }
        juce::Graphics::ScopedSaveState keep (g);
        g.reduceClipRegion (plot.toNearestInt());
        g.setColour (kPink.withAlpha (0.25f)); g.strokePath (c, juce::PathStrokeType (6.f * s));
        g.setColour (kPink2);                  g.strokePath (c, juce::PathStrokeType (2.f * s));
    }
    // asas
    std::array<juce::Point<float>, 4> hp; std::array<bool, 4> av;
    kneeHandles (hp, av);
    for (int i = 0; i < 4; ++i)
    {
        if (! av[(size_t) i]) continue;
        const float r = (i == 0 ? 6.f : 5.f) * s;
        g.setColour (kneeHandle == i ? kPink : juce::Colours::black.withAlpha (0.7f));
        if (i == 0 || i == 3) g.fillEllipse (hp[(size_t) i].x - r, hp[(size_t) i].y - r, 2 * r, 2 * r);
        else                  g.fillRect (hp[(size_t) i].x - r, hp[(size_t) i].y - r, 2 * r, 2 * r);
        g.setColour (kPink2);
        if (i == 0 || i == 3) g.drawEllipse (hp[(size_t) i].x - r, hp[(size_t) i].y - r, 2 * r, 2 * r, 1.5f);
        else                  g.drawRect (hp[(size_t) i].x - r, hp[(size_t) i].y - r, 2 * r, 2 * r, 1.5f);
    }
    {   // punto vivo (nivel de entrada y salida actuales): encima de todo (blanco), para que se vea tambien sobre la recta sin compresion
        const float signedGr = proc.grIsBoost.load() ? -grShown : grShown;
        const auto live = kneeToXY (inShown, inShown - signedGr);
        juce::Graphics::ScopedSaveState keep (g);
        g.reduceClipRegion (kneeArea().toNearestInt());
        g.setColour (juce::Colours::white); g.fillEllipse (live.x - 4.f * s, live.y - 4.f * s, 8.f * s, 8.f * s);
    }
}

// ---------- historial, deshacer/rehacer y A/B ----------
juce::String TitCompEditor::snapState() const
{
    if (auto xml = proc.currentStateXml()) return xml->toString (juce::XmlElement::TextFormat().singleLine());
    return {};
}
void TitCompEditor::restoreState (const juce::String& str)
{
    if (auto xml = juce::XmlDocument::parse (str))
        if (xml->hasTagName (proc.apvts.state.getType()))
            proc.loadStateXml (*xml);
}
void TitCompEditor::snapshotTick()
{
    if ((tick % 15) != 0) return;   // ~4 veces por segundo: se guarda un punto del historial cuando el ajuste deja de cambiar
    const auto cur = snapState();
    if (cur.isEmpty() || cur == history[(size_t) histPos]) { pendingSnap = {}; return; }
    if (cur != pendingSnap) { pendingSnap = cur; return; }
    history.resize ((size_t) histPos + 1);
    history.push_back (cur);
    if (history.size() > 100) history.erase (history.begin());
    histPos = (int) history.size() - 1;
    pendingSnap = {};
}
void TitCompEditor::undo()
{
    if (histPos <= 0) return;
    --histPos; restoreState (history[(size_t) histPos]);
}
void TitCompEditor::redo()
{
    if (histPos + 1 >= (int) history.size()) return;
    ++histPos; restoreState (history[(size_t) histPos]);
}
void TitCompEditor::toggleAB()
{
    abState[abCur] = snapState();
    abCur ^= 1;
    if (abState[abCur].isNotEmpty()) restoreState (abState[abCur]); else abState[abCur] = snapState();
    abBtn.setButtonText (abCur == 0 ? "A" : "B");
}

// ---------- ratón ----------
bool TitCompEditor::keyPressed (const juce::KeyPress& k)
{   // Supr / Retroceso borra la banda del EQ seleccionada
    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) { deleteBand (selected); return true; }
    return false;
}

void TitCompEditor::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    dragBand = -1;
    kneeHandle = -1;
    if (kneeArea().contains (e.position))
    {   // gráfico de rodilla: se agarra la asa más cercana (solo en los modos donde la rodilla se puede editar)
        std::array<juce::Point<float>, 4> hp; std::array<bool, 4> av;
        kneeHandles (hp, av);
        float bd = 14.f * (float) scale;
        for (int i = 0; i < 4; ++i)
            if (av[(size_t) i]) { const float d = hp[(size_t) i].getDistanceFrom (e.position); if (d < bd) { bd = d; kneeHandle = i; } }
        if (kneeHandle >= 0)
        {
            const bool dig = proc.readSettings().mode == DIG;
            for (const char* id : { "thr", dig ? "dknee" : "knee", "ratio" })
                if (auto* pr = proc.apvts.getParameter (id)) pr->beginChangeGesture();
        }
        return;
    }
    if (e.mods.isPopupMenu())
    {
        const int hit = findNode (e.position);
        if (hit >= 0) deleteBand (hit);
        return;
    }
    if (meterArea().expanded (8.f * (float) scale).contains (e.position)) return;

    const int hit = findNode (e.position);
    if (hit < 0 && displayArea().contains (e.position))
    {   // UN SOLO CLIC en una zona vacía crea una banda del EQ del sidechain y se puede arrastrar al momento
        const int nb = createBandAt (e.position);
        if (nb >= 0)
        {
            lastCreateMs = juce::Time::getMillisecondCounter();
            dragBand = nb;
            proc.apvts.getParameter (pid (nb, "freq"))->beginChangeGesture();
            proc.apvts.getParameter (pid (nb, "gain"))->beginChangeGesture();
        }
        return;
    }
    if (hit >= 0)
    {
        selectBand (hit);
        if (isBandOn (hit))
        {
            dragBand = hit;
            proc.apvts.getParameter (pid (hit, "freq"))->beginChangeGesture();
            proc.apvts.getParameter (pid (hit, "gain"))->beginChangeGesture();
        }
    }
}

void TitCompEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (kneeHandle >= 0)
    {
        const auto st = proc.readSettings();
        const double base = (double) proc.autoThrBase.load(), thrEff = st.thr + base;
        const auto q = kneeFromXY (e.position);
        if (kneeHandle == 0)       setParam ("thr", (float) juce::jlimit (-60.0, 15.0, (double) q.x - base));
        else if (kneeHandle <= 2)  setParam (st.mode == DIG ? "dknee" : "knee", (float) juce::jlimit (0.0, 30.0, 2.0 * std::abs ((double) q.x - thrEff)));
        else
        {
            const double R = st.mode == UP ? (thrEff + 60.0) / std::max (0.05, thrEff - (double) q.y)
                                           : (0.0 - thrEff) / std::max (0.05, (double) q.y - thrEff);
            setParam ("ratio", (float) juce::jlimit (1.0, 20.0, R));
        }
        return;
    }
    if (dragBand < 0) return;
    setParam (pid (dragBand, "freq"), xToFreq (e.position.x));
    const int type = (int) std::lround (proc.apvts.getRawParameterValue (pid (dragBand, "type"))->load());
    if (nodeDraggableInGain (type)) setParam (pid (dragBand, "gain"), yToDb (e.position.y));
}

void TitCompEditor::mouseUp (const juce::MouseEvent&)
{
    if (kneeHandle >= 0)
    {
        const bool dig = proc.readSettings().mode == DIG;
        for (const char* id : { "thr", dig ? "dknee" : "knee", "ratio" })
            if (auto* pr = proc.apvts.getParameter (id)) pr->endChangeGesture();
        kneeHandle = -1;
        return;
    }
    if (dragBand >= 0)
    {
        proc.apvts.getParameter (pid (dragBand, "freq"))->endChangeGesture();
        proc.apvts.getParameter (pid (dragBand, "gain"))->endChangeGesture();
    }
    dragBand = -1;
}

void TitCompEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (kneeArea().contains (e.position))
    {   // la rueda hace la rodilla más o menos suave (en los modos donde se puede editar)
        const auto st = proc.readSettings();
        if (! kneeEditable (st.mode)) return;
        const char* id = st.mode == DIG ? "dknee" : "knee";
        const double cur = (double) proc.apvts.getRawParameterValue (id)->load();
        setParamGesture (id, (float) juce::jlimit (0.0, st.mode == DIG ? 31.0 : 30.0, cur + (double) w.deltaY * 8.0));
        return;
    }
    if (displayArea().contains (e.position))
    {   // la rueda sobre el EQ cambia el slope de la banda bajo el cursor (o de la seleccionada): Low/High Cut de 6 en 6 dB/oct, shelf de 12 en 12
        int b = findNode (e.position);
        if (b < 0) b = selected;
        if (b < 0 || ! isBandOn (b)) return;
        const int type = juce::roundToInt (proc.apvts.getRawParameterValue (pid (b, "type"))->load());
        const bool cut = (type == titq::LowCut || type == titq::HighCut), shelf = (type == titq::LowShelf || type == titq::HighShelf);
        if (! cut && ! shelf) return;
        slopeWheelAcc += w.deltaY * (w.isReversed ? -1.f : 1.f);
        const int steps = (int) (slopeWheelAcc / 0.1f);
        if (steps == 0) return;
        slopeWheelAcc -= (float) steps * 0.1f;
        const double step = cut ? 6.0 : 12.0, lo = step, hi = cut ? 96.0 : 96.0;
        const double cur = (double) proc.apvts.getRawParameterValue (pid (b, "slope"))->load();
        const double nv = juce::jlimit (lo, hi, std::round (cur / step) * step + (double) juce::jlimit (-2, 2, steps) * step);
        setParamGesture (pid (b, "slope"), (float) nv);
        return;
    }
    juce::AudioProcessorEditor::mouseWheelMove (e, w);
}

void TitCompEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) return;
    if (kneeArea().contains (e.position)) return;
    if (juce::Time::getMillisecondCounter() - lastCreateMs < 600) return;   // el 2º clic de la creación no apaga la banda
    const int hit = findNode (e.position);
    if (hit >= 0) toggleParam (pid (hit, "on"));
}

// ---------- analizador ----------
void TitCompEditor::buildSpectrumPaths (const titspec::StereoSpectrum& sp, juce::Path& line, juce::Path& fill) const
{
    const float s = (float) scale;
    const auto disp = displayArea();
    const float bottom = disp.getBottom();
    const int nb = sp.numBars(); if (nb < 2 || sp.sampleRate() <= 0.0) return;
    const auto& ed = sp.edges(); std::vector<float> sm = sp.smooth(); if (! specFft) titspec::toneSkirt (sm);   // tono puro aislado: vecinas con la caida de la referencia (solo dibujo)
    auto yOf = [&] (float db, double)   // como TIT METER: dBFS absolutos, -50 ... 0 dB, sin inclinacion
                                        { const float t = juce::jlimit (0.f, 1.f, (db + 50.f) / 50.f);
                                          return bottom - t * disp.getHeight(); };
    if (specFft)
    {
        bool started = false; float lastX = disp.getX();
        for (int i = 0; i < nb; ++i)
        {
            const double fc = std::sqrt (ed[(size_t) i] * ed[(size_t) i + 1]);
            const float x = freqToX (fc), y = yOf (sm[(size_t) i], fc);
            if (! started) { line.startNewSubPath (x, y); fill.startNewSubPath (x, bottom); fill.lineTo (x, y); started = true; }
            else { line.lineTo (x, y); fill.lineTo (x, y); }
            lastX = x;
        }
        if (started) { fill.lineTo (lastX, bottom); fill.closeSubPath(); }
    }
    else   // barritas (RTA): cada banda de 1/6 de octava es un rectangulo; la linea es el borde superior
    {
        for (int i = 0; i < nb; ++i)
        {
            const double f0 = ed[(size_t) i], f1 = ed[(size_t) i + 1], fc = std::sqrt (f0 * f1);
            const float x0 = std::round (freqToX (f0)), x1 = std::round (freqToX (f1)) - std::max (1.f, std::round (s)); if (x1 <= x0) continue;   // pixeles enteros: bandas vecinas parecidas se leen como una sola linea
            const float y = std::round (yOf (sm[(size_t) i], fc));
            fill.addRectangle (x0, y, x1 - x0, bottom - y);
            line.startNewSubPath (x0, y); line.lineTo (x1, y);
        }
    }
}

// ---------- dibujo ----------
void TitCompEditor::paint (juce::Graphics& g)
{
    if (! embedded) g.drawImage (background, getLocalBounds().toFloat(), juce::RectanglePlacement::fillDestination);
    g.setColour (juce::Colour (0xff10040b).withAlpha (0.72f));   // fondo oscuro tras el mando Mix para que se vea sobre la imagen
    g.fillEllipse (eqMixKnob.getBounds().toFloat());
    g.fillEllipse (eqInKnob.getBounds().toFloat());

    const float s = (float) scale;
    const auto disp = displayArea();
    const float range = dbRange();

    g.setColour (juce::Colours::black.withAlpha (0.26f));
    g.fillRoundedRectangle (disp, 10.f * s);
    g.setColour (juce::Colours::black.withAlpha (0.4f));
    g.fillRoundedRectangle (juce::Rectangle<float> (30.f * s, 296.f * s, 1040.f * s, 310.f * s), 10.f * s);
    g.setColour (juce::Colours::black.withAlpha (0.32f));
    g.fillRoundedRectangle (meterArea(), 10.f * s);
    g.setColour (kPink.withAlpha (0.6f));
    g.drawRoundedRectangle (meterArea(), 10.f * s, 1.2f);
    g.setColour (kPink.withAlpha (0.6f));
    g.drawRoundedRectangle (disp, 10.f * s, 1.2f);

    {
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (disp.toNearestInt());
        juce::Path linePre, fillPre, linePost, fillPost;
        buildSpectrumPaths (specPost, linePost, fillPost);
        if (proc.specViewMode.load() == 0)   // antes de la compresion (transparente): solo si se pide en ajustes
        {
            buildSpectrumPaths (specPre, linePre, fillPre);
            g.setColour (juce::Colours::white.withAlpha (0.06f)); g.fillPath (fillPre);
            g.setColour (juce::Colours::white.withAlpha (0.22f)); g.strokePath (linePre, juce::PathStrokeType (1.f * s));
        }
        if (proc.specScOn.load() && proc.extScActive.load())   // sidechain externo (azul), para ver colisiones
        {
            juce::Path lineSc, fillSc; buildSpectrumPaths (specSc, lineSc, fillSc);
            g.setColour (juce::Colour (0xff4fc3ff).withAlpha (0.10f)); g.fillPath (fillSc);
            g.setColour (juce::Colour (0xff4fc3ff).withAlpha (0.8f)); g.strokePath (lineSc, juce::PathStrokeType (1.2f * s));
        }
        {   const float k = (float) anaAlphaPct / 40.f;   // 40 % = el aspecto antiguo, mas tenue; el valor por defecto es 65 %
            g.setColour ((anaCustom ? anaCol : kPink).withAlpha (juce::jmin (1.f, 0.16f * k))); g.fillPath (fillPost);
            g.setColour ((anaCustom ? anaCol : kPink2).withAlpha (juce::jmin (1.f, 0.55f * k))); g.strokePath (linePost, juce::PathStrokeType (1.2f * s)); }
    }

    static const float kCompact[] = { 20.f, 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f, 20000.f };
    const bool narrow = disp.getWidth() < 700.f * s;   // con la mitad del ancho solo caben los rótulos principales
    const float* labels = narrow ? kCompact : kFreqLabels; const int nLabels = narrow ? 10 : kNumFreqLabels;
    for (int i = 0; i < nLabels; ++i)
    {
        const float f = labels[i];
        const bool strong = (f == 100.f || f == 1000.f || f == 10000.f);
        g.setColour (juce::Colours::white.withAlpha (strong ? 0.14f : 0.06f));
        g.drawVerticalLine ((int) freqToX (f), disp.getY(), disp.getBottom());
    }
    // escala vertical = la del espectro (dBFS, -50 ... 0, igual que TIT METER); la curva del EQ se lee en los globitos de cada nodo
    for (int db = -50; db <= 0; db += 5)
    {
        const float y = disp.getBottom() - disp.getHeight() * (float) (db + 50) / 50.f;
        g.setColour (juce::Colour (0x33ffffff)); g.drawHorizontalLine ((int) y, disp.getX(), disp.getRight());
    }
    g.setColour (juce::Colours::white.withAlpha (0.28f));
    g.drawHorizontalLine ((int) dbToY (0.f), disp.getX(), disp.getRight());   // 0 dB de la curva del EQ (plana)

    g.setFont (11.f * s);
    g.setColour (juce::Colours::white.withAlpha (0.8f));
    for (int db = -50; db <= 0; db += 5)
    {
        const float y = disp.getBottom() - disp.getHeight() * (float) (db + 50) / 50.f;
        if ((int) y - 7 > (int) (disp.getBottom() - 30.f * s)) continue;   // las que no caben no se apilan en el borde: la ultima visible es la de mas abajo que cabe
        g.drawText (juce::String (db), (int) disp.getX() + 2, juce::jmax ((int) disp.getY() + 1, (int) y - 7), 30, 14, juce::Justification::left);
    }
    g.setFont (10.f * s);
    g.setColour (juce::Colours::white.withAlpha (0.6f));
    for (int i = 0; i < nLabels; ++i)
    {
        const float f = labels[i];
        const float x = freqToX (f);
        const float w = 30.f * s;
        const int y = (int) (disp.getBottom() - 15.f * s), h = (int) (13.f * s);
        if (f == 20000.f)      g.drawText (fmtFreq (f), (int) (x - w - 1.f * s), y, (int) w, h, juce::Justification::centredRight);
        else if (f == 21000.f) g.drawText (fmtFreq (f), (int) (x + 2.f * s), y, (int) w, h, juce::Justification::centredLeft);
        else if (x - w * 0.5f < disp.getX() + 2.f * s) g.drawText (fmtFreq (f), (int) (disp.getX() + 3.f * s), y, (int) w, h, juce::Justification::centredLeft);   // el 20 queda dentro del grafico
        else                   g.drawText (fmtFreq (f), (int) (x - w * 0.5f), y, (int) w, h, juce::Justification::centred);
    }

    // curva del EQ del sidechain (lo que "oye" el detector); se recorta al area del grafico
    g.saveState(); g.reduceClipRegion (disp.toNearestInt());
    juce::Path curve;
    const int steps = juce::jmax (2, (int) (disp.getWidth() / 2));
    for (int i = 0; i <= steps; ++i)
    {
        const float x = disp.getX() + disp.getWidth() * (float) i / (float) steps;
        const double f = xToFreq (x);
        double db = 0.0;
        for (int b = 0; b < titc::kNumBands; ++b) db += viewBands[(size_t) b].magnitudeDb (f, viewFs);
        const float y = dbToY ((float) db);
        if (i == 0) curve.startNewSubPath (x, y); else curve.lineTo (x, y);
    }
    g.setColour (kPink.withAlpha (0.25f)); g.strokePath (curve, juce::PathStrokeType (7.f * s));
    g.setColour (kPink2);                  g.strokePath (curve, juce::PathStrokeType (2.2f * s));

    g.restoreState();

    for (int b = 0; b < titc::kNumBands; ++b)
    {
        if (! isBandUsed (b)) continue;
        const bool on = isBandOn (b);
        const auto p = nodePosition (b);
        const float r = (b == selected ? 8.f : 6.f) * s;
        g.setColour ((b == selected && on) ? kPink : juce::Colours::black.withAlpha (on ? 0.7f : 0.35f));
        g.fillEllipse (p.x - r, p.y - r, 2 * r, 2 * r);
        g.setColour (kPink2.withAlpha (on ? 1.f : 0.45f));
        g.drawEllipse (p.x - r, p.y - r, 2 * r, 2 * r, 1.5f);
        g.setColour (juce::Colours::white.withAlpha (on ? 1.f : 0.5f));
        g.setFont (10.f * s);
        g.drawText (juce::String (b + 1), (int) (p.x - r), (int) (p.y - r), (int) (2 * r), (int) (2 * r), juce::Justification::centred);
    }

    paintKnee (g);

    // medidor horizontal: IN, GR y OUT
    {
        const auto m = meterArea();
        struct Bar { const char* name; float v, lo, hi; bool isGr; };
        const Bar bars[3] = { { "IN", inShown, -60.f, 0.f, false }, { proc.grIsBoost.load() ? "UP" : "GR", grShown, 0.f, 20.f, true }, { "OUT", outShown, -60.f, 0.f, false } };
        const float rowH = 38.f * s, gap = 3.f * s;
        for (int i = 0; i < 3; ++i)
        {
            const auto& b = bars[i];
            const float y = m.getY() + 4.f * s + (float) i * (rowH + gap);
            const juce::Rectangle<float> r (m.getX() + 70.f * s, y, m.getWidth() - 70.f * s - 120.f * s, rowH);
            g.setFont (juce::Font (juce::FontOptions (17.f * s, juce::Font::bold)));
            g.setColour (juce::Colours::white);
            g.drawText (b.name, (int) (m.getX() + 12.f * s), (int) y, (int) (54.f * s), (int) rowH, juce::Justification::centredLeft);
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.fillRoundedRectangle (r, 4.f * s);
            const float frac = juce::jlimit (0.f, 1.f, (b.v - b.lo) / (b.hi - b.lo));
            {
                const auto fr = r.withWidth (juce::jmax (0.f, r.getWidth() * frac));
                if (b.isGr) g.setGradientFill (juce::ColourGradient (juce::Colour (0xffc01626), r.getX(), 0.f, juce::Colour (0xffff3b3b), r.getRight(), 0.f, false));
                else        g.setGradientFill (juce::ColourGradient (kPink, r.getX(), 0.f, kPink2, r.getRight(), 0.f, false));
                g.fillRoundedRectangle (fr, 4.f * s);
            }
            g.setColour (kPink2.withAlpha (0.8f));
            g.drawRoundedRectangle (r, 4.f * s, 1.f);
            g.setFont (9.f * s);
            const float marks[] = { 0.f, 2.f, 4.f, 6.f, 8.f, 10.f, 12.f, 14.f, 16.f, 18.f, 20.f };
            const float marksDb[] = { -60.f, -48.f, -36.f, -24.f, -18.f, -12.f, -6.f, -3.f, 0.f };
            for (int k = 0; k < (b.isGr ? 11 : 9); ++k)
            {
                const float v = b.isGr ? marks[k] : marksDb[k];
                const float x = r.getX() + r.getWidth() * (v - b.lo) / (b.hi - b.lo);
                g.setColour (juce::Colours::white.withAlpha (0.28f));
                g.drawVerticalLine ((int) x, r.getY() + 2.f * s, r.getBottom() - 2.f * s);
                g.setColour (juce::Colours::white.withAlpha (0.75f));
                g.drawText (juce::String ((int) v), (int) (x - 14.f * s), (int) (r.getBottom() - 12.f * s), (int) (28.f * s), (int) (11.f * s), juce::Justification::centred);
            }
            g.setFont (juce::Font (juce::FontOptions (16.f * s, juce::Font::bold)));
            g.setColour (juce::Colours::white);
            g.drawText (juce::String (b.v, 1) + " dB", (int) (r.getRight() + 8.f * s), (int) y, (int) (104.f * s), (int) rowH, juce::Justification::centredRight);
        }
    }

    // logo TIT COMP, esquina inferior derecha
    {
        const float fh = 30.f * s;
        g.setColour (kPink);
        g.setFont (juce::Font (juce::FontOptions (fh, juce::Font::bold)));
        g.drawText ("TIT COMP", juce::Rectangle<float> (700.f * s, 596.f * s - fh, 356.f * s, fh * 1.2f).toNearestInt(), juce::Justification::centredRight);
    }
}

juce::File TitCompEditor::presetDir()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("TIT COMP").getChildFile ("Presets");
}

void TitCompEditor::refreshPresets()
{
    presetBox.clear (juce::dontSendNotification);
    auto files = presetDir().findChildFiles (juce::File::findFiles, false, "*.titc");
    files.sort();
    int id = 1;
    for (const auto& f : files) presetBox.addItem (f.getFileNameWithoutExtension(), id++);
}

void TitCompEditor::loadPreset (const juce::String& name)
{
    if (auto xml = juce::XmlDocument::parse (presetDir().getChildFile (name + ".titc")))
        if (xml->hasTagName (proc.apvts.state.getType()))
            proc.loadStateXml (*xml);
}

void TitCompEditor::savePreset (const juce::String& rawName)
{
    const auto name = juce::File::createLegalFileName (rawName.trim());
    if (name.isEmpty()) return;
    auto dir = presetDir();
    dir.createDirectory();
    if (auto xml = proc.currentStateXml())
        xml->writeTo (dir.getChildFile (name + ".titc"));
    refreshPresets();
}

// Menu "...": guardar el preset en cualquier sitio (pendrive, nube...) o cargar uno de otro PC
void TitCompEditor::showPresetMenu()
{
    juce::PopupMenu m;
    m.addItem (1, tr ("Guardar preset en un archivo...", "Save preset to a file..."));
    m.addItem (2, tr ("Cargar preset de un archivo...", "Load preset from a file..."));
    m.addItem (3, tr ("Abrir la carpeta de presets", "Open the presets folder"));
    m.addSeparator();
    m.addItem (4, tr ("Autogain activado al arrancar (instancias nuevas)", "Autogain on at start (new instances)"), true, autogainDefault());
    m.addItem (5, tr ("Abrir el archivo de ajustes (config.txt)", "Open the settings file (config.txt)"));
    m.addItem (8, tr ("Guardar los ajustes actuales como preset por defecto", "Save the current settings as the default preset"));
    m.addItem (9, tr ("Borrar el preset por defecto", "Delete the default preset"), defaultPresetFile().existsAsFile());
    m.addSeparator();
    m.addItem (32, tr ("Analizador: ver tambien la senal de antes de comprimir", "Analyzer: also show the signal before compression"), true, proc.specViewMode.load() == 0);
    m.addItem (33, tr ("Analizador: ver el sidechain externo", "Analyzer: show the external sidechain"), true, proc.specScOn.load());
    {   static const struct { const char* n; const char* en; juce::uint32 c; } cols[8] = {
            { "Rosa (por defecto)", "Pink (default)", 0xffff2e9a }, { "Azul", "Blue", 0xff3aa0ff }, { "Verde", "Green", 0xff39d98a }, { "Amarillo", "Yellow", 0xffffd23f },
            { "Naranja", "Orange", 0xffff8c42 }, { "Rojo", "Red", 0xffff4d4d }, { "Violeta", "Violet", 0xffa678ff }, { "Blanco", "White", 0xffffffff } };
        juce::PopupMenu col;
        {   juce::PopupMenu s; for (int i = 0; i < 8; ++i) s.addColouredItem (40 + i, tr (cols[i].n, cols[i].en), juce::Colour (cols[i].c), true, i == 0 ? ! anaCustom : (anaCustom && anaCol.getARGB() == juce::Colour (cols[i].c).getARGB()));
            s.addItem (48, tr ("Otro color...", "Other colour...")); col.addSubMenu (tr ("Color del analizador", "Analyzer colour"), s); }
        {   juce::PopupMenu s; for (int i = 0; i < 6; ++i) { static const int pc[6] = { 15, 25, 40, 65, 85, 100 }; s.addItem (60 + i, juce::String (pc[i]) + " %" + (pc[i] == 65 ? tr ("  (por defecto)", "  (default)") : ""), true, anaAlphaPct == pc[i]); }
            s.addItem (66, tr ("Ajustar con deslizador...", "Adjust with slider...")); col.addSubMenu (tr ("Opacidad del analizador", "Analyzer opacity"), s); }
        m.addSubMenu (tr ("Colores y opacidad", "Colours and opacity"), col); }
    {   juce::PopupMenu an; an.addItem (30, "FFT (curva)", true, specFft); an.addItem (31, "RTA (barritas)", true, ! specFft);
        m.addSubMenu (tr ("Analizador (se recuerda al abrir)", "Analyzer (remembered on open)"), an); }
    {   juce::PopupMenu rg; for (int v = 3; v <= 12; ++v) rg.addItem (100 + v, juce::String (v) + " dB", true, dbBox.getSelectedId() == v - 2);
        m.addSubMenu (tr ("Rango de la grafica del EQ", "EQ graph range"), rg); }
    m.addSeparator(); { juce::PopupMenu lg; lg.addItem (6, juce::String::fromUTF8 ("Espa\xC3\xB1ol"), true, ! titlang::isEn()); lg.addItem (7, "English", true, titlang::isEn()); m.addSubMenu (tr ("Idioma", "Language"), lg); }
    juce::Component::SafePointer<TitCompEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (presetMenuBtn), [safe] (int r)
    {
        if (safe == nullptr || r == 0) return;
        if (r == 3) { presetDir().createDirectory(); presetDir().revealToUser(); return; }
        if (r == 6 || r == 7) { titlang::setEn (r == 7); if (safe != nullptr) safe->repaint(); return; }
        if (r >= 40 && r < 48)
        {
            static const juce::uint32 cc[8] = { 0xffff2e9a, 0xff3aa0ff, 0xff39d98a, 0xffffd23f, 0xffff8c42, 0xffff4d4d, 0xffa678ff, 0xffffffff };
            safe->anaCustom = r != 40; safe->anaCol = juce::Colour (cc[r - 40]); safe->saveViewCfg(); safe->repaint(); return;
        }
        if (r >= 60 && r < 66) { static const int pc[6] = { 15, 25, 40, 65, 85, 100 }; safe->anaAlphaPct = pc[r - 60]; safe->saveViewCfg(); safe->repaint(); return; }
        if (r == 48 || r == 66)
        {
            struct Box : public juce::Component, private juce::ChangeListener
            {
                Box (juce::Colour c, std::function<void (juce::Colour)> cb) : sel (juce::ColourSelector::showColourspace | juce::ColourSelector::showSliders, 4, 4), onPick (std::move (cb))
                { sel.setCurrentColour (c, juce::dontSendNotification); sel.addChangeListener (this); addAndMakeVisible (sel); setSize (260, 280); }
                ~Box() override { sel.removeChangeListener (this); }
                void resized() override { sel.setBounds (getLocalBounds()); }
                void changeListenerCallback (juce::ChangeBroadcaster*) override { onPick (sel.getCurrentColour().withAlpha ((juce::uint8) 255)); }
                juce::ColourSelector sel; std::function<void (juce::Colour)> onPick;
            };
            struct Sl : public juce::Component
            {
                Sl (int pct, std::function<void (int)> cb) : onChange (std::move (cb))
                {
                    lab.setText (tr ("Opacidad del analizador (%)", "Analyzer opacity (%)"), juce::dontSendNotification); lab.setJustificationType (juce::Justification::centred); addAndMakeVisible (lab);
                    sl.setSliderStyle (juce::Slider::LinearHorizontal); sl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 22); sl.setRange (5.0, 100.0, 1.0); sl.setValue (pct, juce::dontSendNotification);
                    sl.onValueChange = [this] { onChange ((int) sl.getValue()); }; addAndMakeVisible (sl); setSize (280, 70);
                }
                void resized() override { auto b = getLocalBounds().reduced (10, 8); lab.setBounds (b.removeFromTop (20)); sl.setBounds (b.removeFromTop (30)); }
                juce::Label lab; juce::Slider sl; std::function<void (int)> onChange;
            };
            if (r == 48)
                juce::CallOutBox::launchAsynchronously (std::make_unique<Box> (safe->anaCol, [safe] (juce::Colour c) { if (safe != nullptr) { safe->anaCol = c; safe->anaCustom = true; safe->saveViewCfg(); safe->repaint(); } }), safe->presetMenuBtn.getScreenBounds(), nullptr);
            else
                juce::CallOutBox::launchAsynchronously (std::make_unique<Sl> (safe->anaAlphaPct, [safe] (int v) { if (safe != nullptr) { safe->anaAlphaPct = v; safe->saveViewCfg(); safe->repaint(); } }), safe->presetMenuBtn.getScreenBounds(), nullptr);
            return;
        }
        if (r == 32 || r == 33)
        {
            if (r == 32) safe->proc.specViewMode.store (safe->proc.specViewMode.load() == 0 ? 1 : 0);
            else         safe->proc.specScOn.store (! safe->proc.specScOn.load());
            safe->saveViewCfg();
            safe->repaint(); return;
        }
        if (r == 30 || r == 31)
        {
            safe->specFft = (r == 30); safe->specModeBtn.setButtonText (safe->specFft ? "FFT" : "RTA");
            const auto f = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("TIT Audio").getChildFile ("TITCOMP_analyzer.txt");
            f.getParentDirectory().createDirectory(); f.replaceWithText (safe->specFft ? "fft" : "bars"); safe->repaint(); return;
        }
        if (r >= 103 && r <= 112) { safe->dbBox.setSelectedId ((r - 100) - 2, juce::sendNotificationSync); safe->repaint(); return; }
        if (r == 4) { saveAutogainDefault (! autogainDefault()); return; }
        if (r == 5) { if (! configFile().existsAsFile()) saveAutogainDefault (autogainDefault()); configFile().revealToUser(); return; }
        if (r == 8) { if (auto xml = safe->proc.currentStateXml()) { defaultPresetFile().getParentDirectory().createDirectory(); xml->writeTo (defaultPresetFile()); } return; }
        if (r == 9) { defaultPresetFile().deleteFile(); return; }
        const bool saving = (r == 1);
        safe->chooser = std::make_unique<juce::FileChooser> (saving ? tr ("Guardar preset", "Save preset") : tr ("Cargar preset", "Load preset"), presetDir(), "*.titc");
        const int flags = saving ? (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting)
                                 : (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles);
        safe->chooser->launchAsync (flags, [safe, saving] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (safe == nullptr || f == juce::File()) return;
            if (saving)
            {
                if (auto xml = safe->proc.currentStateXml()) xml->writeTo (f.withFileExtension ("titc"));
            }
            else if (auto xml = juce::XmlDocument::parse (f))
                if (xml->hasTagName (safe->proc.apvts.state.getType()))
                    safe->proc.loadStateXml (*xml);
        });
    });
}

void TitCompEditor::saveViewCfg()
{
    const auto vf = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("TIT Audio").getChildFile ("TITCOMP_analyzer_view.txt");
    vf.getParentDirectory().createDirectory();
    juce::String t = juce::String (proc.specViewMode.load() == 0 ? "pre=1" : "pre=0") + "\n" + (proc.specScOn.load() ? "sc=1" : "sc=0") + "\n";
    if (anaCustom) t << "col=" << juce::String::toHexString ((int) anaCol.getARGB()) << "\n";
    t << "alpha=" << anaAlphaPct << "\n";
    vf.replaceWithText (t);
}

void TitCompEditor::askSavePreset()
{
    auto* aw = new juce::AlertWindow (tr ("Guardar preset", "Save preset"), tr ("Nombre del preset:", "Name of the preset:"), juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor ("name", "", "");
    aw->addButton (tr ("Guardar", "Save"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton (tr ("Cancelar", "Cancel"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<TitCompEditor> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw] (int result)
    {
        if (result == 1 && safe != nullptr) safe->savePreset (aw->getTextEditorContents ("name"));
    }), true);
}

void TitCompEditor::resized()
{
    scale = getWidth() / 1100.0;
    auto S = [this] (int v) { return juce::roundToInt ((double) v * scale); };

    eqInKnob.setBounds  (S (2),   S (3),  S (44),  S (44));   // Input general: esquina superior izquierda (0 al centro)
    osBox.setBounds     (S (50),  S (12), S (62),  S (26));
    modeBox.setBounds   (S (116), S (12), S (112), S (26));
    scSrcBox.setBounds  (S (232), S (12), S (100), S (26));
    listenBtn.setBounds (S (336), S (12), S (80),  S (26));
    msBox.setBounds     (S (420), S (12), S (52),  S (26));
    eqLsnBtn.setBounds  (S (476), S (12), S (56),  S (26));
    presetBox.setBounds (S (536), S (12), S (88),  S (26));
    savePresetBtn.setBounds (S (628), S (12), S (54), S (26));
    presetMenuBtn.setBounds (S (686), S (12), S (36), S (26));
    abBtn.setBounds     (S (728), S (12), S (36),  S (26));
    undoBtn.setBounds   (S (768), S (12), S (32),  S (26));
    redoBtn.setBounds   (S (804), S (12), S (32),  S (26));
    autoThrBtn.setBounds  (S (846), S (12), S (96),  S (26));
    autoGainBtn.setBounds (S (946), S (12), S (90),  S (26));
    eqMixKnob.setBounds (S (1042), S (3), S (44),  S (44));   // Mix general: esquina superior derecha
    {
        const auto d = displayArea();
        scWarn.setBounds ((int) d.getX() + S (82), (int) d.getY() + S (6), S (250), S (18));
    }

    for (int i = 0; i < titc::kNumBands; ++i)
        bandButtons[(size_t) i].setBounds (S (44 + i * 46), S (304), S (42), S (26));
    typeBox.setBounds   (S (520), S (304), S (120), S (26));
    onBtn.setBounds     (S (652), S (304), S (56),  S (26));
    deleteBtn.setBounds (S (880), S (304), S (80),  S (26));

    // fila 1: 8 mandos del compresor — fila 2: link, mix, out y los 4 del EQ del sidechain
    layoutKnobs();
    for (int i = 8; i < kNumKnobs; ++i)
    {
        const int row = i < 8 ? 0 : 1;
        const int col = i < 8 ? i : i - 8;
        const int x = S (50 + col * 120);
        const int y = row == 0 ? S (362) : S (512);
        knobs[(size_t) i].l.setFont (juce::Font (juce::FontOptions (13.f * (float) scale)));
        knobs[(size_t) i].l.setBounds (x, y - S (20), S (90), S (18));
        knobs[(size_t) i].s.setBounds (x, y, S (90), S (90));
    }
}
