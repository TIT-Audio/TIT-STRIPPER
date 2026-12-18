#include "PluginEditor.h"
#include "TitLang.h"
static juce::String tr (const char* es, const char* en) { return titlang::tr (es, en); }
#include <BinaryData.h>

// colores de partida de las bandas: 15 base y, a partir de la 16, los mismos con el tono girado
static juce::Colour defSlotColour (int i)
{
    static const juce::uint32 base[15] = { 0xffff3b9a, 0xff3f8cff, 0xff4fd85a, 0xff9b5cf6, 0xffff9a2e, 0xff22d3ee, 0xffffd93b, 0xffff5252, 0xff7dd87f,
                                           0xffb388ff, 0xfff48fb1, 0xff4dd0e1, 0xffffb74d, 0xff90caf9, 0xffe6ee9c };
    return juce::Colour (base[i % 15]).withRotatedHue (0.09f * (float) (i / 15)).withMultipliedBrightness (i >= 15 ? 0.9f : 1.f);
}

using namespace titq;

static const juce::Colour kPink  (0xffff2e9a);
static const juce::Colour kPink2 (0xffff7ac0);
static const char* kKnobIds[]   = { "freq", "gain", "q", "slope", "boost", "atten", "range", "thr", "ratio", "attack", "release", "knee", "scfreq", "scq",
                                     "spthr", "spdepth", "spratio", "spknee", "spatt", "sprel", "spdens", "splo", "sphi", "spscfreq", "spscq" };
static const char* kKnobNames[] = { "Freq", "Gain", "Q", "Slope", "BOOB", "ATTIT", "Range", "Threshold", "Ratio", "Attack", "Release", "Knee", "SC Freq", "SC Q",
                                     "SP Thr", "SP Range", "SP Ratio", "SP Knee", "SP Attack", "SP Release", "SP Density", "SP From", "SP To", "SP SC Freq", "SP SC Q" };

// escala de frecuencias hasta 21k: 20-100 de 20 en 20, 100-1k de 100 en 100, 1k-10k de 1k en 1k, luego 20k y 21k
static const float kFreqLabels[] = { 10.f, 20.f, 40.f, 60.f, 80.f, 100.f, 200.f, 300.f, 400.f, 500.f, 600.f, 700.f,
                                     1000.f, 2000.f, 3000.f, 4000.f, 5000.f, 6000.f, 7000.f, 8000.f, 9000.f, 10000.f,
                                     20000.f, 21000.f, 30000.f };
static const int kNumFreqLabels = (int) (sizeof (kFreqLabels) / sizeof (float));

static juce::String fmtFreq (float f)
{
    return f >= 1000.f ? juce::String ((int) std::lround (f / 1000.f)) + "k" : juce::String ((int) std::lround (f));
}
static juce::String fmtDb (float db)
{
    const juce::String num = juce::String (std::abs (db), std::abs (db) == std::floor (std::abs (db)) ? 0 : 1);
    return db > 0.f ? "+" + num : (db < 0.f ? "-" + num : num);
}

// =====================================================================================================
//  Menú de configuración de clics / dobles clics + presets .json
// =====================================================================================================
// ---- registro de rendimiento (solo si existe el archivo "perflog.txt" junto a los ajustes de TIT Q): escribe cada 2 s cuanto tardan el dibujo, el temporizador y el arrastre ----
namespace
{
    struct PerfStat { double sum = 0, mx = 0; int n = 0; void add (double ms) { sum += ms; mx = juce::jmax (mx, ms); ++n; } void reset() { *this = {}; } };
    PerfStat gPaint, gTimer, gDrag; double gLastTick = 0, gMaxGap = 0, gLastFlush = 0; int gOn = -1;
    struct PerfScope
    {
        PerfStat& st; double t0;
        explicit PerfScope (PerfStat& s) : st (s), t0 (juce::Time::getMillisecondCounterHiRes()) {}
        ~PerfScope() { st.add (juce::Time::getMillisecondCounterHiRes() - t0); }
    };
    void perfTick (bool gpu, int sr)
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (gOn < 0 || now - gLastFlush > 30000.0) gOn = TitQProcessor::settingsFile().getSiblingFile ("perflog.txt").existsAsFile() ? 1 : 0;
        if (gOn != 1) { gLastTick = now; return; }
        if (gLastTick > 0) gMaxGap = juce::jmax (gMaxGap, now - gLastTick);
        gLastTick = now;
        if (now - gLastFlush < 2000.0) return;
        gLastFlush = now;
        auto f = [] (const PerfStat& p) { return juce::String (p.n) + " x media " + juce::String (p.n ? p.sum / p.n : 0.0, 2) + " ms, max " + juce::String (p.mx, 1) + " ms"; };
        const auto line = juce::Time::getCurrentTime().toString (false, true) + " | GPU " + (gpu ? "si" : "no") + " | fs " + juce::String (sr)
                        + " | dibujo: " + f (gPaint) + " | temporizador: " + f (gTimer) + " | arrastre: " + f (gDrag) + " | mayor parada entre fotogramas " + juce::String (gMaxGap, 0) + " ms\n";
        TitQProcessor::settingsFile().getSiblingFile ("perflog.txt").appendText (line);
        gPaint.reset(); gTimer.reset(); gDrag.reset(); gMaxGap = 0;
    }
}

namespace
{
class SettingsPanel : public juce::Component
{
public:
    explicit SettingsPanel (TitQProcessor& p) : proc (p)
    {
        setSize (640, 600);

        auto label = [this] (juce::Label& l, const juce::String& t)
        {
            l.setText (t, juce::dontSendNotification);
            l.setJustificationType (juce::Justification::centredLeft);
            addAndMakeVisible (l);
        };
        label (lblType,   tr ("Tipo de una banda nueva", "Type of a new band"));
        label (lblSlope,  tr ("Pendiente de una banda nueva (dB/oct)", "Slope of a new band (dB/oct)"));
        label (lblBand,   tr ("El doble clic sobre una banda hace", "Double-click on a band does"));
        label (lblWheel,  tr ("Sensibilidad de la rueda del raton (Q, pendiente de los cortes, sidechain...)", "Mouse wheel sensitivity (Q, cut slope, sidechain...)"));
        label (lblMeter,   tr ("Medidor con el que arranca", "Meter at startup"));
        label (lblAnView,  tr ("Señales del analizador", "Analyzer signals"));
        label (lblAnSc,    tr ("Ver el sidechain externo", "Show the external sidechain"));
        label (lblStartDb, tr ("Escala de dB al arrancar", "dB scale at startup"));
        label (lblFps,     tr ("Fotogramas por segundo de la interfaz", "Interface frames per second"));
        label (lblSpMeter, tr ("Velocidad del medidor del umbral (THR) en SP y Dynamic (fotogramas por segundo)", "Threshold (THR) meter speed in SP and Dynamic (frames per second)"));
        label (lblGrow,    tr ("Escala de dB al arrastrar una banda", "dB scale when dragging a band"));
        label (lblHzMin,   tr ("Frecuencia mínima de la gráfica (Hz)", "Graph minimum frequency (Hz)"));
        label (lblHzMax,   tr ("Frecuencia máxima de la gráfica (Hz)", "Graph maximum frequency (Hz)"));
        { static const int mins[4] = { 10, 20, 30, 50 }; static const int maxs[5] = { 20000, 21000, 24000, 30000, 40000 };
          for (int k = 0; k < 4; ++k) hzMinBox.addItem (juce::String (mins[k]) + " Hz" + (mins[k] == 20 ? tr ("  (por defecto)", "  (default)") : juce::String()), k + 1);
          for (int k = 0; k < 5; ++k) hzMaxBox.addItem (juce::String (maxs[k]) + " Hz" + (maxs[k] == 21000 ? tr ("  (por defecto)", "  (default)") : juce::String()), k + 1);
          { int cur = TitQProcessor::settingInt ("hzMin", 20), best = 1; for (int k = 0; k < 4; ++k) if (mins[k] <= cur) best = k; hzMinBox.setSelectedId (best + 1, juce::dontSendNotification); }
          { int cur = TitQProcessor::settingInt ("hzMax", 21000), best = 1; for (int k = 0; k < 5; ++k) if (maxs[k] <= cur) best = k; hzMaxBox.setSelectedId (best + 1, juce::dontSendNotification); }
          hzMinBox.onChange = [this] { static const int m[4] = { 10, 20, 30, 50 }; TitQProcessor::setSettingInt ("hzMin", m[juce::jlimit (0, 3, hzMinBox.getSelectedId() - 1)]); };
          hzMaxBox.onChange = [this] { static const int m[5] = { 20000, 21000, 24000, 30000, 40000 }; TitQProcessor::setSettingInt ("hzMax", m[juce::jlimit (0, 4, hzMaxBox.getSelectedId() - 1)]); };
          addAndMakeVisible (hzMinBox); addAndMakeVisible (hzMaxBox); }
        // ---- transparencias (se aplican en vivo) ----
        auto opSlider = [this, &label] (juce::Slider& sl, juce::Label& l, const juce::String& txt, const char* key, int def, int maxV)
        {
            label (l, txt);
            sl.setSliderStyle (juce::Slider::LinearHorizontal);
            sl.setRange (0.0, (double) maxV, 1.0);
            sl.setTextValueSuffix (" %");
            sl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 58, 20);
            sl.setValue (TitQProcessor::settingInt (key, def), juce::dontSendNotification);
            sl.onValueChange = [&sl, key] { TitQProcessor::setSettingInt (key, (int) sl.getValue()); };
            addAndMakeVisible (sl);
        };
        label (lblShrink, tr ("Escala de dB cuando ya no hace falta", "dB scale when it is no longer needed"));
        shrinkBox.addItem (tr ("Baja sola (por defecto)", "Shrinks by itself (default)"), 1); shrinkBox.addItem (tr ("Se queda donde ha subido", "Stays where it grew"), 2);
        shrinkBox.setSelectedId (TitQProcessor::settingInt ("dbShrink", 1) == 1 ? 1 : 2, juce::dontSendNotification);
        shrinkBox.onChange = [this] { TitQProcessor::setSettingInt ("dbShrink", shrinkBox.getSelectedId() == 1 ? 1 : 0); };
        addAndMakeVisible (shrinkBox);
        label (lblAnimMs, tr ("Duración del deslizamiento entre escalas", "Duration of the slide between scales"));
        animMsSl.setSliderStyle (juce::Slider::LinearHorizontal); animMsSl.setRange (50.0, 2000.0, 10.0); animMsSl.setTextValueSuffix (" ms");
        animMsSl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 66, 20);
        animMsSl.setValue (TitQProcessor::settingInt ("dbAnimMs", 400), juce::dontSendNotification);
        animMsSl.onValueChange = [this] { TitQProcessor::setSettingInt ("dbAnimMs", (int) animMsSl.getValue()); };
        addAndMakeVisible (animMsSl);
        label (lblDefRange, tr ("Rango por defecto al activar Dynamic", "Default range when Dynamic is switched on"));
        defRangeSl.setSliderStyle (juce::Slider::LinearHorizontal); defRangeSl.setRange (1.0, 30.0, 1.0); defRangeSl.setTextValueSuffix (" dB");
        defRangeSl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 66, 20);
        defRangeSl.setValue (TitQProcessor::settingInt ("defRange", 2), juce::dontSendNotification);
        defRangeSl.onValueChange = [this] { TitQProcessor::setSettingInt ("defRange", (int) defRangeSl.getValue()); };
        addAndMakeVisible (defRangeSl);
        label (lblDefSpRange, tr ("Rango por defecto al activar SP", "Default range when SP is switched on"));
        defSpRangeSl.setSliderStyle (juce::Slider::LinearHorizontal); defSpRangeSl.setRange (1.0, 30.0, 1.0); defSpRangeSl.setTextValueSuffix (" dB");
        defSpRangeSl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 66, 20);
        defSpRangeSl.setValue (TitQProcessor::settingInt ("defSpRange", 2), juce::dontSendNotification);
        defSpRangeSl.onValueChange = [this] { TitQProcessor::setSettingInt ("defSpRange", (int) defSpRangeSl.getValue()); };
        addAndMakeVisible (defSpRangeSl);
        label (lblPopupMs, tr ("Tiempo que se queda el indicador del nodo", "How long the node indicator stays"));
        popupMsSl.setSliderStyle (juce::Slider::LinearHorizontal); popupMsSl.setRange (0.0, 3000.0, 50.0); popupMsSl.setTextValueSuffix (" ms");
        popupMsSl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 66, 20);
        popupMsSl.setValue (TitQProcessor::settingInt ("popupMs", 800), juce::dontSendNotification);
        popupMsSl.onValueChange = [this] { TitQProcessor::setSettingInt ("popupMs", (int) popupMsSl.getValue()); };
        addAndMakeVisible (popupMsSl);
        label (lblGrowMs, tr ("Velocidad de escala al arrastrar", "Scale speed when dragging"));
        growMsSl.setSliderStyle (juce::Slider::LinearHorizontal); growMsSl.setRange (100.0, 3000.0, 50.0); growMsSl.setTextValueSuffix (" ms");
        growMsSl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 66, 20);
        growMsSl.setValue (TitQProcessor::settingInt ("dbGrowMs", 600), juce::dontSendNotification);
        growMsSl.onValueChange = [this] { TitQProcessor::setSettingInt ("dbGrowMs", (int) growMsSl.getValue()); };
        addAndMakeVisible (growMsSl);
        opSlider (opPanel,  lblOpPanel,  tr ("Opacidad del fondo del panel de la banda", "Band panel background opacity"), "opPanel", 30, 100);
        opSlider (opFill,   lblOpFill,   tr ("Opacidad del relleno de cada banda", "Opacity of each band's fill"), "opFill", 100, 200);
        opSlider (opShadow, lblOpShadow, tr ("Opacidad de las sombras", "Opacity of the shadows"), "opShadow", 100, 200);
        opSlider (opNode,   lblOpNode,   tr ("Opacidad del indicador del nodo (Hz/dB/Q)", "Node indicator opacity (Hz/dB/Q)"), "opNode", 45, 100);
        opSlider (opSpec,   lblOpSpec,   tr ("Opacidad del espectro (analizador)", "Spectrum (analyzer) opacity"), "opSpec", 100, 300);
        label (lblAg,      tr ("Autogain al crear el plugin", "Auto Gain when the plugin is created"));
        agBox.addItem (tr ("Apagado (por defecto)", "Off (default)"), 1); agBox.addItem (tr ("Encendido", "On"), 2);
        agBox.setSelectedId (TitQProcessor::settingInt ("autogain", 0) == 1 ? 2 : 1, juce::dontSendNotification);
        agBox.onChange = [this] { TitQProcessor::setSettingInt ("autogain", agBox.getSelectedId() - 1); };
        addAndMakeVisible (agBox);
        label (lblLang, tr ("Idioma", "Language"));
        langBox.addItem ("English", 1); langBox.addItem (juce::String::fromUTF8 ("Espa\xC3\xB1ol"), 2);
        langBox.setSelectedId (titlang::isEn() ? 1 : 2, juce::dontSendNotification);
        langBox.onChange = [this] { titlang::setEn (langBox.getSelectedId() == 1); if (auto* p = getParentComponent()) p->repaint(); };
        addAndMakeVisible (langBox);
        meterBox.addItem ("FFT", 1); meterBox.addItem ("RTA", 2);
        meterBox.setSelectedId (TitQProcessor::settingInt ("analyzerDefault", 0) == 1 ? 2 : 1, juce::dontSendNotification);
        meterBox.onChange = [this] { TitQProcessor::setSettingInt ("analyzerDefault", meterBox.getSelectedId() - 1); };
        { static const int sc[4] = { 3, 6, 12, 30 }; const int cur = TitQProcessor::settingInt ("dbStart", 12);
          for (int k = 0; k < 4; ++k) startDbBox.addItem (juce::String (juce::CharPointer_UTF8 ("\xc2\xb1")) + juce::String (sc[k]) + " dB" + (sc[k] == 12 ? tr ("  (por defecto)", "  (default)") : juce::String()), k + 1);
          int best = 2; for (int k = 0; k < 6; ++k) if (sc[k] <= cur) best = k;
          startDbBox.setSelectedId (best + 1, juce::dontSendNotification);
          startDbBox.onChange = [this] { static const int s2[4] = { 3, 6, 12, 30 }; TitQProcessor::setSettingInt ("dbStart", s2[juce::jlimit (0, 3, startDbBox.getSelectedId() - 1)]); }; }
        growBox.addItem (tr ("Fija", "Fixed"), 1); growBox.addItem (tr ("Crece sola al arrastrar (por defecto)", "Grows by itself when dragging (default)"), 2);
        growBox.setSelectedId (TitQProcessor::settingInt ("dbGrow", 1) == 1 ? 2 : 1, juce::dontSendNotification);
        growBox.onChange = [this] { TitQProcessor::setSettingInt ("dbGrow", growBox.getSelectedId() - 1); };
        anViewBox.addItem (tr ("Antes y después (por defecto)", "Before and after (default)"), 1); anViewBox.addItem (tr ("Solo después de procesar", "Only after processing"), 2);
        anViewBox.setSelectedId (TitQProcessor::settingInt ("specView", 0) == 1 ? 2 : 1, juce::dontSendNotification);
        anViewBox.onChange = [this] { const int v = anViewBox.getSelectedId() - 1; proc.specViewMode.store (v); TitQProcessor::setSettingInt ("specView", v); };
        anScBox.addItem (tr ("No", "No"), 1); anScBox.addItem (tr ("Sí: ver las colisiones con la entrada de sidechain (por defecto)", "Yes: see collisions with the sidechain input (default)"), 2);
        anScBox.setSelectedId (TitQProcessor::settingInt ("specSc", 1) == 1 ? 2 : 1, juce::dontSendNotification);
        anScBox.onChange = [this] { const int v = anScBox.getSelectedId() - 1; proc.specScOn.store (v == 1); TitQProcessor::setSettingInt ("specSc", v); };
        fpsBox.addItem (tr ("30 (menos procesador, por defecto)", "30 (less CPU, default)"), 1); fpsBox.addItem (tr ("60 (mas suave)", "60 (smoother)"), 2);
        fpsBox.setSelectedId (TitQProcessor::settingInt ("fps", 30) == 60 ? 2 : 1, juce::dontSendNotification);
        fpsBox.onChange = [this] { TitQProcessor::setSettingInt ("fps", fpsBox.getSelectedId() == 2 ? 60 : 30); };
        for (int v : { 10, 15, 20, 30, 60 }) spMeterBox.addItem (juce::String (v) + (v == 30 ? tr (" (por defecto)", " (default)") : juce::String()), v);
        { const int cur = TitQProcessor::settingInt ("spMeterFps", 30); spMeterBox.setSelectedId (cur == 10 || cur == 15 || cur == 20 || cur == 60 ? cur : 30, juce::dontSendNotification); }
        spMeterBox.onChange = [this] { TitQProcessor::setSettingInt ("spMeterFps", spMeterBox.getSelectedId()); };
        for (auto* c : { &meterBox, &startDbBox, &growBox, &anViewBox, &anScBox, &fpsBox, &spMeterBox }) addAndMakeVisible (*c);
        // ---- colores de las sombras dinámicas (como TIT MB) ----
        label (lblColMode, tr ("Color de la sombra de cada banda", "Colour of each band's shadow"));
        label (lblColors,  tr ("Color de cada banda", "Colour of each band"));
        label (lblRanges,  tr ("Por rango de frecuencia: desde (Hz)  hasta (Hz)  color", "By frequency range: from (Hz)  to (Hz)  colour"));
        colModeBox.addItem (tr ("Por banda (1..32)", "By band (1..32)"), 1); colModeBox.addItem (tr ("Por rango de frecuencia", "By frequency range"), 2);
        colModeBox.setSelectedId (TitQProcessor::settingInt ("colmode", 0) == 1 ? 2 : 1, juce::dontSendNotification);
        colModeBox.onChange = [this] { TitQProcessor::setSettingInt ("colmode", colModeBox.getSelectedId() - 1); };
        addAndMakeVisible (colModeBox);
        label (lblSpMode, tr ("Color del SP", "SP colour"));
        spModeBox.addItem (tr ("Color fijo (blanco por defecto)", "Fixed colour (white by default)"), 1); spModeBox.addItem (tr ("Color de la banda", "Band colour"), 2);
        spModeBox.setSelectedId (TitQProcessor::settingInt ("spcolmode", 0) == 1 ? 2 : 1, juce::dontSendNotification);
        spModeBox.onChange = [this] { TitQProcessor::setSettingInt ("spcolmode", spModeBox.getSelectedId() - 1); };
        addAndMakeVisible (spModeBox);
        label (lblThrM, tr ("Color de la linea de nivel del mando THR (Dynamic y SP)", "THR knob level line colour (Dynamic and SP)"));
        {   const auto sc = TitQProcessor::settingStr ("thrmeter", "");
            thrMBtn.setColour (juce::TextButton::buttonColourId, sc.isNotEmpty() ? juce::Colour::fromString (sc) : juce::Colours::white);
            thrMBtn.setButtonText (tr ("Elegir", "Pick")); thrMBtn.setColour (juce::TextButton::textColourOffId, juce::Colours::black);
            addAndMakeVisible (thrMBtn); }
        label (lblAnPost, tr ("Color del espectro (despues de ecualizar)", "Spectrum colour (after EQ)"));
        label (lblAnPre,  tr ("Color del espectro (antes de ecualizar)", "Spectrum colour (before EQ)"));
        label (lblAnScC,  tr ("Color del espectro del sidechain externo", "External sidechain spectrum colour"));
        {   struct D { juce::TextButton* b; const char* key; juce::uint32 def; };
            for (auto d : { D { &anPostBtn, "anapost", 0xffff5fb0u }, D { &anPreBtn, "anapre", 0xffffffffu }, D { &anScBtn, "anasc", 0xff4fc3ffu } })
            {   const auto sc = TitQProcessor::settingStr (d.key, "");
                d.b->setColour (juce::TextButton::buttonColourId, sc.isNotEmpty() ? juce::Colour::fromString (sc) : juce::Colour (d.def));
                d.b->setButtonText (tr ("Elegir", "Pick")); d.b->setColour (juce::TextButton::textColourOffId, juce::Colours::black);
                addAndMakeVisible (*d.b); } }
        label (lblSpCol, tr ("Color fijo del SP", "Fixed SP colour"));
        {   const auto sc = TitQProcessor::settingStr ("spcol", "");
            spColBtn.setColour (juce::TextButton::buttonColourId, sc.isNotEmpty() ? juce::Colour::fromString (sc) : juce::Colours::white);
            spColBtn.setButtonText ("SP"); spColBtn.setColour (juce::TextButton::textColourOffId, juce::Colours::black);
            addAndMakeVisible (spColBtn); }
        label (lblDyMode, tr ("Color de Dynamic", "Dynamic colour"));
        dyModeBox.addItem (tr ("Color de la banda (por defecto)", "Band colour (default)"), 1); dyModeBox.addItem (tr ("Color fijo", "Fixed colour"), 2);
        dyModeBox.setSelectedId (TitQProcessor::settingInt ("dycolmode", 0) == 1 ? 2 : 1, juce::dontSendNotification);
        dyModeBox.onChange = [this] { TitQProcessor::setSettingInt ("dycolmode", dyModeBox.getSelectedId() - 1); };
        addAndMakeVisible (dyModeBox);
        label (lblDyCol, tr ("Color fijo de Dynamic", "Fixed Dynamic colour"));
        {   const auto sc = TitQProcessor::settingStr ("dycol", "");
            dyColBtn.setColour (juce::TextButton::buttonColourId, sc.isNotEmpty() ? juce::Colour::fromString (sc) : juce::Colour (0xffff3fb0));
            dyColBtn.setButtonText ("Dyn"); dyColBtn.setColour (juce::TextButton::textColourOffId, juce::Colours::black);
            addAndMakeVisible (dyColBtn); }
                static const juce::uint32 defr[6] = { 0xffff3b3b, 0xffff9a2e, 0xffffd93b, 0xff4fd85a, 0xff3f8cff, 0xff9b5cf6 };
        static const double defLo[6] = { 20, 100, 400, 1500, 5000, 12000 }, defHi[6] = { 100, 400, 1500, 5000, 12000, 21000 };
        auto pickColour = [this] (juce::TextButton& btn, std::function<void (juce::Colour)> save)
        {
            struct Sel : public juce::ColourSelector, private juce::ChangeListener {
                Sel (juce::Colour c, std::function<void (juce::Colour)> f) : juce::ColourSelector (juce::ColourSelector::showColourspace | juce::ColourSelector::showSliders), cb (std::move (f))
                { setCurrentColour (c); addChangeListener (this); setSize (260, 260); }
                ~Sel() override { removeChangeListener (this); }
                void changeListenerCallback (juce::ChangeBroadcaster*) override { cb (getCurrentColour()); }
                std::function<void (juce::Colour)> cb; };
            juce::CallOutBox::launchAsynchronously (std::make_unique<Sel> (btn.findColour (juce::TextButton::buttonColourId), [&btn, save] (juce::Colour c) { btn.setColour (juce::TextButton::buttonColourId, c); btn.repaint(); save (c); }), btn.getScreenBounds(), nullptr);
        };
        thrMBtn.onClick = [this, pickColour] { pickColour (thrMBtn, [] (juce::Colour c) { TitQProcessor::setSettingStr ("thrmeter", c.toString()); }); };
        anPostBtn.onClick = [this, pickColour] { pickColour (anPostBtn, [] (juce::Colour c) { TitQProcessor::setSettingStr ("anapost", c.toString()); }); };
        anPreBtn.onClick  = [this, pickColour] { pickColour (anPreBtn,  [] (juce::Colour c) { TitQProcessor::setSettingStr ("anapre",  c.toString()); }); };
        anScBtn.onClick   = [this, pickColour] { pickColour (anScBtn,   [] (juce::Colour c) { TitQProcessor::setSettingStr ("anasc",   c.toString()); }); };
        spColBtn.onClick = [this, pickColour] { pickColour (spColBtn, [] (juce::Colour c) { TitQProcessor::setSettingStr ("spcol", c.toString()); }); };
        dyColBtn.onClick = [this, pickColour] { pickColour (dyColBtn, [] (juce::Colour c) { TitQProcessor::setSettingStr ("dycol", c.toString()); }); };
        for (int i = 0; i < titq::kNumBands; ++i)
        {
            const auto sc = TitQProcessor::settingStr ("col" + juce::String (i + 1), "");
            colBtn[i].setButtonText (juce::String (i + 1));
            colBtn[i].setColour (juce::TextButton::buttonColourId, sc.isNotEmpty() ? juce::Colour::fromString (sc) : defSlotColour (i));
            colBtn[i].setColour (juce::TextButton::textColourOffId, juce::Colours::black);
            colBtn[i].onClick = [this, i, pickColour] { pickColour (colBtn[i], [i] (juce::Colour c) { TitQProcessor::setSettingStr ("col" + juce::String (i + 1), c.toString()); }); };
            addAndMakeVisible (colBtn[i]);
        }
        for (int i = 0; i < 6; ++i)
        {
            auto t = juce::StringArray::fromTokens (TitQProcessor::settingStr ("rng" + juce::String (i + 1), ""), ",", "");
            const bool has = t.size() == 3;
            rngFrom[i].setText (has ? t[0] : juce::String ((int) defLo[i]), false); rngTo[i].setText (has ? t[1] : juce::String ((int) defHi[i]), false);
            rngBtn[i].setColour (juce::TextButton::buttonColourId, has ? juce::Colour::fromString (t[2]) : juce::Colour (defr[i]));
            for (auto* e : { &rngFrom[i], &rngTo[i] }) { e->setInputRestrictions (6, "0123456789."); e->setJustification (juce::Justification::centred); addAndMakeVisible (*e); }
            auto save = [this, i] { TitQProcessor::setSettingStr ("rng" + juce::String (i + 1), rngFrom[i].getText() + "," + rngTo[i].getText() + "," + rngBtn[i].findColour (juce::TextButton::buttonColourId).toString()); };
            rngFrom[i].onFocusLost = save; rngFrom[i].onReturnKey = save; rngTo[i].onFocusLost = save; rngTo[i].onReturnKey = save;
            rngBtn[i].onClick = [this, i, pickColour, save] { pickColour (rngBtn[i], [save] (juce::Colour) { save(); }); };
            addAndMakeVisible (rngBtn[i]);
        }
        label (lblZones,  tr ("Zonas de clic: clic aqui (Hz y dB) = crea esta banda", "Click zones: click here (Hz and dB) = get this band"));

        addAndMakeVisible (presetBox);
        addAndMakeVisible (defaultBtn); addAndMakeVisible (saveBtn); addAndMakeVisible (deleteBtn); addAndMakeVisible (folderBtn);
        nameEd.setTextToShowWhenEmpty (tr ("nombre del preset", "preset name"), juce::Colours::grey);
        addAndMakeVisible (nameEd);

        { juce::StringArray a = titq::typeNames(); a.removeString ("All Pass"); newTypeBox.addItemList (a, 1); }   // All Pass ya no se ofrece (los presets antiguos que lo usan siguen funcionando)
        bandBox.addItemList (ClickConfig::bandClickActions(), 1);
        for (auto* c : { &newTypeBox, &bandBox }) addAndMakeVisible (*c);

        for (auto* s : { &newSlope })
        {
            s->setSliderStyle (juce::Slider::LinearHorizontal);
            s->setRange (0.0, 120.0, 1.0);
            s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 50, 20);
            addAndMakeVisible (*s);
        }
        wheelSpeed.setSliderStyle (juce::Slider::LinearHorizontal);
        wheelSpeed.setRange (0.2, 4.0, 0.1);
        wheelSpeed.setTextBoxStyle (juce::Slider::TextBoxRight, false, 50, 20);
        addAndMakeVisible (wheelSpeed);
        animPanelTgl.setButtonText (tr ("Animación suave al abrir/cerrar secciones del panel", "Smooth animation when opening/closing panel sections"));
        animPanelTgl.setToggleState (TitQProcessor::settingInt ("animPanel", 1) == 1, juce::dontSendNotification);
        animPanelTgl.onClick = [this] { TitQProcessor::setSettingInt ("animPanel", animPanelTgl.getToggleState() ? 1 : 0); };
        addAndMakeVisible (animPanelTgl);
        wheelOn.setButtonText (tr ("La rueda del raton sobre una banda cambia su Q (o la pendiente en Low Cut / High Cut)", "Mouse wheel over a band changes its Q (or the slope on Low Cut / High Cut)"));
        addAndMakeVisible (wheelOn);
        gainClick.setButtonText (tr ("La banda nueva toma la ganancia donde hago clic", "New band gets the gain where I click"));
        addAndMakeVisible (gainClick);

        // ---- zonas ----
        for (int i = 0; i < ClickConfig::kNumZones; ++i)
        {
            auto& z = rows[(size_t) i];
            label (z.name, ClickConfig::zoneName (i));
            z.action.addItemList (ClickConfig::zoneActions(), 1);
            z.clicks.addItem (tr ("1 clic", "1 click"), 1);
            z.clicks.addItem (tr ("2 clics", "2 clicks"), 2);
            z.slope.setSliderStyle (juce::Slider::LinearHorizontal);
            z.slope.setRange (0.0, 120.0, 1.0);
            z.slope.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 20);
            for (auto* c : { &z.action, &z.clicks }) addAndMakeVisible (*c);
            addAndMakeVisible (z.slope);
            const juce::String t[] = { "Hz", tr ("a", "to"), "dB", tr ("a", "to") };
            for (int k = 0; k < 4; ++k) { label (z.lbl[k], t[k]); }
            for (int k = 0; k < 4; ++k) { z.ed[k].setJustification (juce::Justification::centred); addAndMakeVisible (z.ed[k]); }

            auto& c = proc.clickConfig;
            z.action.onChange = [this, i, &c] { c.zones[i].action = ClickConfig::zoneActions()[rows[(size_t) i].action.getSelectedItemIndex()]; };
            z.clicks.onChange = [this, i, &c] { c.zones[i].clicks = rows[(size_t) i].clicks.getSelectedId(); };
            z.slope.onValueChange = [this, i, &c] { c.zones[i].slope = rows[(size_t) i].slope.getValue(); };
            auto commit = [this, i, &c]
            {
                auto& zz = rows[(size_t) i];
                auto& d = c.zones[i];
                const double a = juce::jlimit (1.0, 40000.0, zz.ed[0].getText().getDoubleValue());
                const double b = juce::jlimit (1.0, 40000.0, zz.ed[1].getText().getDoubleValue());
                const double e = juce::jlimit (-60.0, 60.0, zz.ed[2].getText().getDoubleValue());
                const double f = juce::jlimit (-60.0, 60.0, zz.ed[3].getText().getDoubleValue());
                if (a < b) { d.minHz = a; d.maxHz = b; }
                if (e < f) { d.minDb = e; d.maxDb = f; }
                refreshControls();
            };
            for (auto& ed : z.ed) { ed.onReturnKey = commit; ed.onFocusLost = commit; }
        }

        // ---- cambios: se aplican al momento sobre la configuración activa ----
        auto& c = proc.clickConfig;
        newTypeBox.onChange = [this, &c] { c.newBandType = newTypeBox.getText(); };
        newSlope.onValueChange  = [this, &c] { c.newBandSlope  = newSlope.getValue(); };
        bandBox.onChange = [this, &c] { c.bandDoubleClick = ClickConfig::bandClickActions()[bandBox.getSelectedItemIndex()]; };
        gainClick.onClick = [this, &c] { c.gainFromClick = gainClick.getToggleState(); };
        wheelOn.onClick = [this, &c] { c.wheelQ = wheelOn.getToggleState(); };
        wheelSpeed.onValueChange = [this, &c] { c.wheelQSpeed = wheelSpeed.getValue(); };

        // ---- presets ----
        presetBox.onChange = [this]
        {
            const int i = presetBox.getSelectedItemIndex();
            if (! juce::isPositiveAndBelow (i, files.size())) return;
            proc.clickConfig = ClickConfig::load (files[i]);
            proc.clickPresetName = files[i].getFileNameWithoutExtension();
            nameEd.setText (proc.clickPresetName, juce::dontSendNotification);
            refreshControls();
        };
        saveBtn.onClick = [this]
        {
            const auto name = nameEd.getText().trim();
            if (name.isEmpty()) return;
            const auto f = ClickConfig::fileFor (name);
            ClickConfig::save (f, proc.clickConfig);
            proc.clickPresetName = f.getFileNameWithoutExtension();
            refreshPresetList();
        };
        defaultBtn.onClick = [this]
        {
            auto name = nameEd.getText().trim();
            if (name.isEmpty()) name = proc.clickPresetName;
            const auto f = ClickConfig::fileFor (name);
            if (! f.existsAsFile()) ClickConfig::save (f, proc.clickConfig);
            proc.clickPresetName = f.getFileNameWithoutExtension();
            ClickConfig::setDefaultName (proc.clickPresetName);
            refreshPresetList();
        };
        deleteBtn.onClick = [this]
        {
            auto name = nameEd.getText().trim();
            if (name.isEmpty()) name = proc.clickPresetName;
            const auto f = ClickConfig::fileFor (name);
            if (f.existsAsFile())
            {
                f.deleteFile();
                if (ClickConfig::defaultName().equalsIgnoreCase (f.getFileNameWithoutExtension()))
                    ClickConfig::setDefaultName ({});
            }
            refreshPresetList();
        };
        folderBtn.onClick = []
        {
            ClickConfig::presetsFolder().createDirectory();
            ClickConfig::presetsFolder().revealToUser();
        };

        defaultBtn.setButtonText (tr ("Poner por defecto", "Set as Default"));
        saveBtn.setButtonText (tr ("Guardar", "Save"));
        deleteBtn.setButtonText (tr ("Borrar", "Delete"));
        folderBtn.setButtonText (tr ("Abrir carpeta de ajustes", "Open settings folder"));

        nameEd.setText (proc.clickPresetName, juce::dontSendNotification);
        refreshPresetList();
        refreshControls();
        // todos los controles hijos (la pestaña activa decide cuales se ven)
        for (auto* c : getChildren()) allComps.push_back (c);
        layoutTab();
    }

    // ---- pestañas: cada categoria muestra solo sus controles ----
    void setTab (int t) { tab = t; layoutTab(); repaint(); }

    void paint (juce::Graphics& g) override
    {
        g.setFont (juce::Font (juce::FontOptions (13.f, juce::Font::bold)));
        for (const auto& h : heads)
        {
            g.setColour (kPink2);
            g.drawText (h.second, 12, h.first, 616, 20, juce::Justification::centredLeft);
            g.setColour (kPink.withAlpha (0.4f));
            g.drawHorizontalLine (h.first + 21, 12.f, 628.f);
        }
    }

    void resized() override { layoutTab(); }

private:
    void layoutTab()
    {
        if (laying) return;
        laying = true;
        heads.clear();
        // 1) todo oculto; 2) se coloca y muestra solo lo de la pestaña activa
        for (auto* c : allComps) c->setVisible (false);
        const int lx = 12, lw = 260, cx = 280, cw = 348;
        int y = 10;
        auto head = [&] (const juce::String& t) { y += 6; heads.push_back ({ y, t }); y += 30; };
        auto show = [&] (juce::Component& c) { c.setVisible (true); };
        auto row = [&] (juce::Label& l, juce::Component& c) { l.setBounds (lx, y, lw, 26); c.setBounds (cx, y, cw, 26); show (l); show (c); y += 34; };

        if (tab == 0)
        {
            head (tr ("Escala de dB", "dB scale"));
            row (lblStartDb, startDbBox);
            row (lblGrow,    growBox);
            row (lblShrink,  shrinkBox);
            row (lblGrowMs,  growMsSl);
            row (lblAnimMs,  animMsSl);
            head (tr ("Rango al activar Dynamic / SP", "Range when enabling Dynamic / SP"));
            row (lblDefRange, defRangeSl);
            row (lblDefSpRange, defSpRangeSl);
            head (tr ("Gráfica y analizador", "Graph and analyzer"));
            row (lblMeter,   meterBox);
            row (lblAnView,  anViewBox);
            row (lblAnSc,    anScBox);
            row (lblAnPost,  anPostBtn);
            row (lblAnPre,   anPreBtn);
            row (lblAnScC,   anScBtn);
            row (lblThrM,    thrMBtn);
            row (lblPopupMs, popupMsSl);
            row (lblHzMin,   hzMinBox);
            row (lblHzMax,   hzMaxBox);
            head (tr ("General", "General"));
            row (lblAg,      agBox);
            row (lblFps,     fpsBox);
            row (lblSpMeter, spMeterBox);
            row (lblLang,    langBox);
        }
        else if (tab == 1)
        {
            head (tr ("Transparencias", "Transparency"));
            row (lblOpPanel, opPanel); row (lblOpFill, opFill); row (lblOpShadow, opShadow); row (lblOpNode, opNode); row (lblOpSpec, opSpec);
            head (tr ("Animaciones", "Animations"));
            animPanelTgl.setBounds (lx, y, 616, 26); show (animPanelTgl); y += 34;
            head (tr ("Colores de las sombras", "Shadow colours"));
            row (lblColMode, colModeBox);
            row (lblSpMode, spModeBox); row (lblSpCol, spColBtn);
            row (lblDyMode, dyModeBox); row (lblDyCol, dyColBtn);
            lblColors.setBounds (lx, y, 616, 22); show (lblColors); y += 26;
            for (int i = 0; i < titq::kNumBands; ++i) { colBtn[i].setBounds (lx + (i % 8) * 76, y + (i / 8) * 30, 70, 26); show (colBtn[i]); }
            y += 126;
            lblRanges.setBounds (lx, y, 616, 22); show (lblRanges); y += 26;
            for (int i = 0; i < 6; ++i) { rngFrom[i].setBounds (lx, y, 80, 24); rngTo[i].setBounds (lx + 90, y, 80, 24); rngBtn[i].setBounds (lx + 180, y, 70, 24);
                                          show (rngFrom[i]); show (rngTo[i]); show (rngBtn[i]); y += 28; }
        }
        else
        {
            head (tr ("Preajustes de clics", "Click presets"));
            presetBox.setBounds (12, y, 330, 26); defaultBtn.setBounds (350, y, 278, 26); show (presetBox); show (defaultBtn); y += 34;
            nameEd.setBounds (12, y, 330, 26); saveBtn.setBounds (350, y, 130, 26); deleteBtn.setBounds (486, y, 142, 26); show (nameEd); show (saveBtn); show (deleteBtn); y += 34;
            folderBtn.setBounds (12, y, 616, 26); show (folderBtn); y += 34;
            head (tr ("Banda nueva y doble clic", "New band and double-click"));
            row (lblType,  newTypeBox);
            row (lblSlope, newSlope);
            row (lblBand,  bandBox);
            gainClick.setBounds (lx, y, 616, 26); show (gainClick); y += 34;
            head (tr ("Rueda del ratón", "Mouse wheel"));
            wheelOn.setBounds (lx, y, 616, 26); show (wheelOn); y += 34;
            row (lblWheel, wheelSpeed);
            head (tr ("Zonas de clic", "Click zones"));
            lblZones.setBounds (lx, y, 616, 26); show (lblZones); y += 32;
            for (auto& z : rows)
            {
                z.name.setBounds (12, y, 140, 24);
                z.action.setBounds (158, y, 130, 24);
                z.clicks.setBounds (296, y, 100, 24);
                z.slope.setBounds (404, y, 224, 24);
                int x = 158; const int yy = y + 28;
                z.lbl[0].setBounds (x, yy, 26, 24);  x += 28;
                z.ed[0].setBounds (x, yy, 64, 24);   x += 68;
                z.lbl[1].setBounds (x, yy, 22, 24);  x += 24;
                z.ed[1].setBounds (x, yy, 64, 24);   x += 90;
                z.lbl[2].setBounds (x, yy, 26, 24);  x += 28;
                z.ed[2].setBounds (x, yy, 54, 24);   x += 58;
                z.lbl[3].setBounds (x, yy, 22, 24);  x += 24;
                z.ed[3].setBounds (x, yy, 54, 24);
                for (auto* c : { (juce::Component*) &z.name, (juce::Component*) &z.action, (juce::Component*) &z.clicks, (juce::Component*) &z.slope,
                                 (juce::Component*) &z.lbl[0], (juce::Component*) &z.lbl[1], (juce::Component*) &z.lbl[2], (juce::Component*) &z.lbl[3],
                                 (juce::Component*) &z.ed[0], (juce::Component*) &z.ed[1], (juce::Component*) &z.ed[2], (juce::Component*) &z.ed[3] }) show (*c);
                y += 62;
            }
        }
        const int h = y + 12;
        if (getHeight() != h) setSize (640, h);
        laying = false;
    }

private:
    void refreshPresetList()
    {
        files = ClickConfig::listPresets();
        const auto def = ClickConfig::defaultName();
        presetBox.clear (juce::dontSendNotification);
        int selectedIdx = -1;
        for (int i = 0; i < files.size(); ++i)
        {
            const auto stem = files[i].getFileNameWithoutExtension();
            presetBox.addItem (stem + (stem.equalsIgnoreCase (def) ? tr ("   (Por defecto)", "   (Default)") : ""), i + 1);
            if (stem.equalsIgnoreCase (proc.clickPresetName)) selectedIdx = i;
        }
        if (selectedIdx >= 0) presetBox.setSelectedItemIndex (selectedIdx, juce::dontSendNotification);
    }

    void refreshControls()
    {
        const auto& c = proc.clickConfig;
        { juce::StringArray a = titq::typeNames(); a.removeString ("All Pass"); newTypeBox.setSelectedItemIndex (juce::jmax (0, a.indexOf (c.newBandType)), juce::dontSendNotification); }
        newSlope.setValue (c.newBandSlope, juce::dontSendNotification);
        bandBox.setSelectedItemIndex (juce::jmax (0, ClickConfig::bandClickActions().indexOf (c.bandDoubleClick)), juce::dontSendNotification);
        gainClick.setToggleState (c.gainFromClick, juce::dontSendNotification);
        wheelOn.setToggleState (c.wheelQ, juce::dontSendNotification);
        wheelSpeed.setValue (c.wheelQSpeed, juce::dontSendNotification);
        for (int i = 0; i < ClickConfig::kNumZones; ++i)
        {
            auto& z = rows[(size_t) i];
            const auto& d = c.zones[i];
            z.action.setSelectedItemIndex (juce::jmax (0, ClickConfig::zoneActions().indexOf (d.action)), juce::dontSendNotification);
            z.clicks.setSelectedId (d.clicks == 2 ? 2 : 1, juce::dontSendNotification);
            z.slope.setValue (d.slope, juce::dontSendNotification);
            z.ed[0].setText (juce::String (d.minHz, 0), false);
            z.ed[1].setText (juce::String (d.maxHz, 0), false);
            z.ed[2].setText (juce::String (d.minDb, 1), false);
            z.ed[3].setText (juce::String (d.maxDb, 1), false);
        }
    }

    struct ZoneRow
    {
        juce::Label name;
        juce::ComboBox action, clicks;
        juce::Slider slope;
        juce::Label lbl[4];
        juce::TextEditor ed[4];
    };

    TitQProcessor& proc;
    int tab = 0; bool laying = false;
    std::vector<juce::Component*> allComps;
    std::vector<std::pair<int, juce::String>> heads;
    juce::Array<juce::File> files;

    juce::ComboBox anViewBox, anScBox, fpsBox, spMeterBox;
    juce::Label lblAnView, lblAnSc, lblFps, lblSpMeter;
    juce::ComboBox presetBox, newTypeBox, bandBox, meterBox, startDbBox, growBox, colModeBox, agBox, langBox, hzMinBox, hzMaxBox;
    juce::TextButton colBtn[titq::kNumBands], rngBtn[6];
    juce::TextEditor rngFrom[6], rngTo[6];
    juce::Label lblColMode, lblColors, lblRanges, lblSpCol, lblSpMode, lblDyMode, lblDyCol;
    juce::ComboBox spModeBox, dyModeBox;
    juce::TextButton spColBtn, dyColBtn, anPostBtn, anPreBtn, anScBtn, thrMBtn;
    juce::Label lblAnPost, lblAnPre, lblAnScC, lblThrM;
    juce::TextButton defaultBtn, saveBtn, deleteBtn, folderBtn;
    juce::TextEditor nameEd;
    juce::Slider popupMsSl, defRangeSl, defSpRangeSl, newSlope, wheelSpeed, opPanel, opFill, opShadow, opNode, opSpec, growMsSl, animMsSl;
    juce::Label lblGrowMs, lblShrink, lblAnimMs, lblDefRange, lblDefSpRange, lblPopupMs;
    juce::ComboBox shrinkBox;
    juce::Label lblOpPanel, lblOpFill, lblOpShadow, lblOpNode, lblOpSpec;
    juce::ToggleButton gainClick, wheelOn, animPanelTgl;
    juce::Label lblType, lblSlope, lblBand, lblWheel, lblZones, lblMeter, lblStartDb, lblGrow, lblAg, lblLang, lblHzMin, lblHzMax;
    std::array<ZoneRow, ClickConfig::kNumZones> rows;
};

// Ventana de Ajustes: barra de pestañas fija arriba y, debajo, el panel con scroll
class SettingsHost : public juce::Component
{
public:
    SettingsHost (TitQProcessor& p, int height) : panel (new SettingsPanel (p))
    {
        const juce::String names[3] = { tr ("Escala y gráfica", "Scale and graph"), tr ("Apariencia", "Appearance"), tr ("Clics y ratón", "Clicks and mouse") };
        for (int i = 0; i < 3; ++i)
        {
            tabBtn[i].setButtonText (names[i]);
            tabBtn[i].setClickingTogglesState (true);
            tabBtn[i].setRadioGroupId (4711);
            tabBtn[i].setColour (juce::TextButton::buttonColourId, juce::Colour (0xff10040b));
            tabBtn[i].setColour (juce::TextButton::buttonOnColourId, kPink);
            tabBtn[i].setColour (juce::TextButton::textColourOffId, juce::Colour (0xffffd0e8));
            tabBtn[i].setColour (juce::TextButton::textColourOnId, juce::Colours::black);
            tabBtn[i].onClick = [this, i] { panel->setTab (i); vp.setViewPosition (0, 0); };
            addAndMakeVisible (tabBtn[i]);
        }
        tabBtn[0].setToggleState (true, juce::dontSendNotification);
        vp.setViewedComponent (panel, true);
        vp.setScrollBarsShown (true, false);
        addAndMakeVisible (vp);
        setSize (640 + vp.getScrollBarThickness(), height);
    }
    void resized() override
    {
        const int tw = (getWidth() - 8) / 3;
        for (int i = 0; i < 3; ++i) tabBtn[i].setBounds (4 + i * tw, 4, tw - 4, 30);
        vp.setBounds (0, 40, getWidth(), getHeight() - 40);
    }
private:
    SettingsPanel* panel;
    juce::Viewport vp;
    juce::TextButton tabBtn[3];
};
} // namespace

// =====================================================================================================

// Rótulos: caja casi transparente (se ve el fondo), borde rosa fino y letra clara con una sombra suave para que se lea cómodo.
void TitQEditor::TitLaf::drawLabel (juce::Graphics& g, juce::Label& l)
{
    g.fillAll (l.findColour (juce::Label::backgroundColourId).withAlpha (0.f));
    if (l.isBeingEdited()) return;

    const auto b = l.getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (juce::Colour (0xff10040b).withAlpha (0.30f));
    g.fillRoundedRectangle (b, 4.f);
    g.setColour (kPink.withAlpha (0.55f));
    g.drawRoundedRectangle (b, 4.f, 1.f);

    const auto area = l.getLocalBounds().reduced (3, 0);
    const juce::Font font = getLabelFont (l).boldened();
    g.setFont (font);
    g.setColour (juce::Colours::black.withAlpha (0.85f));                 // sombra
    g.drawFittedText (l.getText(), area.translated (1, 1), l.getJustificationType(), 1, l.getMinimumHorizontalScale());
    g.setColour (juce::Colour (0xfffff0f8));                              // letra clara
    g.drawFittedText (l.getText(), area, l.getJustificationType(), 1, l.getMinimumHorizontalScale());
}

// Mando estilo moderno: disco oscuro, aro fino y arco de valor en rosa, con una marca clara (el arco parte del centro si el rango es bipolar)
void TitQEditor::TitLaf::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& sl)
{
    const auto b = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (2.f);
    const float r = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f, cx = b.getCentreX(), cy = b.getCentreY();
    const bool hot = sl.isMouseOverOrDragging() && sl.isEnabled();
    const float th = juce::jmax (2.f, r * 0.13f), ra = r - th * 0.5f;
    g.setColour (juce::Colour (0xff0a0207).withAlpha (0.60f));
    g.fillEllipse (cx - ra + th * 0.6f, cy - ra + th * 0.6f, 2 * (ra - th * 0.6f), 2 * (ra - th * 0.6f));
    juce::Path track; track.addCentredArc (cx, cy, ra, ra, 0.f, a0, a1, true);
    g.setColour (juce::Colours::white.withAlpha (0.16f)); g.strokePath (track, juce::PathStrokeType (th, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    {   // medidor de nivel de entrada alrededor del mando THR (linea fina, de minimo a maximo del recorrido): lo pone el editor en la propiedad "meter" (0..1; <0 = sin medidor)
        const float mv = (float) (double) sl.getProperties().getWithDefault ("meter", -1.0);
        if (mv > 0.002f && sl.isEnabled())
        {
            const float rm = ra - th * 1.05f; juce::Path mp; mp.addCentredArc (cx, cy, rm, rm, 0.f, a0, a0 + juce::jmin (1.f, mv) * (a1 - a0), true);
            g.setColour (meterCol.withAlpha (0.95f)); g.strokePath (mp, juce::PathStrokeType (juce::jmax (1.2f, r * 0.06f), juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        }
    }
    const float ang = a0 + pos * (a1 - a0);
    const bool bipolar = sl.getMinimum() < 0.0 && sl.getMaximum() > 0.0;
    const float aStart = bipolar ? a0 + (float) sl.valueToProportionOfLength (0.0) * (a1 - a0) : a0;
    juce::Path val; val.addCentredArc (cx, cy, ra, ra, 0.f, juce::jmin (aStart, ang), juce::jmax (aStart, ang), true);
    g.setColour ((hot ? kPink2 : kPink).withAlpha (sl.isEnabled() ? 1.f : 0.3f));
    g.strokePath (val, juce::PathStrokeType (th, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const float ri = ra - th * 1.6f;
    juce::Line<float> ln (cx + std::sin (ang) * ri * 0.35f, cy - std::cos (ang) * ri * 0.35f, cx + std::sin (ang) * ri, cy - std::cos (ang) * ri);
    g.setColour (juce::Colour (0xfffff0f8).withAlpha (hot ? 1.f : 0.85f));
    g.drawLine (ln, juce::jmax (1.5f, r * 0.08f));
}

void TitQEditor::TitLaf::drawToggleButton (juce::Graphics& g, juce::ToggleButton& btn, bool highlighted, bool)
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
    if (on)
    {
        g.setColour (kPink);
        g.fillRoundedRectangle (box.reduced (3.f), 2.f);
    }

    const auto area = juce::Rectangle<int> ((int) (box.getRight() + 6.f), 0, juce::jmax (0, (int) (b.getRight() - box.getRight() - 8.f)), btn.getHeight());
    g.setFont (juce::Font (juce::FontOptions (b.getHeight() * 0.5f, juce::Font::bold)));
    g.setColour (juce::Colours::black.withAlpha (0.85f));
    g.drawFittedText (btn.getButtonText(), area.translated (1, 1), juce::Justification::centredLeft, 1);
    g.setColour (juce::Colour (0xfffff0f8));
    g.drawFittedText (btn.getButtonText(), area, juce::Justification::centredLeft, 1);
}

TitQEditor::TitLaf::TitLaf()
{
    const auto dark = juce::Colour (0xff14060f);
    setColour (juce::ResizableWindow::backgroundColourId, juce::Colour (0xff1b0a14));
    setColour (juce::Slider::rotarySliderFillColourId, kPink);
    setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff4a1530));
    setColour (juce::Slider::thumbColourId, kPink2);
    setColour (juce::Slider::trackColourId, kPink);
    setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
    setColour (juce::Slider::textBoxBackgroundColourId, dark.withAlpha (0.6f));
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, kPink2);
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
    setColour (juce::ToggleButton::textColourId, juce::Colours::white);
    setColour (juce::ToggleButton::tickColourId, kPink);
    setColour (juce::ToggleButton::tickDisabledColourId, juce::Colour (0xff6a2a4a));
    setColour (juce::TextEditor::backgroundColourId, dark);
    setColour (juce::TextEditor::textColourId, juce::Colours::white);
    setColour (juce::TextEditor::outlineColourId, kPink);
    setColour (juce::TextEditor::focusedOutlineColourId, kPink2);
}

TitQEditor::TitQEditor (TitQProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&laf);
    background = juce::ImageCache::getFromMemory (BinaryData::background_jpg, BinaryData::background_jpgSize);

    // ---- globales ----
    osBox.addItemList (juce::StringArray { "OS: Off", "OS: 2x", "OS: 4x", "OS: 8x" }, 1);
    addAndMakeVisible (osBox);
    osAtt = std::make_unique<ComboAtt> (proc.apvts, "os", osBox);
    osBox.setTooltip (tr ("Sobremuestreo (solo en modo de fase minima)", "Oversampling (only in Minimum phase mode)"));

    // fase: Minimum (filtros normales) o Linear (sin desfase, con latencia). La calidad fija la longitud del filtro lineal.
    phaseBox.addItemList (juce::StringArray { "Phase: Min", "Phase: Linear", "Phase: Mixed" }, 1);
    phaseBox.setTooltip (tr ("Minima: filtros normales, sin latencia.  Lineal: sin desfase, anade latencia (se informa al host).  Mixta: fase minima en graves, fase lineal en agudos (misma latencia que Lineal)", "Minimum: normal filters, no latency.  Linear: no phase shift, adds latency (reported to the host).  Mixed: minimum phase in the bass, linear phase in the highs (same latency as Linear)"));
    addAndMakeVisible (phaseBox);
    phaseAtt = std::make_unique<ComboAtt> (proc.apvts, "phase", phaseBox);
    lpqBox.addItemList (juce::StringArray { "Low", "Medium", "High", "Max" }, 1);
    lpqBox.setTooltip (tr ("Calidad de fase lineal: un filtro mas largo es mas preciso en graves pero anade mas latencia", "Linear phase quality: a longer filter is more precise in the bass but adds more latency"));
    addAndMakeVisible (lpqBox);
    lpqAtt = std::make_unique<ComboAtt> (proc.apvts, "lpq", lpqBox);

    {   // selector de escala de dB (esquina superior derecha): ±3 ... ±30 dB, como TIT MB; arranca en el valor elegido en Settings (12 por defecto)
        const juce::String pm { juce::CharPointer_UTF8 ("\xc2\xb1") };
        static const int sc[4] = { 3, 6, 12, 30 };
        for (int k = 0; k < 4; ++k) dbBox.addItem (pm + juce::String (sc[k]) + " dB", k + 1);
        gScale = (double) juce::jlimit (3, 30, TitQProcessor::settingInt ("dbStart", 12));
        int best = 2; for (int k = 0; k < 4; ++k) if (sc[k] <= gScale) best = k;
        gScale = sc[best]; baseScale = gScale; gShown = gScale;
        dbBox.setSelectedId (best + 1, juce::dontSendNotification);
        dbBox.onChange = [this] { static const int s2[4] = { 3, 6, 12, 30 }; const int i = dbBox.getSelectedId() - 1; if (i >= 0 && i < 4) { gScale = s2[i]; baseScale = s2[i]; repaint(); } };
        addAndMakeVisible (dbBox);
    }

    reloadColours();
    outSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    outSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 72, 20);
    addAndMakeVisible (outSlider);
    outLabel.setText ("Out", juce::dontSendNotification);
    addAndMakeVisible (outLabel);
    outAtt = std::make_unique<SliderAtt> (proc.apvts, "out", outSlider);

    {   // analizador: FFT (curva) o barritas (RTA); la eleccion se recuerda
        specFft = TitQProcessor::settingInt ("analyzerDefault", 0) == 0;   // medidor con el que arranca (Settings): 0 = FFT, 1 = RTA
        specModeBtn.setButtonText (specFft ? "FFT" : "RTA"); specModeBtn.setTooltip (tr ("Analizador: FFT (curva) o RTA (barritas)", "Analyzer: FFT (curve) or RTA (bars)"));
        specModeBtn.onClick = [this] { specFft = ! specFft; specModeBtn.setButtonText (specFft ? "FFT" : "RTA"); repaint(); };
        addAndMakeVisible (specModeBtn);
        meterOn = TitQProcessor::settingInt ("meterOn", 1) == 1;
        proc.specViewMode.store (TitQProcessor::settingInt ("specView", 0) == 1 ? 1 : 0);
        proc.specScOn.store (TitQProcessor::settingInt ("specSc", 1) == 1);
        proc.analyzerOn.store (meterOn);
        meterBtn.setClickingTogglesState (true); meterBtn.setToggleState (meterOn, juce::dontSendNotification);
        meterBtn.setTooltip (tr ("M: enciende o apaga el medidor (FFT/RTA). Apagado ahorra CPU en ordenadores modestos", "M: turn the meter (FFT/RTA) on or off. Off saves CPU on low-end computers"));
        meterBtn.onClick = [this] { meterOn = meterBtn.getToggleState(); proc.analyzerOn.store (meterOn); TitQProcessor::setSettingInt ("meterOn", meterOn ? 1 : 0); specModeBtn.setVisible (meterOn); repaint(); };
        specModeBtn.setVisible (meterOn);
        addAndMakeVisible (meterBtn);
    }
    settingsBtn.onClick = [this] { openSettings(); };
    addAndMakeVisible (settingsBtn);

    // ---- presets del ecualizador (estado completo de las 15 bandas) ----
    addAndMakeVisible (eqPresetBox); addAndMakeVisible (eqSaveBtn); addAndMakeVisible (eqDelBtn);
    eqPresetBox.setTextWhenNothingSelected ("EQ presets");
    eqPresetBox.onChange = [this] { if (eqPresetBox.getSelectedId() > 0) loadEqPreset (eqPresetBox.getText()); };
    eqSaveBtn.onClick = [this] { askSaveEqPreset(); };
    eqDelBtn.onClick  = [this] { askDeleteEqPreset(); };
    addAndMakeVisible (eqMenuBtn);
    eqMenuBtn.onClick = [this] { showPresetMenu(); };
    refreshEqPresets();

    // ---- selector de banda ----
    for (int i = 0; i < kNumBands; ++i)
    {
        auto& b = bandButtons[(size_t) i];
        b.setButtonText (juce::String (i + 1));
        b.setClickingTogglesState (true);
        b.setRadioGroupId (1001);
        b.onClick = [this, i] { selectBand (i); };
        addChildComponent (b);
    }
    bandButtons[0].setToggleState (true, juce::dontSendNotification);

    typeBox.addItemList (typeNames(), 1);
    { juce::StringArray a { "SC IN", "SC EX" }; for (int k = 1; k <= kNumBands; ++k) a.add ("SC B" + juce::String (k)); scSrcBox.addItemList (a, 1); }
    scSrcBox.setTooltip (tr ("Fuente del detector: la señal interna, la entrada externa o la actividad dinámica de otra banda", "Detector source: the internal signal, the external input or the dynamic activity of another band"));
    dirBox.addItemList (juce::StringArray { "Above", "Below" }, 1);
    chBox.addItemList (juce::StringArray { "Stereo", "Mid", "Side", "Left", "Right" }, 1);
    chBox.setTooltip (tr ("Canal: ST = estéreo, M = centro (Mid), S = laterales (Side), L = solo izquierdo, R = solo derecho", "Channel: ST = stereo, M = mid, S = side, L = left only, R = right only"));
    chBox.shortText = [this] { static const char* n[] = { "ST", "M", "S", "L", "R" }; const int id = chBox.getSelectedId(); return juce::String (id >= 1 && id <= 5 ? n[id - 1] : "ST"); };
    addAndMakeVisible (chBox);
    // con varias bandas seleccionadas, On / Solo / Dyn / SP se aplican a todas a la vez
    auto groupApply = [this] (juce::Button& btn, const char* name)
    {
        btn.onClick = [this, &btn, name]
        {
            if ((! std::strcmp (name, "dyn") || ! std::strcmp (name, "sp")) && btn.getToggleState())
            {   // al activar: si el rango sigue en su valor de fabrica (-2 dB), se aplica el rango por defecto de Ajustes
                const bool isDyn = ! std::strcmp (name, "dyn");
                const juce::String key = isDyn ? "range" : "spdepth";
                const float want = -(float) juce::jlimit (1, 30, TitQProcessor::settingInt (isDyn ? "defRange" : "defSpRange", 2));
                for (int b = 0; b < kNumBands; ++b)
                {
                    if (b != selected && ! ((multiSel & (1u << selected)) && (multiSel & (1u << b)))) continue;
                    if (! isBandUsed (b)) continue;
                    if (std::abs (proc.apvts.getRawParameterValue (pid (b, key.toRawUTF8()))->load() + 2.f) < 0.05f && std::abs (want + 2.f) > 0.05f) setParamGesture (pid (b, key.toRawUTF8()), want);
                }
            }
            if (! (multiSel & (1u << selected))) return;
            const float v = btn.getToggleState() ? 1.f : 0.f;
            for (int b = 0; b < kNumBands; ++b)
            {
                if (b == selected || ! (multiSel & (1u << b)) || ! isBandUsed (b)) continue;
                if ((! std::strcmp (name, "dyn") || ! std::strcmp (name, "sp")) && typeHasNoGain ((int) std::lround (rawp (b, "type")->load()))) continue;
                setParamGesture (pid (b, name), v);
            }
            repaint();
        };
    };
    groupApply (onBtn, "on"); groupApply (soloBtn, "solo"); groupApply (dynBtn, "dyn"); groupApply (spBtn, "sp");
    addAndMakeVisible (typeBox); addAndMakeVisible (onBtn); addAndMakeVisible (soloBtn); addAndMakeVisible (dynBtn); addAndMakeVisible (spBtn);
    // ganancia de escucha del solo (dB): rueda del raton o escribir el valor; de -30 a +30 dB
    soloGainLbl.setEditable (false, false, false);
    soloGainLbl.setColour (juce::Label::textColourId, juce::Colours::white); soloGainLbl.setColour (juce::Label::backgroundColourId, juce::Colours::black);
    soloGainLbl.setColour (juce::TextEditor::textColourId, juce::Colours::white); soloGainLbl.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff10040b));
    soloGainLbl.setColour (juce::TextEditor::highlightColourId, kPink.withAlpha (0.5f));
    soloGainLbl.onReset = [this] { setSoloGainDb (0.0); };
    soloGainLbl.setJustificationType (juce::Justification::centred);
    soloGainLbl.setTooltip (tr ("Ganancia del Solo (dB): solo cambia el volumen de la escucha. Rueda del raton, un clic para escribir, doble clic para volver a 0 (de -30 a +30)", "Solo gain (dB): only changes the listening level. Mouse wheel, click to type, double-click to reset to 0 (-30 to +30)"));
    soloGainLbl.onWheelDb = [this] (double d) { setSoloGainDb (proc.soloGainDb.load() + d); };
    soloGainLbl.onEditorShow = [this] { if (auto* e = soloGainLbl.getCurrentTextEditor()) { e->setText (juce::String ((double) proc.soloGainDb.load(), 1), false); e->selectAll(); } };
    soloGainLbl.onTextChange = [this] { setSoloGainDb (soloGainLbl.getText().retainCharacters ("-+.,0123456789").replaceCharacter (',', '.').getDoubleValue()); };
    addAndMakeVisible (soloGainLbl);
    setSoloGainDb ((double) proc.soloGainDb.load());
    spBtn.setTooltip (tr ("SP = dinamica espectral: reduce solo las frecuencias de la banda que sobresalen (anade latencia mientras se use)", "SP = spectral dynamics: reduces only the frequencies of the band that stick out (adds latency while in use)"));
    addAndMakeVisible (scSrcBox); addAndMakeVisible (dirBox); addAndMakeVisible (freeBtn);
    spDirBox.addItemList (juce::StringArray { "SP Comp", "SP Exp" }, 1);
    spSrcBox.addItemList (juce::StringArray { "SC IN", "SC EX" }, 1);
    spFreeBtn.setTooltip (tr ("Sidechain libre del SP: dispara con el nivel de una banda de frecuencias elegida", "Free sidechain for SP: triggers from the level of a chosen frequency band"));
    for (auto* b : { &autoRelBtn, &autoThrBtn, &spAutoThrBtn, &spAutoRelBtn })
    {
        b->setClickingTogglesState (true);
        b->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff10040b));
        b->setColour (juce::TextButton::buttonOnColourId, kPink);
        b->setColour (juce::TextButton::textColourOffId, juce::Colour (0xffffd0e8));
        b->setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        addChildComponent (*b);
    }
    autoThrBtn.setTooltip (tr ("A: umbral automatico (sigue el nivel medio de la señal, sin umbral fijo)", "A: automatic threshold (follows the average level of the signal, no fixed threshold)"));
    autoRelBtn.setTooltip (tr ("A: release automatico (se adapta a la señal)", "A: automatic release (adapts to the signal)"));
    spAutoRelBtn.setTooltip (tr ("A: release automatico del SP (se adapta a la señal)", "A: SP automatic release (adapts to the signal)"));
    spAutoThrBtn.setTooltip (tr ("A: umbral automatico del SP (relativo al espectro, sin umbral fijo)", "A: SP automatic threshold (relative to the spectrum, no fixed threshold)"));
    addAndMakeVisible (spDirBox); addAndMakeVisible (spSrcBox); addAndMakeVisible (spFreeBtn); addAndMakeVisible (spTiltBtn);
    spTiltBtn.setTooltip (tr ("Inclinacion espectral de 3 dB/oct sobre la senal que dispara: los agudos disparan algo mas (resultado mas natural en mezclas completas)", "3 dB/oct spectral tilt on the triggering signal: highs trigger slightly more (more natural on full mixes)"));
    deleteBtn.onClick = [this] { deleteSelection(); };
    setWantsKeyboardFocus (true);

    // deshacer / rehacer, A/B y autogain (esquina superior derecha de la gráfica)
    auto afterRestore = [this] { multiSel = 0; selectBand (selected); repaint(); };
    undoBtn.setTooltip (tr ("Deshacer (Ctrl+Z)", "Undo (Ctrl+Z)"));
    redoBtn.setTooltip (tr ("Rehacer (Ctrl+Y)", "Redo (Ctrl+Y)"));
    undoBtn.onClick = [this, afterRestore] { proc.historyUndo(); afterRestore(); };
    redoBtn.onClick = [this, afterRestore] { proc.historyRedo(); afterRestore(); };
    abBtn.setTooltip (tr ("Cambiar entre los ajustes A y B", "Switch between settings A and B"));
    abBtn.onClick = [this, afterRestore] { proc.abSwitch(); afterRestore(); };
    abCopyBtn.setTooltip (tr ("Copiar el ajuste actual a la otra ranura", "Copy the current settings to the other slot"));
    abCopyBtn.onClick = [this] { proc.abCopyToOther(); };
    agBtn.setTooltip (tr ("Autogain: compensa lo que sube o baja el ecualizador para comparar a igual volumen", "Auto Gain: compensates the level change made by the EQ so you can compare at equal loudness"));
    agAtt = std::make_unique<ButtonAtt> (proc.apvts, "autogain", agBtn);
    for (auto* sl : { &widthSlider, &laSlider })
    {
        sl->setSliderStyle (juce::Slider::LinearHorizontal);
        sl->setTextBoxStyle (juce::Slider::TextBoxRight, false, 58, 18);
        addAndMakeVisible (*sl);
    }
    widthLbl.setText ("Width", juce::dontSendNotification); laLbl.setText ("Look", juce::dontSendNotification);
    for (auto* l : { &widthLbl, &laLbl }) { l->setJustificationType (juce::Justification::centredRight); l->setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.85f)); addAndMakeVisible (*l); }
    widthSlider.setTooltip (tr ("Anchura estéreo global (0 % = mono, 100 % = igual, 200 % = el doble)", "Global stereo width (0 % = mono, 100 % = unchanged, 200 % = double)"));
    laSlider.setTooltip (tr ("Lookahead: la dinámica ve la señal por adelantado (añade latencia)", "Lookahead: the dynamics see the signal in advance (adds latency)"));
    widthAtt = std::make_unique<SliderAtt> (proc.apvts, "width", widthSlider);
    laAtt    = std::make_unique<SliderAtt> (proc.apvts, "lookahead", laSlider);
    for (auto* c : { (juce::Component*) &undoBtn, (juce::Component*) &redoBtn, (juce::Component*) &abBtn, (juce::Component*) &abCopyBtn, (juce::Component*) &agBtn }) addAndMakeVisible (c);
    addAndMakeVisible (deleteBtn);
    typeBtn.onClick = [this] { showTypeMenu(); };
    typeBtn.getProperties().set ("tiny", true);
    typeBtn.setTooltip (tr ("Forma de la curva de la banda", "Band curve shape"));
    addAndMakeVisible (typeBtn);
    auto stepBand = [this] (int dir) { for (int i = 1; i <= kNumBands; ++i) { const int b = (selected + dir * i + kNumBands * 2) % kNumBands; if (isBandUsed (b)) { selectBand (b); return; } } };
    prevBtn.onClick = [stepBand] { stepBand (-1); }; nextBtn.onClick = [stepBand] { stepBand (1); };
    bandBtn.onClick = [this] { showBandMenu(); };
    bandBtn.setTooltip (tr ("Elegir banda (1 a 32)", "Choose band (1 to 32)"));
    addAndMakeVisible (prevBtn); addAndMakeVisible (nextBtn); addAndMakeVisible (bandBtn);
    for (auto* t : { &spTab, &dyTab })
    {
        t->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff10040b));
        t->setColour (juce::TextButton::buttonOnColourId, kPink);
        t->setColour (juce::TextButton::textColourOffId, juce::Colour (0xffffd0e8));
        t->setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        addChildComponent (*t);
    }
    spTab.onClick = [this] { spOpen = ! spOpen; updateEnabledStates(); repaint(); };
    dyTab.onClick = [this] { dyOpen = ! dyOpen; updateEnabledStates(); repaint(); };
    spTab.setTooltip (tr ("Abrir o cerrar los mandos del SP (a la izquierda)", "Show or hide the SP controls (on the left)"));
    dyTab.setTooltip (tr ("Abrir o cerrar los mandos de Dynamic (a la derecha)", "Show or hide the Dynamic controls (on the right)"));
    addChildComponent (expandBtn);
    slopeBox.setTooltip (tr ("Pendiente del filtro (dB por octava)", "Filter slope (dB per octave)"));
    slopeBox.shortText = [this] { return slopeBox.getText().upToFirstOccurrenceOf ("/", false, false).trim(); };
    slopeBox.onChange = [this] { const int id = slopeBox.getSelectedId(); if (id > 0 && id - 1 < (int) slopeVals.size()) setParamGesture (pid (selected, "slope"), slopeVals[(size_t) id - 1]); };
    addChildComponent (slopeBox);

    valueEd.setJustificationType (juce::Justification::centred);
    valueEd.setColour (juce::Label::textColourId, juce::Colours::white); valueEd.setColour (juce::Label::backgroundColourId, juce::Colours::black);
    valueEd.setColour (juce::TextEditor::textColourId, juce::Colours::white); valueEd.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff10040b));
    valueEd.setColour (juce::TextEditor::highlightColourId, kPink.withAlpha (0.5f));
    valueEd.onEditorHide = [this]
    {
        if (editKnob >= 0)
        {
            auto& sl = knobs[(size_t) editKnob].s;
            sl.setValue (sl.getValueFromText (valueEd.getText()), juce::sendNotificationSync);
            editKnob = -1;
        }
        valueEd.setVisible (false);
        holdUntil = juce::Time::getMillisecondCounter() + (juce::uint32) popupMs;   // el indicador desaparece al poco de escribir
        repaint();
    };
    addChildComponent (valueEd);
    closeBtn.setTooltip (tr ("Cerrar el panel de la banda (clic en la banda para volver a abrirlo)", "Close the band panel (click the band to reopen it)"));
    closeBtn.onClick = [this] { panelClosed = true; updateEnabledStates(); repaint(); };
    addChildComponent (closeBtn);

    scWarn.setText (tr ("No hay entrada de sidechain externo conectada", "No external sidechain input connected"), juce::dontSendNotification);
    scWarn.setColour (juce::Label::textColourId, juce::Colour (0xffffb040));
    scWarn.setJustificationType (juce::Justification::centred);
    scWarn.setMinimumHorizontalScale (1.0f);
    addChildComponent (scWarn);

    for (int i = 0; i < kNumKnobs; ++i)
    {
        auto& k = knobs[(size_t) i];
        k.s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);       // como la referencia: el valor sale en el rotulo al pasar el raton o arrastrar; doble clic = escribirlo
        k.s.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        k.s.onDblClick = [this, i] { showValueEditor (i); };
        addChildComponent (k.s);
        k.l.setText (kKnobNames[i], juce::dontSendNotification);
        k.l.setJustificationType (juce::Justification::centred);
        addChildComponent (k.l);
    }

    selectBand (0);

    setResizable (true, true);
    setResizeLimits (880, 300, 1760, 1500);
    getConstrainer()->setFixedAspectRatio (1100.0 / 614.0);
    setSize (1320, 737);
    for (auto* c : getChildren()) c->setBufferedToImage (true);   // los mandos y cajas se guardan como imagen (ver TIT Q)
    uiHz = TitQProcessor::settingInt ("fps", 30) == 60 ? 60.0 : 30.0;
    startTimerHz ((int) uiHz);
}

TitQEditor::~TitQEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

juce::File TitQEditor::eqPresetDir()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("TIT Q").getChildFile ("EQ Presets");
}

// Un preset es un archivo de texto (.titq) con TODO: las 32 bandas, el nivel de salida y los ajustes de Settings.
// No guarda rutas del PC: se puede copiar a otro ordenador y cargar igual.
std::unique_ptr<juce::XmlElement> TitQEditor::makePresetXml() const
{
    auto xml = proc.apvts.copyState().createXml();
    if (xml == nullptr) return nullptr;
    xml->createNewChildElement ("ClickSettings")->addTextElement (juce::JSON::toString (proc.clickConfig.toVar()));
    return xml;
}

bool TitQEditor::applyPresetXml (juce::XmlElement xml)
{
    if (! xml.hasTagName (proc.apvts.state.getType())) return false;
    if (auto* e = xml.getChildByName ("ClickSettings"))
    {
        proc.clickConfig = ClickConfig::fromVar (juce::JSON::parse (e->getAllSubText()));
        xml.removeChildElement (e, true);
    }
    // un preset de 10 bandas (version anterior) no trae las bandas nuevas: se dejan sin crear
    std::vector<int> missing;
    for (int b = 0; b < kNumBands; ++b)
    {
        bool found = false;
        for (auto* c = xml.getFirstChildElement(); c != nullptr && ! found; c = c->getNextElement())
            found = c->getStringAttribute ("id") == pid (b, "used");
        if (! found) missing.push_back (b);
    }
    proc.apvts.replaceState (juce::ValueTree::fromXml (xml));
    for (int b : missing) setParamGesture (pid (b, "used"), 0.f);
    selectBand (0);
    return true;
}

void TitQEditor::refreshEqPresets()
{
    eqPresetBox.clear (juce::dontSendNotification);
    auto files = eqPresetDir().findChildFiles (juce::File::findFiles, false, "*.titq");
    files.sort();
    int id = 1;
    for (const auto& f : files) eqPresetBox.addItem (f.getFileNameWithoutExtension(), id++);
}

void TitQEditor::loadEqPreset (const juce::String& name)
{
    if (auto xml = juce::XmlDocument::parse (eqPresetDir().getChildFile (name + ".titq")))
        applyPresetXml (*xml);
}

void TitQEditor::saveEqPreset (const juce::String& rawName)
{
    const auto name = juce::File::createLegalFileName (rawName.trim());
    if (name.isEmpty()) return;
    auto dir = eqPresetDir();
    dir.createDirectory();
    if (auto xml = makePresetXml())
        xml->writeTo (dir.getChildFile (name + ".titq"));
    refreshEqPresets();
    for (int i = 0; i < eqPresetBox.getNumItems(); ++i)
        if (eqPresetBox.getItemText (i).equalsIgnoreCase (name)) eqPresetBox.setSelectedItemIndex (i, juce::dontSendNotification);
}

void TitQEditor::askSaveEqPreset()
{
    auto* aw = new juce::AlertWindow (tr ("Guardar preset", "Save preset"), tr ("Nombre del preset:", "Name of the preset:"), juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor ("name", eqPresetBox.getText(), "");
    aw->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<TitQEditor> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw] (int result)
    {
        if (result == 1 && safe != nullptr) safe->saveEqPreset (aw->getTextEditorContents ("name"));
    }), true);
}

void TitQEditor::askDeleteEqPreset()
{
    const auto name = eqPresetBox.getText();
    if (eqPresetBox.getSelectedId() <= 0 || name.isEmpty()) return;
    juce::Component::SafePointer<TitQEditor> safe (this);
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle (tr ("Borrar preset", "Delete preset")).withMessage (tr ("Borrar el preset \"", "Delete the preset \"") + name + "\"?")
                                      .withButton (tr ("Borrar", "Delete")).withButton (tr ("Cancelar", "Cancel")),
                                  [safe, name] (int result)
    {
        if (result != 1 || safe == nullptr) return;
        eqPresetDir().getChildFile (name + ".titq").deleteFile();
        safe->refreshEqPresets();
        safe->eqPresetBox.setSelectedId (0, juce::dontSendNotification);
    });
}

// Menu "...": guardar el preset en cualquier sitio (pendrive, nube...) o cargar uno de otro PC
void TitQEditor::showPresetMenu()
{
    juce::PopupMenu m;
    m.addItem (1, tr ("Guardar preset en un archivo...", "Save preset to a file..."));
    m.addItem (2, tr ("Cargar preset de un archivo...", "Load preset from a file..."));
    m.addItem (3, tr ("Abrir la carpeta de presets", "Open the presets folder"));
    m.addSeparator();
    m.addItem (10, tr ("Copiar bandas seleccionadas (Ctrl+C)", "Copy selected bands (Ctrl+C)"));
    m.addItem (11, tr ("Pegar bandas (Ctrl+V)", "Paste bands (Ctrl+V)"));
    m.addSeparator(); { juce::PopupMenu lg; lg.addItem (6, juce::String::fromUTF8 ("Espa\xC3\xB1ol"), true, ! titlang::isEn()); lg.addItem (7, "English", true, titlang::isEn()); m.addSubMenu (tr ("Idioma", "Language"), lg); }
    juce::Component::SafePointer<TitQEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (eqMenuBtn), [safe] (int r)
    {
        if (safe == nullptr || r == 0) return;
        if (r == 6 || r == 7) { titlang::setEn (r == 7); if (safe != nullptr) safe->repaint(); return; }
        if (r == 10) { safe->copyBands(); return; }
        if (r == 11) { safe->pasteBands(); return; }
        if (r == 3) { eqPresetDir().createDirectory(); eqPresetDir().revealToUser(); return; }
        const bool saving = (r == 1);
        safe->chooser = std::make_unique<juce::FileChooser> (saving ? tr ("Guardar preset", "Save preset") : tr ("Cargar preset", "Load preset"), eqPresetDir(), "*.titq");
        const int flags = saving ? (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting)
                                 : (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles);
        safe->chooser->launchAsync (flags, [safe, saving] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (safe == nullptr || f == juce::File()) return;
            if (saving)
            {
                if (auto xml = safe->makePresetXml()) xml->writeTo (f.withFileExtension ("titq"));
            }
            else if (auto xml = juce::XmlDocument::parse (f))
                safe->applyPresetXml (*xml);
        });
    });
}

void TitQEditor::openSettings()
{   // ventana de Ajustes con pestañas (Escala y gráfica / Apariencia / Clics y ratón), limitada a la altura de la ventana
    auto* top = getTopLevelComponent();
    const int avail = juce::jmax (260, (top != nullptr ? top->getHeight() : getHeight()) - 90);
    auto host = std::make_unique<SettingsHost> (proc, juce::jmin (700, avail));
    juce::CallOutBox::launchAsynchronously (std::move (host), (top != nullptr ? top : this)->getLocalArea (this, settingsBtn.getBounds()), top != nullptr ? top : this);
}

void TitQEditor::selectBand (int b)
{
    selected = b;
    panelOpen = true; panelClosed = false;
    bandButtons[(size_t) b].setToggleState (true, juce::dontSendNotification);

    typeAtt.reset(); onAtt.reset(); soloAtt.reset(); dynAtt.reset(); scSrcAtt.reset(); dirAtt.reset(); freeAtt.reset(); spAtt.reset(); spDirAtt.reset(); spSrcAtt.reset(); spFreeAtt.reset(); spTiltAtt.reset(); chAtt.reset(); autoRelAtt.reset(); autoThrAtt.reset(); spAutoThrAtt.reset(); spAutoRelAtt.reset();
    typeAtt  = std::make_unique<ComboAtt>  (proc.apvts, pid (b, "type"),   typeBox);
    onAtt    = std::make_unique<ButtonAtt> (proc.apvts, pid (b, "on"),     onBtn);
    soloAtt  = std::make_unique<ButtonAtt> (proc.apvts, pid (b, "solo"),   soloBtn);
    dynAtt   = std::make_unique<ButtonAtt> (proc.apvts, pid (b, "dyn"),    dynBtn);
    spAtt    = std::make_unique<ButtonAtt> (proc.apvts, pid (b, "sp"),     spBtn);
    spDirAtt = std::make_unique<ComboAtt>  (proc.apvts, pid (b, "spdir"),  spDirBox);
    spSrcAtt = std::make_unique<ComboAtt>  (proc.apvts, pid (b, "spsrc"),  spSrcBox);
    spFreeAtt = std::make_unique<ButtonAtt> (proc.apvts, pid (b, "spscfree"), spFreeBtn);
    spTiltAtt = std::make_unique<ButtonAtt> (proc.apvts, pid (b, "sptilt"), spTiltBtn);
    autoRelAtt = std::make_unique<ButtonAtt> (proc.apvts, pid (b, "autorel"), autoRelBtn);
    autoThrAtt = std::make_unique<ButtonAtt> (proc.apvts, pid (b, "autothr"), autoThrBtn);
    spAutoThrAtt = std::make_unique<ButtonAtt> (proc.apvts, pid (b, "spautothr"), spAutoThrBtn);
    spAutoRelAtt = std::make_unique<ButtonAtt> (proc.apvts, pid (b, "spautorel"), spAutoRelBtn);
    scSrcAtt = std::make_unique<ComboAtt>  (proc.apvts, pid (b, "scsrc"),  scSrcBox);
    dirAtt   = std::make_unique<ComboAtt>  (proc.apvts, pid (b, "dyndir"), dirBox);
    freeAtt  = std::make_unique<ButtonAtt> (proc.apvts, pid (b, "scfree"), freeBtn);
    chAtt    = std::make_unique<ComboAtt>  (proc.apvts, pid (b, "chmode"), chBox);

    if (boobStepped)
    {   // al cambiar de banda se restaura el mando; el temporizador lo vuelve a poner en pasos si la banda es BOOBTEC
        auto& fk = knobs[kFreq].s;
        fk.onValueChange = nullptr; fk.textFromValueFunction = nullptr; fk.valueFromTextFunction = nullptr;
        auto& sk = knobs[kSlope].s;
        sk.onValueChange = nullptr; sk.textFromValueFunction = nullptr; sk.valueFromTextFunction = nullptr;
        boobStepped = 0;
    }
    for (int i = 0; i < kNumKnobs; ++i)
    {
        knobs[(size_t) i].att.reset();
        knobs[(size_t) i].att = std::make_unique<SliderAtt> (proc.apvts, pid (b, kKnobIds[i]), knobs[(size_t) i].s);
    }
    lastTypeSeen = (int) std::lround (rawp (b, "type")->load());
    updateEnabledStates();
    repaint();
}

void TitQEditor::showBandMenu()
{
    juce::PopupMenu m;
    for (int b = 0; b < kNumBands; ++b) m.addItem (b + 1, tr ("Banda: ", "Band: ") + juce::String (b + 1), isBandUsed (b), b == selected);
    juce::Component::SafePointer<TitQEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&bandBtn).withMinimumNumColumns (4).withMaximumNumColumns (4),
                     [safe] (int r) { if (safe != nullptr && r > 0) safe->selectBand (r - 1); });
}

double TitQEditor::desiredLogicalHeight() const { return 614.0; }   // el cajon va dentro de la grafica: la ventana no cambia de alto

void TitQEditor::applyWindowHeight()
{   // la ventana crece hacia abajo al desplegar el cajon para que nada tape la grafica
    const double Hl = desiredLogicalHeight();
    if (std::abs (Hl - logicalH) < 0.5) return;
    logicalH = Hl;
    getConstrainer()->setFixedAspectRatio (1100.0 / Hl);
    setSize (getWidth(), juce::roundToInt ((double) getWidth() * Hl / 1100.0));
}

static std::vector<float> slopeChoicesFor (int type)
{
    if (type == LowCut || type == HighCut) return { 6.f, 12.f, 18.f, 24.f, 36.f, 48.f, 72.f, 96.f, 120.f };
    if (type == Bell)                      return { 12.f, 24.f, 36.f, 48.f, 72.f, 96.f, 120.f };
    if (type == LowShelf || type == HighShelf) return { 6.f, 12.f, 18.f, 24.f, 36.f, 48.f, 72.f, 96.f };
    return {};
}

void TitQEditor::syncSlopeBox (int type)
{
    if (type != slopeListType)
    {
        slopeListType = type; slopeShown = -1.f;
        slopeVals = slopeChoicesFor (type);
        slopeBox.clear (juce::dontSendNotification);
        for (size_t i = 0; i < slopeVals.size(); ++i) slopeBox.addItem (juce::String ((int) slopeVals[i]) + " dB/oct", (int) i + 1);
    }
    if (slopeVals.empty() || ! isBandUsed (selected)) return;
    const float cur = rawp (selected, "slope")->load();
    if (cur == slopeShown) return;
    slopeShown = cur;
    int idx = -1; for (size_t i = 0; i < slopeVals.size(); ++i) if (std::abs (slopeVals[i] - cur) < 0.01f) idx = (int) i;
    if (idx >= 0) slopeBox.setSelectedId (idx + 1, juce::dontSendNotification);
    else { slopeBox.setSelectedId (0, juce::dontSendNotification); slopeBox.setTextWhenNothingSelected (juce::String (cur, 0) + " dB/oct"); }
}

void TitQEditor::buildTypeMenu (juce::PopupMenu& m, int cur, int off)
{
    static const int standard[] = { Bell, LowShelf, LowCut, HighShelf, HighCut, Notch, BandPass, TiltShelf, TiltFlat };
    static const int emu[] = { TITSKY, TIT250 };
    for (int t : standard) m.addItem (t + 1 + off, typeNames()[t], true, t == cur);
    m.addSeparator();
    for (int t : emu) m.addItem (t + 1 + off, typeNames()[t], true, t == cur);
    juce::PopupMenu sl;
    sl.addItem (SLTIT + 1 + off, "Bell", true, cur == SLTIT);
    sl.addItem (SLTITLowCut + 1 + off, tr ("Corte graves (HPF)", "High-pass (HPF)"), true, cur == SLTITLowCut);
    sl.addItem (SLTITHighCut + 1 + off, tr ("Corte agudos (LPF)", "Low-pass (LPF)"), true, cur == SLTITHighCut);
    sl.addItem (SLTITLowShelf + 1 + off, "Low Shelf", true, cur == SLTITLowShelf);
    sl.addItem (SLTITHighShelf + 1 + off, "High Shelf", true, cur == SLTITHighShelf);
    m.addSubMenu ("SL TIT", sl, true, nullptr, isSltit (cur));
    m.addItem (APTIT + 1 + off, "AP TIT", true, cur == APTIT);   // solo la Bell medida (los shelves de AP TIT ya no se ofrecen)
    juce::PopupMenu boob;
    boob.addItem (BOOBTEC + 1 + off, "Low", true, cur == BOOBTEC);
    boob.addItem (BOOBTECHigh + 1 + off, "High", true, cur == BOOBTECHigh);
    m.addSubMenu ("BOOBTEC", boob, true, nullptr, isBoobtec (cur));
}

void TitQEditor::showBandContextMenu (int b)
{
    if (! isBandUsed (b)) return;
    selectBand (b);
    const int type = (int) std::lround (rawp (b, "type")->load());
    const bool noGain = typeHasNoGain (type);
    auto flag = [this, b] (const char* n) { return proc.apvts.getRawParameterValue (pid (b, n))->load() > 0.5f; };
    juce::PopupMenu m;
    m.addItem (1, tr ("Banda activada", "Band enabled"), true, flag ("on"));
    m.addItem (2, "Solo", true, flag ("solo"));
    m.addSeparator();
    { juce::PopupMenu t; buildTypeMenu (t, type, 1000); m.addSubMenu (tr ("Forma de la curva", "Curve shape"), t); }
    const auto sv = slopeChoicesFor (type);
    if (! sv.empty())
    {
        juce::PopupMenu sm; const float cur = rawp (b, "slope")->load();
        for (size_t i = 0; i < sv.size(); ++i) sm.addItem (2000 + (int) i, juce::String ((int) sv[i]) + " dB/oct", true, std::abs (sv[i] - cur) < 0.01f);
        m.addSubMenu (tr ("Pendiente", "Slope"), sm);
    }
    {
        juce::PopupMenu cm; const int cur = (int) std::lround (rawp (b, "chmode")->load());
        static const char* names[] = { "ST", "M", "S", "L", "R" };
        const juce::String full[] = { tr ("Estéreo", "Stereo"), "Mid", "Side", tr ("Solo izquierdo", "Left only"), tr ("Solo derecho", "Right only") };
        for (int i = 0; i < 5; ++i) cm.addItem (3000 + i, juce::String (names[i]) + "  -  " + full[i], true, i == cur);
        m.addSubMenu (tr ("Canal", "Channel"), cm);
    }
    m.addSeparator();
    if (! noGain)
    {
        m.addItem (4, tr ("Dinámica", "Dynamics"), true, flag ("dyn"));
        m.addItem (5, tr ("SP (dinámica espectral)", "SP (spectral dynamics)"), true, flag ("sp"));
        m.addSeparator();
    }
    m.addItem (6, tr ("Eliminar banda", "Delete band"));
    juce::Component::SafePointer<TitQEditor> safe (this);
    const auto mp = juce::Desktop::getInstance().getMainMouseSource().getScreenPosition().toInt();
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (juce::Rectangle<int> (mp.x, mp.y, 1, 1)), [safe, b, sv] (int r)
    {
        if (safe == nullptr || r <= 0) return;
        if (r == 1) { const bool grp = (safe->multiSel & (1u << b)) != 0; const float nv = safe->rawp (b, "on")->load() > 0.5f ? 0.f : 1.f;
            for (int k = 0; k < kNumBands; ++k) if ((k == b || (grp && (safe->multiSel & (1u << k)))) && safe->isBandUsed (k)) safe->setParamGesture (pid (k, "on"), nv); }
        else if (r == 2) safe->toggleParam (pid (b, "solo"));
        else if (r == 4) safe->toggleParam (pid (b, "dyn"));
        else if (r == 5) safe->toggleParam (pid (b, "sp"));
        else if (r == 6) safe->deleteBand (b);
        else if (r >= 3000) safe->setParamGesture (pid (b, "chmode"), (float) (r - 3000));
        else if (r >= 2000) { const size_t i = (size_t) (r - 2000); if (i < sv.size()) safe->setParamGesture (pid (b, "slope"), sv[i]); }
        else if (r >= 1001) safe->typeBox.setSelectedItemIndex (r - 1001, juce::sendNotificationSync);
        safe->repaint();
    });
}

void TitQEditor::showTypeMenu()
{
    const int cur = (int) std::lround (rawp (selected, "type")->load());
    juce::PopupMenu m;
    buildTypeMenu (m, cur, 0);
    juce::Component::SafePointer<TitQEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&typeBtn), [safe] (int r)
    {
        if (safe != nullptr && r > 0) safe->typeBox.setSelectedItemIndex (r - 1, juce::sendNotificationSync);
    });
}


void TitQEditor::updateEnabledStates()
{
    // Las ruletas que no sirven para la curva elegida DESAPARECEN (no se atenuan): el panel solo muestra lo que se puede tocar
    const bool used = isBandUsed (selected);
    const int type = (int) std::lround (rawp (selected, "type")->load());
    {   // SL TIT: la ruleta de Q recorre exactamente el rango permitido de la consola (tope izquierdo = Q minima, tope derecho = Q maxima)
        auto& q = knobs[kQ].s;
        if (type == SLTIT) { q.lo = titq::kSltitQMin; q.hi = titq::kSltitQMax; }
        else if (type == TIT250) { q.lo = titq::kTit250QMin; q.hi = titq::kTit250QMax; }
        else if (type == BOOBTECHigh) { q.lo = 0.3; q.hi = 3.0; }   // ancho de BOOBTEC High: el mando recorre justo de su minimo a su maximo
        else               { q.lo = -1.0; q.hi = -1.0; }
        if (q.limited() && (q.getValue() < q.lo || q.getValue() > q.hi))
            q.setValue (juce::jlimit (q.lo, q.hi, q.getValue()), juce::sendNotificationSync);
        q.repaint();
    }
    typeBtn.setButtonText (typeNames()[juce::jlimit (0, typeNames().size() - 1, type)]);
    bandBtn.setButtonText (tr ("Banda: ", "Band: ") + juce::String (selected + 1));
    {   // el cajon se abre solo al encender Dinamica o SP en la banda activa
        const bool dyn = used && ! typeHasNoGain (type) && rawp (selected, "dyn")->load() > 0.5f;
        const bool sp  = used && ! typeHasNoGain (type) && rawp (selected, "sp")->load() > 0.5f;
        if (selected == lastBandForDrawer) { if (dyn && ! lastDynOn) dyOpen = true; if (sp && ! lastSpOn) spOpen = true; }
        lastBandForDrawer = selected; lastDynOn = dyn; lastSpOn = sp;
    }
    syncSlopeBox (type);
    applyWindowHeight();
    layoutPanel();

    const bool dynOn = rawp (selected, "dyn")->load() > 0.5f;
    const bool extSel = (int) std::lround (rawp (selected, "scsrc")->load()) == 1;
    scWarn.setVisible (used && ! drawerRect.isEmpty() && dynOn && ! typeHasNoGain (type) && extSel && ! proc.extScActive.load());

    for (int b = 0; b < kNumBands; ++b)
        bandButtons[(size_t) b].setAlpha (isBandUsed (b) ? 1.0f : 0.45f);
}

// Panel de la banda seleccionada (abajo, sobre la grafica, como el de TIT MB): forma, mandos de esa forma y, si es dinamica, una segunda fila
static juce::String knobCaption (int i)
{
    static const char* es[] = { "Frecuencia", "Ganancia", "Q", "Pendiente", "BOOB", "ATTIT", "Rango", "Umbral", "Ratio", "Ataque", "Liberación", "Rodilla", "Freq SC", "Q SC",
                                "SP Umbral", "SP Rango", "SP Ratio", "SP Rodilla", "SP Ataque", "SP Liberac.", "SP Densidad", "SP Desde", "SP Hasta", "SP Freq SC", "SP Q SC" };
    return tr (es[i], kKnobNames[i]);
}

// mini ventana del nodo: geometria y lineas (frecuencia, ganancia, Q  /  BOOB, ATTIT); knobOf = mando que edita cada linea
bool TitQEditor::nodePopup (int pb, juce::Rectangle<float>& box, juce::String* txt, int* knobOf, int& n) const
{
    if (pb < 0 || ! isBandUsed (pb)) return false;
    const float s = (float) scale;
    const auto disp = displayArea();
    const auto st = proc.readBandSettings (pb);
    const auto np = nodePosition (pb);
    juce::String l1 = (st.freq >= 1000.f ? juce::String (st.freq / 1000.f, 2) + " kHz" : juce::String (st.freq, 1) + " Hz");
    juce::String l2 = typeHasNoGain (st.type) ? juce::String() : (juce::String (st.gain, 2) + " dB");
    juce::String l3 = "Q: " + juce::String (st.q, 3);
    int k2 = kGain, k3 = kQ;
    if (isBoobtec (st.type)) { l2 = "BOOB " + juce::String (st.boost, 1); l3 = "ATTIT " + juce::String (st.atten, 1); k2 = kBoost; k3 = kAtten; }
    n = 0;
    txt[n] = l1; knobOf[n++] = kFreq;
    if (l2.isNotEmpty()) { txt[n] = l2; knobOf[n++] = k2; }
    txt[n] = l3; knobOf[n++] = k3;
    const float w = 92.f * s, lh = 14.f * s, hgt = n * lh + 8.f * s;
    const float bx = juce::jlimit (disp.getX() + 4.f, disp.getRight() - w - 4.f, np.x - w * 0.5f);
    float by = np.y + 20.f * s; if (by + hgt > disp.getBottom() - 4.f) by = np.y - 20.f * s - hgt;
    box = { bx, by, w, hgt };
    return true;
}

int TitQEditor::popupBand() const
{
    if (dragBand >= 0) return dragBand;
    if (hoverNode >= 0) return hoverNode;
    if (holdBand >= 0 && (editKnob >= 0 || juce::Time::getMillisecondCounter() < holdUntil)) return holdBand;
    return -1;
}

// rotulo corto de los mandos de las secciones Dynamic / SP (la inicial; Rango/Ratio llevan dos letras para no confundirse); el nombre completo sale en el tooltip
juce::String TitQEditor::shortCaption (int i) const
{
    switch (i)
    {
        case kRange: case kSpDepth:  return tr ("Rg", "Rg");
        case kThr:   case kSpThr:    return "THR";
        case kRatio: case kSpRatio:  return "Rt";
        case kAttack: case kSpAtt:   return "A";
        case kRelease: case kSpRel:  return "R";
        case kKnee:  case kSpKnee:   return "Kn";
        case kSpDens:                return "D";
        case kScFreq: case kSpScFreq: return "F";
        case kScQ:   case kSpScQ:    return "Q";
        default: break;
    }
    return knobCaption (i);
}

void TitQEditor::showValueEditor (int k, juce::Rectangle<int> over)
{
    auto& sl = knobs[(size_t) k].s;
    editKnob = k;
    const auto r = sl.getBounds();
    if (! over.isEmpty()) valueEd.setBounds (over.expanded (6, 2));
    else valueEd.setBounds (r.getX() - juce::roundToInt (4 * panelScale), r.getBottom() - juce::roundToInt (2 * panelScale), r.getWidth() + juce::roundToInt (8 * panelScale), juce::roundToInt (18 * panelScale));
    valueEd.setText (sl.getTextFromValue (sl.getValue()), juce::dontSendNotification);
    valueEd.setVisible (true); valueEd.toFront (true);
    valueEd.showEditor();
}

void TitQEditor::layoutPanel()
{
    auto S = [this] (int v) { return juce::roundToInt ((double) v * panelScale); };   // el panel tiene tamaño fijo: no crece con la ventana
    const bool used = isBandUsed (selected);
    const int type = (int) std::lround (rawp (selected, "type")->load());
    const bool noGain = typeHasNoGain (type);
    const bool boob = isBoobtec (type), boobHigh = type == BOOBTECHigh;
    const bool dynOn = used && ! noGain && rawp (selected, "dyn")->load() > 0.5f;
    const bool freeOn = dynOn && isFreeScOn (selected);
    const bool spOn = used && ! noGain && rawp (selected, "sp")->load() > 0.5f;
    const bool spFreeOn = spOn && rawp (selected, "spscfree")->load() > 0.5f;
    const bool show = used && ! panelClosed;
    // una sola fila abajo: a la derecha de los mandos principales se despliega UNA seccion (dinamica o SP) con la flecha
    const bool secDyn = show && dyOpen && dynOn;     // Dynamic se abre a la derecha y SP a la izquierda, pueden estar las dos a la vez
    const bool secSp  = show && spOpen && spOn;
    const bool useSlopeBox = (type == Bell || type == LowShelf || type == HighShelf || type == LowCut || type == HighCut);
    panelRect = {}; barRect = {}; drawerRect = {}; drawerL = {}; drawerR = {}; barCaptions.clear(); knobCaps.clear();
    deleteBtn.setVisible (false); typeBox.setVisible (false);

    bool k1[kNumKnobs] = {}, k2[kNumKnobs] = {}, k3[kNumKnobs] = {};
    k1[kFreq] = true;
    k1[kGain]  = ! noGain && ! boob;
    k1[kQ]     = type == Bell || type == LowShelf || type == HighShelf || type == TiltShelf || type == SLTIT || type == TIT250
                 || type == Notch || type == BandPass || type == AllPass || boobHigh;
    k1[kSlope] = boobHigh;
    k1[kBoost] = k1[kAtten] = boob;
    k2[kRange] = dynOn;
    for (int i : { kThr, kRatio, kAttack, kRelease, kKnee }) k2[i] = dynOn;
    k2[kScFreq] = k2[kScQ] = freeOn;
    for (int i : { kSpThr, kSpDepth, kSpRatio, kSpKnee, kSpAtt, kSpRel, kSpDens }) k3[i] = spOn;
    k3[kSpScFreq] = k3[kSpScQ] = spFreeOn;

    for (int i = 0; i < kNumKnobs; ++i) { knobs[(size_t) i].l.setVisible (false); { auto cap = knobCaption (i); if (k2[i] || k3[i]) cap = shortCaption (i); knobs[(size_t) i].l.setText (cap, juce::dontSendNotification); } }
    if (boobHigh) { knobs[kQ].l.setText (tr ("Ancho", "Bandwidth"), juce::dontSendNotification); knobs[kSlope].l.setText ("Attit Sel", juce::dontSendNotification); }
    juce::Component* const panelComps[] = { &typeBtn, &onBtn, &soloBtn, &dynBtn, &spBtn, &chBox, &prevBtn, &nextBtn, &bandBtn, &closeBtn, &slopeBox, &expandBtn, &spTab, &dyTab,
                                            &scSrcBox, &dirBox, &freeBtn, &spDirBox, &spSrcBox, &spFreeBtn, &spTiltBtn, &autoRelBtn, &autoThrBtn, &spAutoThrBtn, &spAutoRelBtn };
    for (auto* c : panelComps) c->setVisible (false);
    for (auto& k : knobs) k.s.setVisible (false);
    scWarn.setVisible (false);
    soloGainLbl.setVisible (show);   // el numerito del solo NO se oculta y se vuelve a mostrar en cada pasada (cerraba el campo de texto mientras se escribia)
    if (! show) { valueEd.setVisible (false); shownL = shownR = 0.0; targetL = targetR = 0; return; }

    const auto d = displayArea().toNearestInt();
    {   // si las secciones abiertas no caben ni con las celdas minimas (ventana pequeña), el panel se encoge lo justo para no salirse ni solaparse
        const int nk = ((spOpen && spOn) ? 7 + (spFreeOn ? 2 : 0) : 0) + ((dyOpen && dynOn) ? 6 + (freeOn ? 2 : 0) : 0);
        const int nsx = ((spOpen && spOn) ? 1 : 0) + ((dyOpen && dynOn) ? 1 : 0);
        const double base = juce::jmin (1.0, scale * 1.25);
        const double need = 396.0 + nsx * 70.0 + nk * 26.0;
        panelScale = nk > 0 ? juce::jlimit (0.5, base, ((double) d.getWidth() - 16.0 * base) / need) : base;
    }
    std::vector<int> main; for (int i = 0; i < kNumKnobs; ++i) if (k1[i]) main.push_back (i);
    auto dia = [&] (int i) { return S (i == kGain ? 66 : 56); };
    int knobsW = 0; for (int i : main) knobsW += dia (i) + S (16);
    const int leftW = S (52), pad = S (14), secLeft = S (44);   // columna izquierda muy compacta y cajas cortas en las secciones
    int nSp = 0, nDy = 0;
    if (secSp)  for (int i = 0; i < kNumKnobs; ++i) nSp += k3[i];
    if (secDyn) for (int i = 0; i < kNumKnobs; ++i) nDy += k2[i];
    const int nSec = nSp + nDy, nSecs = (nSp > 0 ? 1 : 0) + (nDy > 0 ? 1 : 0);
    // El bloque principal (tipo, mandos de frecuencia/ganancia/Q) queda fijo; la seccion SP se despliega hacia la IZQUIERDA y la de Dynamic hacia la DERECHA
    const int Wmain = juce::jmax (pad + leftW + S (8) + knobsW + pad, S (396));
    const int fixedSec = S (12) + secLeft + S (8) + S (6);
    int cellW = S (46);   // si las secciones no caben en la grafica las celdas se estrechan
    if (nSec > 0) cellW = juce::jlimit (S (26), S (46), (d.getWidth() - S (16) - Wmain - fixedSec * nSecs) / nSec);
    const int fullL = nSp > 0 ? fixedSec + nSp * cellW : 0, fullR = nDy > 0 ? fixedSec + nDy * cellW : 0;
    targetL = fullL; targetR = fullR;
    if (! animPanel) { shownL = targetL; shownR = targetR; }
    const int extL = juce::jmax (0, juce::roundToInt (shownL)), extR = juce::jmax (0, juce::roundToInt (shownR));   // anchuras animadas
    int mainX = d.getCentreX() - Wmain / 2;
    mainX = juce::jmin (mainX, d.getRight() - S (8) - Wmain - extR);
    mainX = juce::jmax (mainX, d.getX() + S (8) + extL);
    const int H = S (128);
    const int px = mainX, py = d.getBottom() - S (10) - H;
    barRect = { px - extL, py, Wmain + extL + extR, H };
    const int my = py;

    // franja superior: On / Solo / Dyn / SP a la izquierda; banda anterior-siguiente, desplegar y cerrar a la derecha
    const int ty = my + S (6), th = S (20), gp = S (3);
    int x = px + pad;
    const int tabW = S (24);
    if (! noGain) { spTab.setBounds (x, ty, tabW, th); x += tabW + gp; }
    onBtn.setBounds (x, ty, S (36), th); x += S (36) + gp;
    soloBtn.setBounds (x, ty, S (42), th); x += S (42) + gp;
    if (! noGain) { dynBtn.setBounds (x, ty, S (56), th); x += S (56) + gp; spBtn.setBounds (x, ty, S (34), th); x += S (34) + gp; }
    int xr = px + Wmain - pad;
    closeBtn.setBounds (xr - S (20), ty, S (20), th); xr -= S (20) + gp;
    if (! noGain) { dyTab.setBounds (xr - tabW, ty, tabW, th); xr -= tabW + gp; }
    nextBtn.setBounds (xr - S (22), ty, S (22), th); xr -= S (22) + gp;
    bandBtn.setBounds (xr - S (60), ty, S (60), th); xr -= S (60) + gp;
    prevBtn.setBounds (xr - S (22), ty, S (22), th);
    for (auto* c : { (juce::Component*) &typeBtn, (juce::Component*) &onBtn, (juce::Component*) &soloBtn, (juce::Component*) &chBox,
                     (juce::Component*) &prevBtn, (juce::Component*) &nextBtn, (juce::Component*) &bandBtn, (juce::Component*) &closeBtn })
        c->setVisible (true);
    dynBtn.setVisible (! noGain); spBtn.setVisible (! noGain);
    spTab.setVisible (spOn); dyTab.setVisible (dynOn);
    spTab.setToggleState (spOpen, juce::dontSendNotification); dyTab.setToggleState (dyOpen, juce::dontSendNotification);
    slopeBox.setVisible (useSlopeBox);
    if (secDyn && extR > S (70)) scWarn.setBounds (px + Wmain + S (4), ty, extR - S (8), th);

    typeBtn.setBounds (px + pad, my + S (32), leftW, S (22));
    slopeBox.setBounds (px + pad, my + S (58), leftW, S (22));
    chBox.setBounds (px + pad, my + S (84), leftW, S (22));
    soloGainLbl.setBounds (px + pad, my + S (108), leftW, S (16));

    const int areaH = S (66);
    int kx = px + pad + leftW + S (8) + juce::jmax (0, (Wmain - (pad + leftW + S (8) + knobsW + pad)) / 2);   // los mandos principales quedan centrados
    for (int i : main)
    {
        const int dm = dia (i), cell = dm + S (16);
        knobs[(size_t) i].s.setBounds (kx + (cell - dm) / 2, my + S (30) + (areaH - dm) / 2, dm, dm);
        knobs[(size_t) i].s.setVisible (true);
        knobs[(size_t) i].s.setTooltip (knobs[(size_t) i].l.getText());
        knobCaps.push_back ({ i, juce::Rectangle<int> (kx - S (4), my + S (30) + areaH + S (1), cell + S (8), S (15)) });
        kx += cell;
    }

    // secciones desplegables (misma fila): menus a la izquierda de cada una y sus mandos
    auto placeKnobs = [&] (const bool* kSec, int cx)
    {
        const int dm = juce::jmin (S (44), cellW - S (4));
        int tx = cx + secLeft + S (8);
        for (int i = 0; i < kNumKnobs; ++i) if (kSec[i])
        {
            knobs[(size_t) i].s.setBounds (tx + (cellW - dm) / 2, my + S (30) + (areaH - dm) / 2, dm, dm);
            knobs[(size_t) i].s.setVisible (true);
            knobs[(size_t) i].s.setTooltip (knobCaption (i));
            knobCaps.push_back ({ i, juce::Rectangle<int> (tx, my + S (30) + areaH + S (1), cellW, S (15)) });
            tx += cellW;
        }
    };
    if (nSp > 0)
    {
        const int cx = px - fullL + S (8);
        drawerL = { px - extL, my + S (30), extL, H - S (36) };
        spDirBox.setBounds (cx, my + S (30), secLeft, S (20)); spSrcBox.setBounds (cx, my + S (52), secLeft, S (20));
        spFreeBtn.setBounds (cx, my + S (74), secLeft, S (20)); spTiltBtn.setBounds (cx, my + S (96), secLeft, S (20));
        for (auto* c : { (juce::Component*) &spDirBox, (juce::Component*) &spSrcBox, (juce::Component*) &spFreeBtn, (juce::Component*) &spTiltBtn }) c->setVisible (true);
        placeKnobs (k3, cx);
    }
    if (nDy > 0)
    {
        const int cx = px + Wmain + S (8);
        drawerR = { px + Wmain, my + S (30), extR, H - S (36) };
        dirBox.setBounds (cx, my + S (34), secLeft, S (22)); scSrcBox.setBounds (cx, my + S (62), secLeft, S (22)); freeBtn.setBounds (cx, my + S (90), secLeft, S (22));
        for (auto* c : { (juce::Component*) &dirBox, (juce::Component*) &scSrcBox, (juce::Component*) &freeBtn }) c->setVisible (true);
        placeKnobs (k2, cx);
    }
    drawerRect = drawerL.getUnion (drawerR);
    // botones A (automatico) junto al umbral del SP y a cada release: esquina superior derecha de su mando
    auto placeA = [&] (juce::TextButton& btn, int knobIdx)
    {
        const auto& sl = knobs[(size_t) knobIdx].s;
        if (! sl.isVisible()) return;
        const auto r = sl.getBounds();
        btn.setBounds (r.getRight() - S (14), r.getY() - S (14), S (16), S (14));   // sobre la esquina del mando, sin tocar al vecino
        btn.setVisible (true); btn.toFront (false);
    };
    if (secDyn) { placeA (autoRelBtn, kRelease); placeA (autoThrBtn, kThr); }
    if (secSp) { placeA (spAutoThrBtn, kSpThr); placeA (spAutoRelBtn, kSpRel); }
    {   // las secciones Dynamic / SP aparecen con fundido mientras el panel se ensancha
        const float pL = fullL > 0 ? juce::jlimit (0.f, 1.f, (float) extL / (float) fullL) : 1.f;
        const float pR = fullR > 0 ? juce::jlimit (0.f, 1.f, (float) extR / (float) fullR) : 1.f;
        for (auto* c : { (juce::Component*) &spDirBox, (juce::Component*) &spSrcBox, (juce::Component*) &spFreeBtn, (juce::Component*) &spTiltBtn, (juce::Component*) &spAutoThrBtn, (juce::Component*) &spAutoRelBtn })
            c->setAlpha (pL);
        for (auto* c : { (juce::Component*) &dirBox, (juce::Component*) &scSrcBox, (juce::Component*) &freeBtn, (juce::Component*) &autoRelBtn, (juce::Component*) &autoThrBtn })
            c->setAlpha (pR);
        for (int i = 0; i < kNumKnobs; ++i) knobs[(size_t) i].s.setAlpha ((k3[i] && nSp > 0) ? pL : (k2[i] && nDy > 0) ? pR : 1.f);
        sectionAlpha = juce::jmin (pL, pR);
    }
    valueEd.toFront (false);
}


// punteros a los ajustes ya buscados: antes cada lectura montaba un texto y lo buscaba en la lista de todos los ajustes (decenas de veces por fotograma)
std::atomic<float>* TitQEditor::rawp (int b, const char* name) const
{
    const uint64_t k = (uint64_t) (uintptr_t) name * 32u + (uint64_t) b;
    auto it = rawCache.find (k);
    if (it != rawCache.end()) return it->second;
    auto* p = proc.apvts.getRawParameterValue (pid (b, name));
    rawCache.emplace (k, p);
    return p;
}
std::atomic<float>* TitQEditor::rawg (const char* name) const
{
    const uint64_t k = (uint64_t) (uintptr_t) name * 32u + 31u + 0x4000000000000000ull;
    auto it = rawCache.find (k);
    if (it != rawCache.end()) return it->second;
    auto* p = proc.apvts.getRawParameterValue (name);
    rawCache.emplace (k, p);
    return p;
}

bool TitQEditor::isBandUsed (int b) const
{
    return rawp (b, "used")->load() > 0.5f;
}
bool TitQEditor::isBandOn (int b) const
{
    return isBandUsed (b) && rawp (b, "on")->load() > 0.5f;
}
bool TitQEditor::isFreeScOn (int b) const
{
    return rawp (b, "scfree")->load() > 0.5f;
}
bool TitQEditor::isDynActive (int b) const
{
    const int type = (int) std::lround (rawp (b, "type")->load());
    return isBandOn (b)
        && rawp (b, "dyn")->load() > 0.5f
        && ! typeHasNoGain (type);
}
int TitQEditor::firstFreeBand() const
{
    for (int b = 0; b < kNumBands; ++b)
        if (! isBandUsed (b)) return b;
    return -1;
}
float TitQEditor::fMinView() const { return (float) juce::jlimit (5, 100, hzMinSet); }
float TitQEditor::fMaxView() const
{
    const float nyq = (float) (0.5 * proc.currentSampleRate.load());
    return juce::jmax (fMinView() * 4.f, juce::jmin ((float) juce::jlimit (1000, 48000, hzMaxSet), nyq));
}
void TitQEditor::reloadColours()
{
    { const auto tm = TitQProcessor::settingStr ("thrmeter", ""); laf.meterCol = tm.isNotEmpty() ? juce::Colour::fromString (tm) : juce::Colours::white; }
    {   // colores del analizador: despues de ecualizar / antes de ecualizar / sidechain externo
        const auto p = TitQProcessor::settingStr ("anapost", ""), q = TitQProcessor::settingStr ("anapre", ""), c = TitQProcessor::settingStr ("anasc", "");
        anaPostFill = p.isNotEmpty() ? juce::Colour::fromString (p) : kPink;  anaPostLine = p.isNotEmpty() ? juce::Colour::fromString (p) : kPink2;
        anaPreC = q.isNotEmpty() ? juce::Colour::fromString (q) : juce::Colours::white;
        anaScC  = c.isNotEmpty() ? juce::Colour::fromString (c) : juce::Colour (0xff4fc3ff);
    }
    shrinkOn = TitQProcessor::settingInt ("dbShrink", 1) == 1;
    animMs   = juce::jlimit (20, 3000, TitQProcessor::settingInt ("dbAnimMs", 400));
    growMs   = juce::jlimit (100, 5000, TitQProcessor::settingInt ("dbGrowMs", 600));
    opPanel  = juce::jlimit (0, 100, TitQProcessor::settingInt ("opPanel", 30)) / 100.f;
    opFill   = juce::jlimit (0, 200, TitQProcessor::settingInt ("opFill", 100)) / 100.f;
    opShadow = juce::jlimit (0, 200, TitQProcessor::settingInt ("opShadow", 100)) / 100.f;
    opNode   = juce::jlimit (0, 100, TitQProcessor::settingInt ("opNode", 45)) / 100.f;
    opSpec   = juce::jlimit (0, 300, TitQProcessor::settingInt ("opSpec", 100)) / 100.f;
    popupMs  = juce::jlimit (0, 5000, TitQProcessor::settingInt ("popupMs", 800));
    hzMinSet = TitQProcessor::settingInt ("hzMin", 20);
    hzMaxSet = TitQProcessor::settingInt ("hzMax", 21000);
    for (int i = 0; i < titq::kNumBands; ++i)
    {
        const auto c = TitQProcessor::settingStr ("col" + juce::String (i + 1), "");
        slotCol[i] = c.isNotEmpty() ? juce::Colour::fromString (c) : defSlotColour (i);
    }
    for (int i = 0; i < 6; ++i)
    {
        auto t = juce::StringArray::fromTokens (TitQProcessor::settingStr ("rng" + juce::String (i + 1), ""), ",", "");
        colRanges[i] = {};
        if (t.size() == 3) { colRanges[i].lo = t[0].getDoubleValue(); colRanges[i].hi = t[1].getDoubleValue(); colRanges[i].c = juce::Colour::fromString (t[2]); colRanges[i].valid = colRanges[i].hi > colRanges[i].lo; }
    }
    colMode = TitQProcessor::settingInt ("colmode", 0);
    { const auto c = TitQProcessor::settingStr ("spcol", ""); spColour = c.isNotEmpty() ? juce::Colour::fromString (c) : juce::Colours::white; }
    { const auto c = TitQProcessor::settingStr ("dycol", ""); dyColour = c.isNotEmpty() ? juce::Colour::fromString (c) : juce::Colour (0xffff3fb0); }
    spColMode = TitQProcessor::settingInt ("spcolmode", 0); dyColMode = TitQProcessor::settingInt ("dycolmode", 0);
    repaint();
}
juce::Colour TitQEditor::spShadowColour (int b) const { return spColMode == 1 ? bandColour (b) : spColour; }
juce::Colour TitQEditor::dynShadowColour (int b) const { return dyColMode == 1 ? dyColour : bandColour (b); }
juce::Colour TitQEditor::bandColour (int b) const
{
    if (colMode == 1)
    {
        const double fc = (double) rawp (b, "freq")->load();
        for (auto& r : colRanges) if (r.valid && fc >= r.lo && fc <= r.hi) return r.c;
    }
    return slotCol[juce::jlimit (0, titq::kNumBands - 1, b)];
}

float TitQEditor::dbRange() const
{
    return (float) gShown;   // ±3 ... ±30 (por defecto ±12; el valor de arranque se elige en Settings)
}
static double levelAtLeast (double db) { for (double l : { 3.0, 6.0, 12.0, 30.0 }) if (db <= l + 1.0e-6) return l; return 30.0; }
static double nextLevelUp (double cur)   { for (double l : { 3.0, 6.0, 12.0, 30.0 }) if (l > cur + 1.0e-6) return l; return 30.0; }
static double nextLevelDown (double cur) { double r = 3.0; for (double l : { 3.0, 6.0, 12.0, 30.0 }) if (l < cur - 1.0e-6) r = l; return r; }

void TitQEditor::edgeShrink()
{   // la escala vuelve a bajar sola cuando ya no hace falta (Ajustes: "Baja sola" o "Se queda donde sube"); nunca baja de la escala elegida/de arranque
    if (! shrinkOn || TitQProcessor::settingInt ("dbGrow", 1) != 1 || dragSpBand >= 0) { shrinkSince = 0; return; }   // (mientras se arrastra una banda tambien baja)
    double need = 0.0;
    for (int b = 0; b < kNumBands; ++b)
    {
        if (! isBandUsed (b) || ! isBandOn (b)) continue;
        const int t = (int) std::lround (rawp (b, "type")->load());
        if (! nodeIsDraggableInGain (t)) continue;
        const double g = rawp (b, "gain")->load();
        need = std::max (need, std::abs (g));
        if (isDynActive (b)) need = std::max (need, std::abs (g + (double) rawp (b, "range")->load()));
    }
    for (float v : totalDb) need = std::max (need, (double) std::abs (v));
    need += 0.5;
    const double target = levelAtLeast (std::max (need, baseScale));
    if (target >= gScale) { shrinkSince = 0; return; }
    const auto now = juce::Time::getMillisecondCounter();
    if (shrinkSince == 0) { shrinkSince = now; return; }
    if (now - shrinkSince < (juce::uint32) juce::jmax (300, growMs)) return;   // espera lo mismo que para subir antes de bajar un nivel
    shrinkSince = now;
    gScale = std::max (target, nextLevelDown (gScale)); showScale();   // baja al nivel anterior (30 -> 12 -> 6 -> 3)
}

void TitQEditor::edgeGrow (bool atEdge)
{
    if (! atEdge || TitQProcessor::settingInt ("dbGrow", 1) != 1) { edgeSince = 0; return; }
    const auto now = juce::Time::getMillisecondCounter();
    if (edgeSince == 0) { edgeSince = now; return; }
    if (now - edgeSince < (juce::uint32) growMs) return;   // hay que mantenerse en el borde: un paso cada growMs (Ajustes)
    edgeSince = now;
    growScaleTo (gScale + 0.5);   // un nivel cada vez (3 -> 6 -> 12 -> 30)
}

void TitQEditor::showScale()
{   // el selector muestra el valor actual; si no es uno de la lista (15, 21, 27...) se escribe como texto
    static const int sc[4] = { 3, 6, 12, 30 };
    int id = 0; for (int i = 0; i < 4; ++i) if (std::abs (sc[i] - gScale) < 0.01) id = i + 1;
    dbBox.setTextWhenNothingSelected (juce::String (juce::CharPointer_UTF8 ("\xc2\xb1")) + juce::String (juce::roundToInt (gScale)) + " dB");
    dbBox.setSelectedId (id, juce::dontSendNotification);
    repaint();
}

void TitQEditor::growScaleTo (double db)
{   // la escala solo tiene 4 niveles (3, 6, 12 y 30 dB): sube al siguiente que cubra db (el deslizamiento lo anima el temporizador)
    const double target = levelAtLeast (db);
    if (target > gScale) { gScale = nextLevelUp (gScale); showScale(); }
}

// ---------- crear / borrar bandas ----------
void TitQEditor::setParamGesture (const juce::String& id, float v)
{
    if (auto* p = proc.apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (v));
        p->endChangeGesture();
    }
}

void TitQEditor::resetBandParams (int b)
{
    static const char* ids[] = { "on", "type", "freq", "gain", "q", "slope", "boost", "atten", "solo", "dyn", "dyndir", "range",
                                 "thr", "ratio", "attack", "release", "knee", "scsrc", "scfree", "scfreq", "scq", "chmode",
                                 "sp", "spthr", "spdepth", "spratio", "spknee", "spatt", "sprel", "spdens", "splo", "sphi", "sptilt", "spdir", "spsrc",
                                 "spscfree", "spscfreq", "spscq", "used" };
    for (auto* id : ids)
        if (auto* p = proc.apvts.getParameter (pid (b, id)))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->getDefaultValue());
            p->endChangeGesture();
        }
}

int TitQEditor::createBand (float freq, float gainDb, const juce::String& typeName, float slope)
{
    const int b = firstFreeBand();                 // asignación secuencial: la primera banda libre
    if (b < 0) return -1;                          // las 32 bandas están en uso

    resetBandParams (b);
    const int ti = juce::jmax (0, typeNames().indexOf (typeName));
    setParamGesture (pid (b, "type"), (float) ti);
    setParamGesture (pid (b, "freq"), freq);
    setParamGesture (pid (b, "gain"), gainDb);
    setParamGesture (pid (b, "slope"), ti == Bell ? 12.f : slope);   // la Bell arranca con su forma clásica (12 dB/oct)
    setParamGesture (pid (b, "q"), (float) proc.clickConfig.newBandQ);
    setParamGesture (pid (b, "on"), 1.f);
    setParamGesture (pid (b, "used"), 1.f);        // al final: el audio nunca ve una banda a medio configurar
    selectBand (b);
    return b;
}

void TitQEditor::deleteBand (int b)
{
    if (! isBandUsed (b)) return;
    multiSel &= ~(1u << b);
    resetBandParams (b);                           // vuelve a quedar libre (used = false)
    updateEnabledStates();
}

// BOOBTEC: el mando de frecuencia pasa a ser un selector de pasos, de tope a tope.
//  Low: 20, 30, 60 y 100 Hz como en el original (frecuencias reales medidas 25, 45, 89.18 y 136.94 Hz).
//  High: 3, 4, 5, 8, 10, 12 y 16 kHz. (En High, el mando Slope pasa a ser el selector de corte del atten: 5, 10 y 20 kHz.)
void TitQEditor::setBoobtecFreqKnob (int mode)
{
    if (mode == boobStepped) return;
    const bool wasHigh = boobStepped == 2;
    boobStepped = mode;
    auto& k = knobs[kFreq];
    auto& sl = knobs[kSlope];
    if (wasHigh && mode != 2)
    {   // el mando Slope vuelve a su escala normal
        sl.s.onValueChange = nullptr; sl.s.textFromValueFunction = nullptr; sl.s.valueFromTextFunction = nullptr;
        sl.att = std::make_unique<SliderAtt> (proc.apvts, pid (selected, "slope"), sl.s);
    }
    if (mode != 0)
    {
        static const char* nomLow[4]  = { "20 Hz", "30 Hz", "60 Hz", "100 Hz" };
        static const char* nomHigh[7] = { "3 kHz", "4 kHz", "5 kHz", "8 kHz", "10 kHz", "12 kHz", "16 kHz" };
        const int n = mode == 2 ? 7 : 4;
        k.att.reset();
        k.s.lo = -1.0; k.s.hi = -1.0;
        k.s.setNormalisableRange (juce::NormalisableRange<double> (0.0, (double) (n - 1), 1.0));
        k.s.textFromValueFunction = [mode, n] (double v)
        {
            const int i = juce::jlimit (0, n - 1, (int) std::lround (v));
            return juce::String (mode == 2 ? nomHigh[i] : nomLow[i]);
        };
        k.s.valueFromTextFunction = [mode, n] (const juce::String& t)
        {
            const double nomL[4] = { 20.0, 30.0, 60.0, 100.0 }, nomH[7] = { 3.0, 4.0, 5.0, 8.0, 10.0, 12.0, 16.0 };
            double f = t.getDoubleValue();
            if (mode == 2 && f > 100.0) f /= 1000.0;
            const double* nom = mode == 2 ? nomH : nomL;
            int idx = 0; for (int i = 1; i < n; ++i) if (std::abs (f - nom[i]) < std::abs (f - nom[idx])) idx = i;
            return (double) idx;
        };
        k.s.onValueChange = [this, mode]
        {
            const int n2 = mode == 2 ? 7 : 4;
            const int idx = juce::jlimit (0, n2 - 1, (int) std::lround (knobs[kFreq].s.getValue()));
            setParamGesture (pid (selected, "freq"), (float) (mode == 2 ? kBoobHighSteps[idx] : kBoobtecSteps[idx]));
        };
        const float fNow = rawp (selected, "freq")->load();
        const double* st = mode == 2 ? kBoobHighSteps : kBoobtecSteps;
        int idx = 0; for (int i = 1; i < n; ++i) if (std::abs (std::log (fNow / (float) st[i])) < std::abs (std::log (fNow / (float) st[idx]))) idx = i;
        k.s.setValue ((double) idx, juce::dontSendNotification);
        k.s.updateText();
        if (mode == 2)
        {   // Atten Sel: 3 posiciones (5, 10, 20 kHz) sobre el parametro slope (0, 48, 96)
            sl.att.reset();
            sl.s.lo = -1.0; sl.s.hi = -1.0;
            sl.s.setNormalisableRange (juce::NormalisableRange<double> (0.0, 2.0, 1.0));
            sl.s.textFromValueFunction = [] (double v) { static const char* t[3] = { "5 kHz", "10 kHz", "20 kHz" }; return juce::String (t[juce::jlimit (0, 2, (int) std::lround (v))]); };
            sl.s.valueFromTextFunction = [] (const juce::String& t) { const double f = t.getDoubleValue(); return f >= 15.0 ? 2.0 : (f >= 7.0 ? 1.0 : 0.0); };
            sl.s.onValueChange = [this] { setParamGesture (pid (selected, "slope"), (float) (48 * juce::jlimit (0, 2, (int) std::lround (knobs[kSlope].s.getValue())))); };
            sl.s.setValue ((double) boobHighAttIndex (rawp (selected, "slope")->load()), juce::dontSendNotification);
            sl.s.updateText();
        }
    }
    else
    {
        k.s.onValueChange = nullptr;
        k.s.textFromValueFunction = nullptr;
        k.s.valueFromTextFunction = nullptr;
        k.att = std::make_unique<SliderAtt> (proc.apvts, pid (selected, "freq"), k.s);   // restaura el rango, la escala y el texto del parametro
    }
}

void TitQEditor::setSoloGainDb (double db)
{
    db = juce::jlimit (-30.0, 30.0, std::round (db * 10.0) / 10.0);
    proc.soloGainDb.store ((float) db);
    soloGainLbl.setText ("Solo " + juce::String (db > 0.0 ? "+" : "") + juce::String (db, 1), juce::dontSendNotification);
}

void TitQEditor::timerCallback()
{
    PerfScope perfT (gTimer); perfTick (false, (int) proc.currentSampleRate.load());
    animPanel = TitQProcessor::settingInt ("animPanel", 1) == 1;
    if (std::abs (targetL - shownL) > 0.5 || std::abs (targetR - shownR) > 0.5)
    {   // el panel se ensancha / estrecha con suavidad al abrir o cerrar las secciones Dynamic / SP
        if (! animPanel) { shownL = targetL; shownR = targetR; }
        else
        {
            const double k = 1.0 - std::exp (-(1000.0 / uiHz) / 55.0);
            shownL += (targetL - shownL) * k; shownR += (targetR - shownR) * k;
            if (std::abs (targetL - shownL) <= 0.5) shownL = targetL;
            if (std::abs (targetR - shownR) <= 0.5) shownR = targetR;
        }
        layoutPanel(); repaint();
    }
    if (holdBand >= 0 && hoverNode < 0 && editKnob < 0 && juce::Time::getMillisecondCounter() >= holdUntil)
    { holdBand = -1; repaint (displayArea().toNearestInt().expanded (4)); }
    if (++histTick >= (int) (uiHz / 10.0)) { histTick = 0; proc.historyPoll(); }
    undoBtn.setEnabled (proc.canUndo()); redoBtn.setEnabled (proc.canRedo());
    { const juce::String t = proc.abSlot() == 0 ? "A" : "B", c = proc.abSlot() == 0 ? "A>B" : "B>A";
      if (abBtn.getButtonText() != t) abBtn.setButtonText (t);
      if (abCopyBtn.getButtonText() != c) abCopyBtn.setButtonText (c); }
    // al elegir TIT SKY (11831.67 Hz) o BOOBTEC (25 Hz) en una banda, la frecuencia arranca en ese punto (después se puede mover)
    if (isBandUsed (selected))
    {
        const int tNow = (int) std::lround (rawp (selected, "type")->load());
        if (lastTypeSeen >= 0 && tNow != lastTypeSeen && tNow == TITSKY)
            setParamGesture (pid (selected, "freq"), (float) kTitSkyStartHz);
        else if (lastTypeSeen >= 0 && tNow != lastTypeSeen && tNow == BOOBTEC)
            setParamGesture (pid (selected, "freq"), (float) kBoobtecStartHz);
        else if (lastTypeSeen >= 0 && tNow != lastTypeSeen && tNow == Bell)
            setParamGesture (pid (selected, "slope"), 12.f);   // al pasar a Bell, vuelve la forma clásica
        else if (lastTypeSeen >= 0 && tNow != lastTypeSeen && tNow == BOOBTECHigh)
        {
            setParamGesture (pid (selected, "freq"), 10000.f);
            setParamGesture (pid (selected, "slope"), 48.f);   // Atten Sel en 10 kHz
        }
        else if (double sl = 0, sh = 0; shelfFreqLimits (tNow, sl, sh))
        {   // shelves emulados: la frecuencia no puede salirse del rango medido
            const double fNow = rawp (selected, "freq")->load();
            if (fNow < sl - 0.01 || fNow > sh + 0.01) setParamGesture (pid (selected, "freq"), (float) juce::jlimit (sl, sh, fNow));
        }
        else if (tNow == BOOBTEC)
        {   // BOOBTEC Low solo tiene los 4 pasos fijos de graves
            const float fNow = rawp (selected, "freq")->load();
            const float fSn = (float) boobtecSnap ((double) fNow);
            if (std::abs (fNow - fSn) > 0.001f) setParamGesture (pid (selected, "freq"), fSn);
        }
        else if (tNow == BOOBTECHigh)
        {   // BOOBTEC High: los 7 pasos de agudos
            const float fNow = rawp (selected, "freq")->load();
            const float fSn = (float) boobHighSnap ((double) fNow);
            if (std::abs (fNow - fSn) > 0.001f) setParamGesture (pid (selected, "freq"), fSn);
        }
        setBoobtecFreqKnob (tNow == BOOBTEC ? 1 : (tNow == BOOBTECHigh ? 2 : 0));
        if (boobStepped != 0)
        {   // sigue al parametro (automatizacion, presets, clic en la grafica): el mando muestra el paso que corresponde
            const float fNow = rawp (selected, "freq")->load();
            const double* st = boobStepped == 2 ? kBoobHighSteps : kBoobtecSteps;
            const int n = boobStepped == 2 ? 7 : 4;
            int idx = 0; for (int i = 1; i < n; ++i) if (std::abs (std::log (fNow / (float) st[i])) < std::abs (std::log (fNow / (float) st[idx]))) idx = i;
            if (! knobs[kFreq].s.isMouseButtonDown() && (int) std::lround (knobs[kFreq].s.getValue()) != idx)
                knobs[kFreq].s.setValue ((double) idx, juce::dontSendNotification);
        }
        lastTypeSeen = tNow;
    }

    if (std::abs (gShown - gScale) > 1.0e-3)
    {   // la escala visible se acerca a la objetivo con suavidad (60 fotogramas/s): nada de saltos al subir o bajar
        gShown += (gScale - gShown) * (1.0 - std::exp (-(1000.0 / uiHz) / (juce::jmax (20, animMs) / 3.0)));   // llega al ~95 % en animMs
        if (std::abs (gShown - gScale) < 0.02) gShown = gScale;
        curveDirty = true;
    }

    // la curva se evalúa a la frecuencia de muestreo real del filtrado (con oversampling), igual que el audio
    // (en fase lineal el filtro se calcula a 4x, sin la deformación del bilineal cerca de Nyquist)
    const int osIdx = juce::jlimit (0, 3, (int) std::lround (rawg ("os")->load()));
    const bool linear = rawg ("phase")->load() > 0.5f;
    viewFs = proc.currentSampleRate.load() * (linear ? 4.0 : (double) (1 << osIdx));
    osBox.setEnabled (! linear);
    lpqBox.setEnabled (linear);

    if ((tick % (int) juce::jmax (1.0, uiHz / 30.0)) == 0 || cacheSteps < 2)
    {   // curvas de las bandas: se rediseñan y se evaluan solo cuando cambia algo (a 30 Hz: no hace falta mas) (antes se hacia en cada fotograma para las 32)
        const auto disp = displayArea();
        // con una Q alta (picos estrechos) la rejilla de 1 muestra cada 3 px se salta la punta y el filo sale torcido / parpadea: se evalua a 1 muestra por pixel
        bool narrowPeak = false;
        for (int b = 0; b < kNumBands && ! narrowPeak; ++b)
            if (isBandUsed (b) && rawp (b, "q")->load() > 6.f) narrowPeak = true;
        const int steps = juce::jmax (2, (int) (disp.getWidth() / (narrowPeak ? 1.0f : 3.0f)));
        const bool grid = steps != cacheSteps || viewFs != cacheFs || fMinView() != cacheFMin || fMaxView() != cacheFMax || disp.getWidth() != cacheW;
        if (grid)
        {
            cacheSteps = steps; cacheFs = viewFs; cacheFMin = fMinView(); cacheFMax = fMaxView(); cacheW = disp.getWidth();
            stepFreq.assign ((size_t) steps + 1, 0.0);
            for (int i = 0; i <= steps; ++i) stepFreq[(size_t) i] = xToFreq (disp.getX() + disp.getWidth() * (float) i / (float) steps);
            stepTrig.assign ((size_t) steps + 1, {});
            for (int i = 0; i <= steps; ++i)
            {   // cos/sen de cada punto de la grafica, una sola vez por cuadricula (la curva de cada banda se evalua con ellos)
                const double w = 2.0 * juce::MathConstants<double>::pi * std::min (stepFreq[(size_t) i], 0.499 * viewFs) / viewFs;
                stepTrig[(size_t) i] = { std::cos (w), std::sin (w), std::cos (2.0 * w), std::sin (2.0 * w) };
            }
            for (auto& cs : curveSig) cs.valid = false;
        }
        totalDb.assign ((size_t) steps + 1, 0.f); totalGhostDb.assign ((size_t) steps + 1, 0.f);
        for (int b = 0; b < kNumBands; ++b)
        {
            auto& cs = curveSig[(size_t) b];
            magOn[(size_t) b] = false;
            if (! isBandUsed (b)) { cs.valid = false; continue; }
            auto s = proc.readBandSettings (b);
            if (isBoobtec (s.type))
            {   // BOOBTEC (pasos fijos): la curva y el nodo se deslizan de un paso al siguiente en vez de saltar
                float& fs = boobFreqShown[(size_t) b];
                if (fs <= 0.f || ! std::isfinite (fs)) fs = s.freq;
                const double lr = std::log ((double) s.freq / (double) fs);
                if (std::abs (lr) < 0.002) fs = s.freq;
                else fs = (float) ((double) fs * std::exp (lr * (1.0 - std::exp (-(1000.0 / uiHz) / 70.0))));   // ~210 ms hasta el 95 %
                s.freq = fs;
            }
            else boobFreqShown[(size_t) b] = -1.f;
            const bool dynOn = isDynActive (b);
            const double range = (double) rawp (b, "range")->load();
            const double amount = (double) proc.dynAmount[(size_t) b].load();

            BandSettings live, still, full;
            const double scLive  = applyDynamics (s, dynOn, range, amount, live);
            const double scStill = applyDynamics (s, dynOn, range, 0.0,    still);
            const double scFull  = applyDynamics (s, dynOn, range, 1.0,    full);
            if (! cs.valid || live != cs.live || still != cs.still || full != cs.full || scLive != cs.scL || scStill != cs.scS || scFull != cs.scF)
            {
                curveDirty = true; ++bandVer[(size_t) b];
                viewBands[(size_t) b].design (live,  viewFs, scLive);
                if (dynOn) { fullBands[(size_t) b].design (full, viewFs, scFull); ghostBands[(size_t) b].design (still, viewFs, scStill); }
                cs.live = live; cs.still = still; cs.full = full; cs.scL = scLive; cs.scS = scStill; cs.scF = scFull; cs.valid = true;
                auto& mv = magView[(size_t) b]; auto& mg = magGhost[(size_t) b]; auto& mf = magFull[(size_t) b];
                mv.assign ((size_t) steps + 1, 0.f); mg.assign ((size_t) steps + 1, 0.f); mf.assign ((size_t) steps + 1, 0.f);
                for (int i = 0; i <= steps; ++i)
                {
                    const auto& t = stepTrig[(size_t) i];
                    mv[(size_t) i] = (float) viewBands[(size_t) b].magnitudeDbPre (t.c1, t.s1, t.c2, t.s2);
                    if (dynOn) { mg[(size_t) i] = (float) ghostBands[(size_t) b].magnitudeDbPre (t.c1, t.s1, t.c2, t.s2); mf[(size_t) i] = (float) fullBands[(size_t) b].magnitudeDbPre (t.c1, t.s1, t.c2, t.s2); }
                    else mg[(size_t) i] = mv[(size_t) i];
                }
            }
            magOn[(size_t) b] = true;
            for (int i = 0; i <= steps; ++i) { totalDb[(size_t) i] += magView[(size_t) b][(size_t) i]; totalGhostDb[(size_t) i] += magGhost[(size_t) b][(size_t) i]; }
        }
        // SP: la curva rosa baila con la reduccion real que hace el motor espectral en cada frecuencia
        for (int i = 0; i <= steps; ++i) totalDb[(size_t) i] += proc.spReductionDb (stepFreq[(size_t) i]);
        if (proc.spRunning()) curveDirty = true;
    }

    {   // medidor del THR: nivel que ve la banda seleccionada (Dynamic: su detector con su frecuencia y Q; SP: su zona), en la escala del propio mando
        auto setMeter = [this] (int ki, double db, bool on)
        {
            auto& sl = knobs[(size_t) ki].s;
            const double p = on ? sl.valueToProportionOfLength (juce::jlimit (sl.getMinimum(), sl.getMaximum(), db)) : -1.0;
            const double old = (double) sl.getProperties().getWithDefault ("meter", -1.0);
            if (std::abs (p - old) > 0.004 || ((p < 0.0) != (old < 0.0))) { sl.getProperties().set ("meter", p); sl.repaint(); }
        };
        const bool used = isBandUsed (selected);
        const bool dOn = used && rawp (selected, "dyn")->load() > 0.5f && isBandOn (selected);
        const bool sOn = used && rawp (selected, "sp")->load() > 0.5f && isBandOn (selected);
        // el medidor se refresca a su propia velocidad (Ajustes, 30 por defecto): no hace falta repintar el mando en cada fotograma
        const int meterEvery = juce::jmax (1, juce::roundToInt (uiHz / (double) juce::jlimit (10, 60, meterFps)));
        if (((tick + 1) % meterEvery) == 0 || (! dOn && ! sOn))
        {
            setMeter (kThr,   dOn ? (double) proc.dynLevelDb[(size_t) selected].load() : -200.0, dOn);
            setMeter (kSpThr, sOn ? (double) proc.spLevelDb (selected) : -200.0, sOn);
        }
    }


    // analizador FFT a 30 Hz con suavizado (sube rápido, baja más despacio)
    ++tick;
    const bool specTick = (tick % (int) juce::jmax (1.0, uiHz / 30.0)) == 0;   // el espectro se actualiza a 30 Hz (como TIT METER)
    if (specTick && meterOn)
    {
        const double sr = proc.currentSampleRate.load();
        if (sr != specFs) { specFs = sr; specPre.prepare (sr); specPost.prepare (sr); specSc.prepare (sr); }
        const bool preOn = proc.specViewMode.load() == 0, scOn = proc.specScOn.load() && proc.extScActive.load();
        specPre.feed (proc.analyzerPre);  specPre.update (17.f / 30.f);     // misma caida que TIT METER con Release 1000 ms (17 dB/s); se alimenta siempre (la curva de la banda dinamica usa specPre)
        specPost.feed (proc.analyzerPost); specPost.update (17.f / 30.f);
        spLinePre.clear(); spFillPre.clear(); spLinePost.clear(); spFillPost.clear(); spLineSc.clear(); spFillSc.clear();
        if (preOn) buildSpectrumPaths (specPre, spLinePre, spFillPre);
        buildSpectrumPaths (specPost, spLinePost, spFillPost);
        if (scOn) { specSc.feed (proc.analyzerSc); specSc.update (17.f / 30.f); buildSpectrumPaths (specSc, spLineSc, spFillSc); }
    }

    if (! meterOn && specTick && ! spLinePost.isEmpty()) { spLinePre.clear(); spFillPre.clear(); spLinePost.clear(); spFillPost.clear(); spLineSc.clear(); spFillSc.clear(); }
    if (dragBand >= 0 && nodeIsDraggableInGain ((int) std::lround (rawp (dragBand, "type")->load())))
        edgeGrow (std::abs (rawp (dragBand, "gain")->load()) >= (float) gScale - 0.05f);
    else if (dragBand < 0 && dragRangeBand < 0) edgeSince = 0;
    if ((tick % (int) (uiHz / 10.0)) == 0) edgeShrink();
    if ((tick % (int) uiHz) == 0)
    {
        meterFps = TitQProcessor::settingInt ("spMeterFps", 30);
        const double want = TitQProcessor::settingInt ("fps", 30) == 60 ? 60.0 : 30.0;   // cambio de fotogramas hecho en Settings: se aplica al momento
        if (want != uiHz) { uiHz = want; startTimerHz ((int) uiHz); }
    }
    if ((tick % (int) uiHz) == 0) { reloadColours(); ++colVer; }   // recoge los cambios de colores hechos en Settings
    if ((tick % (int) (uiHz / 15.0)) == 0) updateEnabledStates();   // no hace falta recolocar todo el panel en cada fotograma
    if (specTick || curveDirty || isMouseButtonDownAnywhere())
        repaint (displayArea().toNearestInt().expanded (24));
    if (curveDirty) ++curveVer;   // la capa de curvas se rehace en este mismo fotograma
    curveDirty = false;
}

// ---------- geometría de la gráfica ----------
juce::Rectangle<float> TitQEditor::displayArea() const
{
    const float s = (float) scale;
    return { 40.f * s, 50.f * s, 1020.f * s, 508.f * s };
}
bool TitQEditor::scFreeActive (juce::String& fId, juce::String& qId) const
{
    if (! isBandUsed (selected)) return false;
    if (isFreeScOn (selected)) { fId = pid (selected, "scfreq"); qId = pid (selected, "scq"); return true; }
    const int type = (int) std::lround (rawp (selected, "type")->load());
    if (! typeHasNoGain (type) && rawp (selected, "sp")->load() > 0.5f && rawp (selected, "spscfree")->load() > 0.5f)
    { fId = pid (selected, "spscfreq"); qId = pid (selected, "spscq"); return true; }
    return false;
}

// bordes de la banda de escucha a partir de su centro y su Q (Q = x/(x^2-1) con x = sqrt(f2/f1))
void TitQEditor::scEdges (double f0, double q, double& f1, double& f2)
{
    q = juce::jmax (0.05, q);
    const double x = (1.0 + std::sqrt (1.0 + 4.0 * q * q)) / (2.0 * q);
    f1 = f0 / x; f2 = f0 * x;
}
void TitQEditor::scApply (const juce::String& fId, const juce::String& qId, double f1, double f2)
{
    f1 = juce::jlimit ((double) fMinView(), (double) fMaxView(), f1);
    f2 = juce::jlimit (f1 * 1.05, (double) fMaxView() * 1.05, f2);
    const double x = std::sqrt (f2 / f1);
    setParam (fId, (float) std::sqrt (f1 * f2));
    setParam (qId, (float) (x / (x * x - 1.0)));
}

std::vector<TitQEditor::ScBar> TitQEditor::scBars() const
{
    std::vector<ScBar> out;
    if (! isBandUsed (selected)) return out;
    const int type = (int) std::lround (rawp (selected, "type")->load());
    int idx = 0;
    if (isFreeScOn (selected) && rawp (selected, "dyn")->load() > 0.5f && ! typeHasNoGain (type))
        out.push_back ({ pid (selected, "scfreq"), pid (selected, "scq"), scStrip (idx++), false });
    if (! typeHasNoGain (type) && rawp (selected, "sp")->load() > 0.5f && rawp (selected, "spscfree")->load() > 0.5f)
        out.push_back ({ pid (selected, "spscfreq"), pid (selected, "spscq"), scStrip (idx++), true });
    return out;
}
juce::Rectangle<float> TitQEditor::scStrip (int idx) const
{
    const float s = (float) scale;
    const auto d = displayArea();
    const float yb = (barRect.isEmpty() ? d.getBottom() - 12.f * s : (float) barRect.getY() - 6.f * s) - 56.f * s;   // zona de la curva de escucha, justo encima del panel
    return { d.getX(), yb - (float) idx * 56.f * s, d.getWidth(), 56.f * s };
}
float TitQEditor::freqToX (float f) const   // 20 Hz ... 21 kHz, escala logarítmica
{
    const auto a = displayArea();
    const float lo = fMinView(), hi = fMaxView();
    return a.getX() + a.getWidth() * std::log (juce::jlimit (lo, hi, f) / lo) / std::log (hi / lo);
}
float TitQEditor::xToFreq (float x) const
{
    const auto a = displayArea();
    const float lo = fMinView(), hi = fMaxView();
    return lo * std::pow (hi / lo, juce::jlimit (0.f, 1.f, (x - a.getX()) / a.getWidth()));
}
float TitQEditor::dbToY (float db) const    // simétrico: +R arriba, -R abajo
{
    const auto a = displayArea();
    const float r = dbRange();
    return a.getCentreY() - juce::jlimit (-r, r, db) / r * (a.getHeight() * 0.5f);
}
float TitQEditor::yToDb (float y) const     // el tope de la escala limita el arrastre
{
    const auto a = displayArea();
    const float r = dbRange();
    return juce::jlimit (-r, r, (a.getCentreY() - y) / (a.getHeight() * 0.5f) * r);
}
bool TitQEditor::nodeIsDraggableInGain (int type) const
{
    return ! typeHasNoGain (type) && ! isBoobtec (type);
}
juce::Point<float> TitQEditor::nodePosition (int b) const
{
    const auto s = proc.readBandSettings (b);
    float db = 0.f;
    if (s.type == BOOBTEC)                     db = s.boost * (float) kBoobtecDbPerStep - s.atten * (float) kBoobtecAttDbPerStep;
    else if (s.type == BOOBTECHigh)           db = s.boost * (float) kBoobHighDbPerStep - s.atten * (float) kBoobHighAttDbPerStep;
    else if (nodeIsDraggableInGain (s.type))  db = s.gain;
    const float fShow = (isBoobtec (s.type) && boobFreqShown[(size_t) b] > 0.f) ? boobFreqShown[(size_t) b] : s.freq;
    return { freqToX (fShow), dbToY (db) };
}
int TitQEditor::findNode (juce::Point<float> p) const    // solo bandas creadas
{
    int hit = -1;
    float best = 14.f * (float) scale;
    for (int b = 0; b < kNumBands; ++b)
    {
        if (! isBandUsed (b)) continue;
        const float d = nodePosition (b).getDistanceFrom (p);
        if (d < best) { best = d; hit = b; }
    }
    return hit;
}
void TitQEditor::setParam (const juce::String& id, float v)
{
    if (auto* p = proc.apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (v));
}
void TitQEditor::toggleParam (const juce::String& id)
{
    if (auto* p = proc.apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.f : 1.f);
        p->endChangeGesture();
    }
}

// ---------- ratón ----------
void TitQEditor::emptyClick (juce::Point<float> pos)
{
    // zonas de DOBLE clic (p. ej. high shelf en 12-18 kHz): los dos clics se detectan aquí mismo, sin depender del evento de
    // doble clic del sistema (que se pierde si el ratón se mueve un píxel o si el segundo clic llega muy rápido)
        // UN SOLO CLIC en una zona vacia crea una banda en la primera posicion libre (1..32), tambien en las zonas de agudos
        const int nb = createNewBandAt (pos);
        if (nb >= 0) lastCreateMs = juce::Time::getMillisecondCounter();
}

double TitQEditor::spectrumPeakNear (double f) const
{
    const int nb = specPre.numBars();
    if (nb < 2 || specPre.sampleRate() <= 0.0) return f;
    const auto& ed = specPre.edges(); const auto sm = specPre.smooth();
    double best = f, bestV = -1.0e9;
    for (int i = 0; i < nb; ++i)
    {
        const double fc = std::sqrt (ed[(size_t) i] * ed[(size_t) i + 1]);
        if (fc < f / 1.26 || fc > f * 1.26) continue;
        if (sm[(size_t) i] > bestV) { bestV = sm[(size_t) i]; best = fc; }
    }
    return best;
}

void TitQEditor::copyBands()
{
    uint32_t bits = multiSel;
    if (bits == 0 && isBandUsed (selected)) bits = 1u << selected;
    juce::XmlElement root ("TitQBands");
    for (int b = 0; b < kNumBands; ++b)
    {
        if (! (bits & (1u << b)) || ! isBandUsed (b)) continue;
        auto* e = root.createNewChildElement ("Band");
        const juce::String prefix = pid (b, "");
        for (auto* p : proc.getParameters())
            if (auto* ap = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
                if (ap->paramID.startsWith (prefix)) e->setAttribute (ap->paramID.substring (prefix.length()), (double) p->getValue());
    }
    if (root.getNumChildElements() > 0) juce::SystemClipboard::copyTextToClipboard (root.toString());
}

void TitQEditor::pasteBands()
{
    auto xml = juce::XmlDocument::parse (juce::SystemClipboard::getTextFromClipboard());
    if (xml == nullptr || ! xml->hasTagName ("TitQBands")) return;
    uint32_t newSel = 0; int first = -1;
    for (auto* e = xml->getFirstChildElement(); e != nullptr; e = e->getNextElement())
    {
        const int b = firstFreeBand();
        if (b < 0) break;
        resetBandParams (b);
        for (int i = 0; i < e->getNumAttributes(); ++i)
        {
            const auto name = e->getAttributeName (i);
            if (name == "used") continue;
            if (auto* p = proc.apvts.getParameter (pid (b, name.toRawUTF8())))
            {
                p->beginChangeGesture(); p->setValueNotifyingHost ((float) e->getAttributeValue (i).getDoubleValue()); p->endChangeGesture();
            }
        }
        setParamGesture (pid (b, "used"), 1.f);     // al final: el audio nunca ve una banda a medio configurar
        newSel |= (1u << b); if (first < 0) first = b;
    }
    if (first >= 0) { multiSel = newSel; selectBand (first); updateEnabledStates(); repaint(); }
}

void TitQEditor::deleteSelection()
{
    uint32_t bits = multiSel;
    if (bits == 0 && isBandUsed (selected)) bits = 1u << selected;
    for (int b = 0; b < kNumBands; ++b) if (bits & (1u << b)) deleteBand (b);
    multiSel = 0;
    repaint();
}

bool TitQEditor::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) { deleteSelection(); return true; }
    if (k.getModifiers().isCommandDown() && (k.getKeyCode() == 'C' || k.getKeyCode() == 'c')) { copyBands(); return true; }
    if (k.getModifiers().isCommandDown() && (k.getKeyCode() == 'V' || k.getKeyCode() == 'v')) { pasteBands(); return true; }
    {   // Ctrl/Cmd+Z deshace, Ctrl/Cmd+Y o Ctrl/Cmd+Mayús+Z rehace
        const int kc = k.getKeyCode(); const bool cmd = k.getModifiers().isCommandDown();
        if (cmd && (kc == 'Z' || kc == 'z'))
        {
            if (k.getModifiers().isShiftDown()) proc.historyRedo(); else proc.historyUndo();
            multiSel = 0; selectBand (selected); repaint(); return true;
        }
        if (cmd && (kc == 'Y' || kc == 'y')) { proc.historyRedo(); multiSel = 0; selectBand (selected); repaint(); return true; }
    }
    if (k == juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0))
    {   // Ctrl/Cmd + A: selecciona todas las bandas creadas
        multiSel = 0;
        for (int b = 0; b < kNumBands; ++b) if (isBandUsed (b)) multiSel |= (1u << b);
        repaint(); return true;
    }
    if (k == juce::KeyPress::escapeKey && multiSel != 0) { multiSel = 0; repaint(); return true; }
    return false;
}


bool TitQEditor::curveAtX (float x, float& yOut) const
{
    const auto d = displayArea();
    if (cacheSteps < 2 || (int) totalDb.size() != cacheSteps + 1 || d.getWidth() <= 0.f) return false;
    const float pos = juce::jlimit (0.f, (float) cacheSteps - 0.001f, (x - d.getX()) / d.getWidth() * (float) cacheSteps);
    const int i = (int) pos; const float fr = pos - (float) i;
    yOut = dbToY (totalDb[(size_t) i] * (1.f - fr) + totalDb[(size_t) i + 1] * fr);
    return true;
}

bool TitQEditor::curveHover (juce::Point<float> p, juce::Point<float>& snapped) const
{
    if (barRect.contains (p.toInt()) || drawerRect.contains (p.toInt())) return false;
    const auto d = displayArea();
    if (! d.contains (p) || dragBand >= 0 || dragRangeBand >= 0 || dragSpBand >= 0 || dragSc) return false;
    if (! panelRect.isEmpty() && panelRect.contains (p.toInt())) return false;
    for (const auto& sb : scBars()) if (sb.strip.contains (p)) return false;
    if (findNode (p) >= 0 || findDynCurve (p) >= 0) return false;
    float yc = 0.f;
    if (! curveAtX (p.x, yc)) return false;
    if (std::abs (p.y - yc) > 14.f * (float) scale) return false;
    snapped = { p.x, yc };
    return true;
}

void TitQEditor::mouseMove (const juce::MouseEvent& e)
{
    { const int hn = (barRect.contains (e.getPosition()) || drawerRect.contains (e.getPosition())) ? -1 : findNode (e.position);
      if (hn != hoverNode)
      {
          if (hn < 0 && hoverNode >= 0) { holdBand = hoverNode; holdUntil = juce::Time::getMillisecondCounter() + (juce::uint32) popupMs; }   // el indicador se queda un instante
          if (hn >= 0) holdBand = -1;
          hoverNode = hn; repaint (displayArea().toNearestInt().expanded (4));
      }
      if (hn < 0 && holdBand >= 0)
      {   // con el raton encima del indicador se mantiene
          juce::Rectangle<float> bx; juce::String t[3]; int k[3]; int n = 0;
          if (nodePopup (holdBand, bx, t, k, n) && bx.expanded (4.f * (float) scale).contains (e.position))
              holdUntil = juce::Time::getMillisecondCounter() + (juce::uint32) popupMs;
      } }
    juce::Point<float> sp;
    const bool on = ! e.mods.isAltDown() && curveHover (e.position, sp);
    if (on != hoverOn || (on && sp != hoverPt))
    {
        const auto old = hoverPt;
        hoverOn = on; hoverPt = sp;
        const int m = (int) (16.f * (float) scale);
        repaint (juce::Rectangle<int> ((int) hoverPt.x - m, (int) hoverPt.y - m, 2 * m, 2 * m));
        repaint (juce::Rectangle<int> ((int) old.x - m, (int) old.y - m, 2 * m, 2 * m));
    }
}

void TitQEditor::mouseExit (const juce::MouseEvent&)
{
    if (hoverOn || hoverNode >= 0)
    {
        if (hoverNode >= 0) { holdBand = hoverNode; holdUntil = juce::Time::getMillisecondCounter() + (juce::uint32) popupMs; }
        hoverOn = false; hoverNode = -1; repaint (displayArea().toNearestInt().expanded (4));
    }
}

// peso de la sombra SP en el punto i de la rejilla: sigue la forma real de la curva de la banda (curva / ganancia), asi la sombra queda
// paralela a la campana o al shelf (tambien cerca de Nyquist); con ganancia casi nula es la zona de la Q
double TitQEditor::spGain (int b) const
{   // ganancia de la banda para la sombra SP. BOOBTEC no usa "gain" (boost y atten dan una curva con realce Y hueco): la sombra copia la forma real
    // de su curva, y su "ganancia" es el pico absoluto de esa curva. Se lee UNA vez por banda y fotograma, no por punto
    const auto bs = proc.readBandSettings (b);
    const bool boob = bs.type == BOOBTEC || bs.type == BOOBTECHigh;
    spAbsShape[(size_t) b] = false;
    if (boob && ! magGhost[(size_t) b].empty())
    {
        double pk = 0.0;
        for (const float v : magGhost[(size_t) b]) pk = std::max (pk, (double) std::abs (v));
        spAbsShape[(size_t) b] = true;
        return pk;
    }
    if (bs.type == BOOBTEC) return (double) bs.boost * kBoobtecDbPerStep - (double) bs.atten * kBoobtecAttDbPerStep;
    if (bs.type == BOOBTECHigh) return (double) bs.boost * kBoobHighDbPerStep - (double) bs.atten * kBoobHighAttDbPerStep;
    return (double) bs.gain;
}
double TitQEditor::spWeightAt (int b, int i, const titq::SpBand& sb, double f, double gIn) const
{
    const double z = titq::SpectralEngine::zoneWeight (sb, f);
    if ((size_t) i >= magGhost[(size_t) b].size()) return z;
    const double g = std::isnan (gIn) ? spGain (b) : gIn;
    const double ag = std::abs (g);
    if (ag <= 0.1) return z;
    const double t = juce::jlimit (0.0, 1.0, (ag - 0.1) / 0.9);                 // con ganancia casi nula se usa la zona de la Q; despues la forma real de la banda
    const double m = (double) magGhost[(size_t) b][(size_t) i];
    const double shape = juce::jlimit (0.0, 1.0, (spAbsShape[(size_t) b] ? std::abs (m) : m) / g);   // BOOBTEC: la sombra sigue el contorno de la curva (realce y hueco)
    return t * t * (3.0 - 2.0 * t) * shape + (1.0 - t * t * (3.0 - 2.0 * t)) * z;
}

int TitQEditor::findSpCurve (juce::Point<float> p, float& weightOut, bool inside) const
{   // borde inferior de la sombra azul del SP de cada banda: se puede agarrar y arrastrar para cambiar su rango
    const auto d = displayArea();
    if (! d.contains (p) || cacheSteps < 2) return -1;
    const double f = xToFreq (p.x);
    const int i = juce::jlimit (0, cacheSteps, juce::roundToInt ((p.x - d.getX()) / d.getWidth() * (float) cacheSteps));
    const float tol = 8.f * (float) scale;
    int best = -1; float bestDist = 1.0e9f;
    for (int b = 0; b < kNumBands; ++b)
    {
        if (! isBandUsed (b) || ! isBandOn (b) || (size_t) i >= magGhost[(size_t) b].size() || ! magOn[(size_t) b]) continue;
        const auto sb = proc.readSpBand (b);
        if (! sb.active) continue;
        const double w = spWeightAt (b, i, sb, f);
        if (w < 0.15) continue;
        const float y0 = dbToY (magGhost[(size_t) b][(size_t) i]);
        const float y1 = dbToY ((float) (magGhost[(size_t) b][(size_t) i] + sb.depthDb * w));
        if (std::abs (y1 - y0) < 3.f * (float) scale) continue;
        float dist = std::abs (p.y - y1);
        if (inside) { if (p.y < std::min (y0, y1) - tol || p.y > std::max (y0, y1) + tol) continue; dist = 0.f; }
        else if (dist > tol) continue;
        if (b == selected) dist -= 4.f;
        if (dist < bestDist) { bestDist = dist; best = b; weightOut = (float) w; }
    }
    return best;
}

int TitQEditor::findDynCurve (juce::Point<float> p, bool inside) const
{
    const auto d = displayArea();
    if (! d.contains (p)) return -1;
    const double f = xToFreq (p.x);
    const float tol = 8.f * (float) scale;
    int best = -1; float bestDist = 1.0e9f;
    for (int b = 0; b < kNumBands; ++b)
    {
        if (! isBandUsed (b) || ! isBandOn (b) || ! isDynActive (b)) continue;
        const int type = (int) std::lround (rawp (b, "type")->load());
        if (isBoobtec (type) || ! nodeIsDraggableInGain (type)) continue;
        const float yFull  = dbToY ((float) fullBands[(size_t) b].magnitudeDb (f, viewFs));
        const float yStill = dbToY ((float) ghostBands[(size_t) b].magnitudeDb (f, viewFs));
        if (std::abs (yFull - yStill) < 3.f * (float) scale) continue;       // sin sombra visible en esta frecuencia
        float dist = std::abs (p.y - yFull);
        if (inside) { if (p.y < std::min (yFull, yStill) - tol || p.y > std::max (yFull, yStill) + tol) continue; dist = 0.f; }   // tambien dentro de la sombra
        else if (dist > tol) continue;
        if (b == selected) dist -= 4.f;                                       // a igualdad, la banda activa
        if (dist < bestDist) { bestDist = dist; best = b; }
    }
    return best;
}

void TitQEditor::closeRangeEditor()
{
    if (rangeEdit == nullptr) return;
    rangeEdit->setVisible (false);
    juce::Component::SafePointer<TitQEditor> safe (this);
    juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->rangeEdit.reset(); });
}

void TitQEditor::applyRangeEditor()
{
    if (rangeEdit == nullptr || ! rangeEdit->isVisible()) return;
    const juce::String t = rangeEdit->getText().trim();
    if (t.containsAnyOf ("0123456789") && rangeEditBand >= 0)
        setParamGesture (pid (rangeEditBand, rangeEditSp ? "spdepth" : "range"), juce::jlimit (-30.f, 30.f, t.getFloatValue()));
    closeRangeEditor();
}

void TitQEditor::showRangeEditor (int b, bool sp)
{
    if (! isBandUsed (b)) return;
    rangeEditSp = sp;
    const auto n = nodePosition (b);
    rangeEdit = std::make_unique<juce::TextEditor>();
    const int w = (int) (70.f * (float) scale), h = (int) (24.f * (float) scale);
    rangeEdit->setBounds ((int) n.x - w / 2, (int) juce::jlimit (displayArea().getY() + 2.f, displayArea().getBottom() - (float) h - 2.f, n.y - (float) h * 1.5f), w, h);
    rangeEdit->setJustification (juce::Justification::centred);
    rangeEdit->setInputRestrictions (7, "0123456789.-");
    rangeEdit->setTooltip (sp ? tr ("Rango del SP en dB: negativo (-) recorta, positivo (+) realza", "SP range in dB: negative (-) cuts, positive (+) boosts") : tr ("Rango dinámico en dB: positivo (+) sube, negativo (-) baja", "Dynamic range in dB: positive (+) boosts, negative (-) cuts"));
    rangeEdit->setText (juce::String (proc.apvts.getRawParameterValue (pid (b, sp ? "spdepth" : "range"))->load(), 1), false);
    rangeEdit->selectAll();
    rangeEditBand = b;
    rangeEdit->onReturnKey = [this] { applyRangeEditor(); };
    rangeEdit->onFocusLost = [this] { applyRangeEditor(); };
    rangeEdit->onEscapeKey = [this] { closeRangeEditor(); };
    addAndMakeVisible (*rangeEdit);
    rangeEdit->grabKeyboardFocus();
}

void TitQEditor::mouseDown (const juce::MouseEvent& e)
{
    if (barRect.contains (e.getPosition()) || drawerRect.contains (e.getPosition())) return;   // la barra y el panel no crean ni seleccionan bandas

    {   // clic en un valor del indicador del nodo: se escribe el numero
        const int pb = popupBand();
        juce::Rectangle<float> bx; juce::String t[3]; int k[3]; int n = 0;
        if (pb >= 0 && ! e.mods.isPopupMenu() && nodePopup (pb, bx, t, k, n) && bx.contains (e.position))
        {
            const float lh = 14.f * (float) scale;
            const int li = juce::jlimit (0, n - 1, (int) ((e.position.y - bx.getY() - 4.f * (float) scale) / lh));
            if (pb != selected) { selectBand (pb); }
            holdBand = pb; holdUntil = juce::Time::getMillisecondCounter() + 600000u;
            showValueEditor (k[li], bx.withTrimmedTop (4.f * (float) scale + li * lh).withHeight (lh).toNearestInt());
            return;
        }
    }
    if (holdBand >= 0 && editKnob < 0) { holdBand = -1; repaint (displayArea().toNearestInt().expanded (4)); }   // un clic fuera del indicador (p. ej. en la curva) lo quita
    dragRangeBand = -1; dragSpBand = -1;
    dragBand = -1;
    dragSc = false;
    dragFreqLocked = false;
    if (! panelRect.isEmpty() && panelRect.contains (e.getPosition())) return;   // clic dentro del panel de la banda

    // clic derecho sobre una banda: la borra
    if (e.mods.isPopupMenu())
    {
        const int hit = findNode (e.position);
        if (hit >= 0) showBandContextMenu (hit);      // clic derecho en el circulito de la banda: menu con todas sus opciones
        return;
    }

    // barra inferior del sidechain libre: botón On/Off y arrastre de la frecuencia de escucha
    if (isBandUsed (selected))
    {
        juce::String fId, qId; bool hitBar = false;
        for (const auto& sb : scBars()) if (! hitBar && sb.strip.contains (e.position)) { fId = sb.f; qId = sb.q; hitBar = true; }
        if (hitBar)
        {
            dragSc = true; dragScF = fId; dragScQid = qId;
            scEdges (proc.apvts.getRawParameterValue (fId)->load(), proc.apvts.getRawParameterValue (qId)->load(), dragScF1, dragScF2);
            const float xa = freqToX ((float) dragScF1), xb = freqToX ((float) dragScF2), tol = 10.f * (float) scale;
            dragScMode = std::abs (e.position.x - xa) <= tol ? 1 : std::abs (e.position.x - xb) <= tol ? 2 : 0;
            dragScMx0 = e.position.x;
            if (dragScMode == 0 && (e.position.x < xa || e.position.x > xb))
            {   // clic fuera de la barra: la barra se centra donde se pincha (mismo ancho)
                const double r = (double) xToFreq (e.position.x) / std::sqrt (dragScF1 * dragScF2);
                dragScF1 *= r; dragScF2 *= r;
            }
            proc.apvts.getParameter (fId)->beginChangeGesture();
            proc.apvts.getParameter (qId)->beginChangeGesture();
            scApply (fId, qId, dragScF1, dragScF2);
            repaint (displayArea().toNearestInt().expanded (4));
            return;
        }
    }

    // nodos de las bandas creadas (también las apagadas, para poder seleccionarlas)
    const int hit = findNode (e.position);
    if (hit < 0 && ! e.mods.isAltDown() && ! e.mods.isShiftDown() && ! e.mods.isCommandDown())
    {   // clic en la curva de rango de una banda dinamica: arrastrar arriba/abajo cambia el rango (encima = upward, debajo = downward)
        const int cb = findDynCurve (e.position);
        if (cb >= 0)
        {
            multiSel = 0; { const bool pc = panelClosed; selectBand (cb); panelClosed = pc; }   // pinchar la curva del rango NO reabre los mandos si los has cerrado
            dragRangeBand = cb; dragRangeY0 = e.position.y;
            dragRange0 = rawp (cb, "range")->load();
            proc.apvts.getParameter (pid (cb, "range"))->beginChangeGesture();
            grabKeyboardFocus(); repaint();
            return;
        }
        float wsp = 1.f;
        const int sbnd = findSpCurve (e.position, wsp);
        if (sbnd >= 0)
        {   // borde de la sombra del SP: arrastrar arriba/abajo cambia su rango (como en la dinamica)
            multiSel = 0; { const bool pc = panelClosed; selectBand (sbnd); panelClosed = pc; }
            dragSpBand = sbnd; dragSpY0 = e.position.y; dragSpW = juce::jmax (0.25f, wsp);
            dragSpDepth0 = rawp (sbnd, "spdepth")->load();
            proc.apvts.getParameter (pid (sbnd, "spdepth"))->beginChangeGesture();
            grabKeyboardFocus(); repaint();
            return;
        }
    }
    if (hit < 0 && displayArea().contains (e.position) && e.mods.isAltDown() && firstFreeBand() >= 0)
    {   // "spectrum grab" (Alt + clic): crea una campana en el pico del espectro más cercano; arrastrar arriba/abajo la sube o la baja
        const double fp = spectrumPeakNear (xToFreq (e.position.x));
        const int nb = createBand ((float) fp, 0.f, typeNames()[Bell], 12.f);
        if (nb >= 0)
        {
            lastCreateMs = juce::Time::getMillisecondCounter();
            dragBand = nb; dragFreqLocked = true;
            dragStartY = e.position.y; dragBoost0 = 0.f;
            proc.apvts.getParameter (pid (nb, "freq"))->beginChangeGesture();
            proc.apvts.getParameter (pid (nb, "gain"))->beginChangeGesture();
            proc.apvts.getParameter (pid (nb, "boost"))->beginChangeGesture();
        }
        return;
    }
    if (hit < 0 && displayArea().contains (e.position) && (e.mods.isShiftDown() || e.mods.isCommandDown()))
    {   // Mayús/Ctrl + arrastrar: recuadro de selección también sobre la curva (añade a la selección)
        marqueeActive = true; marqueeMoved = false; marqueeAdd = true;
        marqueeStart = marqueeNow = e.position;
        grabKeyboardFocus();
        return;
    }
    if (hit < 0 && displayArea().contains (e.position))
    {
        juce::Point<float> sp;
        if (curveHover (e.position, sp))
        {   // sobre la curva (se ve el circulito): un clic crea la banda y se puede arrastrar enseguida
            hoverOn = false;
            const int nb = createNewBandAt (sp);
            if (nb >= 0)
            {
                lastCreateMs = juce::Time::getMillisecondCounter();
                if (isBandOn (nb) && nodeIsDraggableInGain ((int) std::lround (rawp (nb, "type")->load())))
                {
                    dragBand = nb; dragFreqLocked = false;
                    dragStartY = e.position.y; dragBoost0 = rawp (nb, "boost")->load();
                    proc.apvts.getParameter (pid (nb, "freq"))->beginChangeGesture();
                    proc.apvts.getParameter (pid (nb, "gain"))->beginChangeGesture();
                    proc.apvts.getParameter (pid (nb, "boost"))->beginChangeGesture();
                }
            }
            grabKeyboardFocus(); repaint();
            return;
        }
        // fuera de la curva: arrastrar dibuja un recuadro de selección (un clic suelto solo quita la selección)
        marqueeActive = true; marqueeMoved = false; marqueeAdd = e.mods.isShiftDown() || e.mods.isCommandDown();
        marqueeStart = marqueeNow = e.position;
        grabKeyboardFocus();
        return;
    }
    grabKeyboardFocus();
    if (hit >= 0 && (e.mods.isShiftDown() || e.mods.isCommandDown()))
    {   // Mayús/Ctrl + clic: añade o quita la banda de la selección múltiple
        multiSel ^= (1u << hit);
        if (isBandUsed (selected) && (multiSel & (1u << selected)) == 0 && (multiSel & (1u << hit))) multiSel |= (1u << selected);
        selectBand (hit);
        repaint();
        return;
    }
    if (hit >= 0 && (multiSel & (1u << hit)) == 0) multiSel = 0;   // clic en una banda fuera de la selección: se vuelve a una sola
    if (hit >= 0)
    {
        selectBand (hit);
        if (isBandOn (hit))   // una banda apagada se selecciona pero no se arrastra
        {
            dragBand = hit;
            dragStartY = e.position.y; dragBoost0 = rawp (hit, "boost")->load();
            proc.apvts.getParameter (pid (hit, "freq"))->beginChangeGesture();
            proc.apvts.getParameter (pid (hit, "gain"))->beginChangeGesture();
            proc.apvts.getParameter (pid (hit, "boost"))->beginChangeGesture();
        }
    }
}

void TitQEditor::mouseDrag (const juce::MouseEvent& e)
{
    PerfScope perfD (gDrag);
    if (marqueeActive)
    {
        marqueeNow = e.position;
        if (marqueeNow.getDistanceFrom (marqueeStart) > 5.f) marqueeMoved = true;
        repaint (displayArea().toNearestInt().expanded (4));
        return;
    }
    if (dragSpBand >= 0)
    {
        const float dDb = (yToDb (e.position.y) - yToDb (dragSpY0)) / dragSpW;
        const float r = juce::jlimit (-30.f, 30.f, std::round ((dragSpDepth0 + dDb) * 10.f) / 10.f);
        setParam (pid (dragSpBand, "spdepth"), std::abs (r) < 0.05f ? 0.f : r);
        repaint (displayArea().toNearestInt().expanded (4));
        return;
    }
    if (dragRangeBand >= 0)
    {
        const float dDb = yToDb (e.position.y) - yToDb (dragRangeY0);
        const float r = juce::jlimit (-30.f, 30.f, std::round ((dragRange0 + dDb) * 10.f) / 10.f);
        setParam (pid (dragRangeBand, "range"), std::abs (r) < 0.05f ? 0.f : r);
        if (TitQProcessor::settingInt ("dbGrow", 1) == 1)
        {
            const float g = rawp (dragRangeBand, "gain")->load();
            edgeGrow (std::abs (g + r) >= (float) gScale - 0.05f);
        }
        repaint (displayArea().toNearestInt().expanded (4));
        return;
    }
    if (dragSc)
    {   // curva de escucha del sidechain libre: horizontal = frecuencia, vertical = Q (arriba, mas estrecha)
        double r = (double) xToFreq (e.position.x) / (double) xToFreq (dragScMx0);
        double a = dragScF1, b = dragScF2;
        if (dragScMode == 0)      { r = juce::jlimit ((double) fMinView() / a, (double) fMaxView() / b, r); a *= r; b *= r; }
        else if (dragScMode == 1) a = juce::jlimit ((double) fMinView(), b / 1.05, a * r);
        else                      b = juce::jlimit (a * 1.05, (double) fMaxView(), b * r);
        scApply (dragScF, dragScQid, a, b);
        repaint (displayArea().toNearestInt().expanded (4));
        return;
    }
    if (dragBand < 0) return;
    const float f00 = rawp (dragBand, "freq")->load(), g00 = rawp (dragBand, "gain")->load();
    const int type0 = (int) std::lround (rawp (dragBand, "type")->load());
    { double fl = 20.0, fh = 1.0e9; double xf = xToFreq (e.position.x); if (shelfFreqLimits (type0, fl, fh)) xf = juce::jlimit (fl, fh, xf); if (type0 == BOOBTEC) xf = boobtecSnap (xf); else if (type0 == BOOBTECHigh) xf = boobHighSnap (xf); if (! dragFreqLocked) setParam (pid (dragBand, "freq"), (float) xf); }
    const int type = (int) std::lround (rawp (dragBand, "type")->load());
    if (nodeIsDraggableInGain (type))
    {
        const float g = yToDb (e.position.y);
        setParam (pid (dragBand, "gain"), g);
        edgeGrow (std::abs (g) >= (float) gScale - 0.05f);
    }
    else if (isBoobtec (type))   // BOOBTEC: arriba/abajo = control Boost (BOOB), 0..10; 1/4 de la altura del grafico = recorrido completo
        setParam (pid (dragBand, "boost"), juce::jlimit (0.f, 10.f, dragBoost0 + (dragStartY - e.position.y) / (displayArea().getHeight() * 0.25f) * 10.f));
    // seleccion multiple: las demas bandas seleccionadas se mueven con la misma variacion (proporcion en frecuencia, dB en ganancia)
    if (multiSel & (1u << dragBand))
    {
        const float f1 = rawp (dragBand, "freq")->load(), g1 = rawp (dragBand, "gain")->load();
        const double ratio = f00 > 0.f ? (double) f1 / f00 : 1.0;
        const float dg = g1 - g00;
        if (std::abs (ratio - 1.0) > 1e-9 || std::abs (dg) > 1e-6f)
            for (int b = 0; b < kNumBands; ++b)
            {
                if (b == dragBand || ! (multiSel & (1u << b)) || ! isBandUsed (b) || ! isBandOn (b)) continue;
                const int tb = (int) std::lround (rawp (b, "type")->load());
                if (isBoobtec (tb)) continue;
                if (! dragFreqLocked) setParam (pid (b, "freq"), (float) juce::jlimit (20.0, 20000.0, rawp (b, "freq")->load() * ratio));
                if (nodeIsDraggableInGain (tb) && std::abs (dg) > 1e-6f) setParam (pid (b, "gain"), rawp (b, "gain")->load() + dg);
            }
    }
}

void TitQEditor::mouseUp (const juce::MouseEvent& e)
{
    dragFreqLocked = false;
    if (dragSpBand >= 0) { proc.apvts.getParameter (pid (dragSpBand, "spdepth"))->endChangeGesture(); dragSpBand = -1; repaint(); return; }
    if (dragRangeBand >= 0) { proc.apvts.getParameter (pid (dragRangeBand, "range"))->endChangeGesture(); dragRangeBand = -1; repaint(); return; }
    if (marqueeActive)
    {
        marqueeActive = false;
        if (marqueeMoved)
        {
            const auto r = juce::Rectangle<float> (marqueeStart, e.position);
            uint32_t sel = marqueeAdd ? multiSel : 0;
            int first = -1;
            for (int b = 0; b < kNumBands; ++b)
                if (isBandUsed (b) && r.contains (nodePosition (b))) { sel |= (1u << b); if (first < 0) first = b; }
            multiSel = sel;
            if (first >= 0) selectBand (first);
        }
        else if (! marqueeAdd) multiSel = 0;           // clic suelto en vacío: se quita la selección múltiple (la banda se crea en la curva o con doble clic)
        repaint();
        return;
    }
    if (dragSc)
    {
        proc.apvts.getParameter (dragScF)->endChangeGesture();
        proc.apvts.getParameter (dragScQid)->endChangeGesture();
    }
    if (dragBand >= 0)
    {
        proc.apvts.getParameter (pid (dragBand, "freq"))->endChangeGesture();
        proc.apvts.getParameter (pid (dragBand, "gain"))->endChangeGesture();
        proc.apvts.getParameter (pid (dragBand, "boost"))->endChangeGesture();
    }
    dragBand = -1;
    dragSc = false;
}

void TitQEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) return;
    if (! panelRect.isEmpty() && panelRect.contains (e.getPosition())) return;
    // el segundo clic de un doble clic que acaba de crear una banda no debe apagarla
    if (juce::Time::getMillisecondCounter() - lastCreateMs < 600) return;
    const auto& cfg = proc.clickConfig;
    const int hit = findNode (e.position);
    if (hit < 0)
    {
        // doble clic en el borde o DENTRO de la sombra (Dynamic: gris/verde, SP: azul): escribir el rango
        float spw = 0.f;
        int cb = findDynCurve (e.position), sb = findSpCurve (e.position, spw);
        if (cb < 0 && sb < 0) { cb = findDynCurve (e.position, true); sb = findSpCurve (e.position, spw, true); }
        if (cb >= 0) { const bool pc = panelClosed; selectBand (cb); panelClosed = pc; showRangeEditor (cb, false); return; }
        if (sb >= 0) { const bool pc = panelClosed; selectBand (sb); panelClosed = pc; showRangeEditor (sb, true); return; }   // doble clic en el borde de la sombra azul del SP: escribir su rango
        if (displayArea().contains (e.position) && createNewBandAt (e.position) >= 0) lastCreateMs = juce::Time::getMillisecondCounter();   // doble clic en vacío: crea la banda donde se pulsa
        return;
    }
    if (cfg.bandDoubleClick == "ToggleOnOff")  toggleParam (pid (hit, "on"));
    else if (cfg.bandDoubleClick == "Delete")  deleteBand (hit);
}

int TitQEditor::zoneAt (juce::Point<float> pos) const
{
    const auto& cfg = proc.clickConfig;
    const float f = xToFreq (pos.x), db = yToDb (pos.y);
    for (int i = 0; i < ClickConfig::kNumZones; ++i)
    {
        const auto& z = cfg.zones[i];
        if (z.action != "None" && f >= z.minHz && f <= z.maxHz && db >= z.minDb && db <= z.maxDb) return i;
    }
    return -1;
}

int TitQEditor::createNewBandAt (juce::Point<float> pos)
{
    const auto& cfg = proc.clickConfig;
    const int zi = zoneAt (pos);
    return createZoneBand (pos, zi);
}

int TitQEditor::createZoneBand (juce::Point<float> pos, int zi)
{
    const auto& cfg = proc.clickConfig;
    const float f = xToFreq (pos.x);
    juce::String typeName = cfg.newBandType;
    float slope = (float) cfg.newBandSlope;

    if (zi >= 0)
    {
        typeName = ClickConfig::typeForAction (cfg.zones[zi].action);
        slope = (float) cfg.zones[zi].slope;
    }

    const int ti = typeNames().indexOf (typeName);
    const bool isCut = (ti == LowCut || ti == HighCut);
    const float gain = (cfg.gainFromClick && ! isCut && ! isBoobtec (ti)) ? yToDb (pos.y) : 0.f;
    return createBand (f, gain, typeName, slope);
}

void TitQEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    // rueda sobre la barra del sidechain libre: ajusta la Q (anchura) de la banda de escucha
    for (const auto& sb : scBars())
        if (sb.strip.contains (e.position))
        {
            const float q = proc.apvts.getRawParameterValue (sb.q)->load();
            setParam (sb.q, q * std::exp (w.deltaY * 1.5f * (float) proc.clickConfig.wheelQSpeed));
            return;
        }

    // BOOBTEC: la rueda del raton sobre la grafica mueve el control ATTIT (arrastrar el nodo ya mueve BOOB), asi las curvas se hacen con una mano
    {
        int tb = findNode (e.position);
        if (tb < 0 && isBandUsed (selected) && displayArea().contains (e.position)) tb = selected;
        if (tb >= 0 && isBandOn (tb) && isBoobtec ((int) std::lround (rawp (tb, "type")->load())))
        {
            const float a = rawp (tb, "atten")->load();
            const float na = juce::jlimit (0.f, 10.f, std::round ((a + w.deltaY * 6.f * (float) proc.clickConfig.wheelQSpeed) * 20.f) / 20.f);   // pasos de 0,05
            if (tb != selected) selectBand (tb);
            if (na != a) setParamGesture (pid (tb, "atten"), na);
            return;
        }
    }

    // rueda sobre un nodo de banda: cambia su Q
    const auto& cfg = proc.clickConfig;
    if (! cfg.wheelQ) return;
    const int hit = findNode (e.position);
    if (hit < 0 || ! isBandOn (hit)) return;
    const int type = (int) std::lround (rawp (hit, "type")->load());
    if (type == LowCut || type == HighCut)
    {   // Low Cut / High Cut: la rueda cambia la pendiente (slope) un paso por cada muesca (hacia arriba = mas pendiente)
        { const float dy = w.deltaY * (float) cfg.wheelQSpeed; slopeWheelAcc += dy; if ((slopeWheelAcc > 0.f) != (dy > 0.f)) slopeWheelAcc = dy; }
        if (std::abs (slopeWheelAcc) < 0.05f) return;
        const int dir = slopeWheelAcc > 0.f ? 1 : -1; slopeWheelAcc = 0.f;
        const auto sv = slopeChoicesFor (type);
        const float cur = rawp (hit, "slope")->load();
        int idx = 0; for (size_t i = 1; i < sv.size(); ++i) if (std::abs (sv[i] - cur) < std::abs (sv[(size_t) idx] - cur)) idx = (int) i;
        const int ni = juce::jlimit (0, (int) sv.size() - 1, idx + dir);
        if (hit != selected) selectBand (hit);
        if (ni != idx) setParamGesture (pid (hit, "slope"), sv[(size_t) ni]);
        return;
    }
    if (! (type == Bell || type == LowShelf || type == HighShelf || type == TiltShelf || type == SLTIT || type == Notch || type == BandPass || type == AllPass)) return;

    auto* p = dynamic_cast<juce::RangedAudioParameter*> (proc.apvts.getParameter (pid (hit, "q")));
    if (p == nullptr) return;
    auto r = p->getNormalisableRange();
    double lo = r.start, hi = r.end;
    if (type == SLTIT) { lo = titq::kSltitQMin; hi = titq::kSltitQMax; }
    const float q = rawp (hit, "q")->load();
    const float nq = (float) juce::jlimit (lo, hi, (double) q * std::exp (w.deltaY * 1.5 * cfg.wheelQSpeed));
    if (hit != selected) selectBand (hit);
    setParamGesture (pid (hit, "q"), nq);
}

// ---------- analizador ----------
void TitQEditor::buildSpectrumPaths (const titspec::StereoSpectrum& sp, juce::Path& line, juce::Path& fill) const
{
    const float s = (float) scale;
    const auto disp = displayArea();
    const float bottom = disp.getBottom();
    const int nb = sp.numBars(); if (nb < 2 || sp.sampleRate() <= 0.0) return;
    const auto& ed = sp.edges(); std::vector<float> sm = sp.smooth(); if (! specFft) titspec::toneSkirt (sm);   // tono puro aislado: vecinas con la caida de la referencia (solo dibujo)
    auto yOf = [&] (float db, double) { const float t = juce::jlimit (0.f, 1.f, (db + 50.f) / 50.f);   // igual que TIT METER: dBFS sin inclinacion, -50 ... 0 dB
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
// firma de la geometria dibujada de una banda: si no cambia, se reutilizan sus trazados ya calculados (antes se rehacian en cada repintado)
size_t TitQEditor::gfxKey (int b, int steps, juce::Rectangle<int> dispI, int variant, const titq::SpBand* sb) const
{
    size_t h = 1469598103u;
    auto mix = [&] (size_t v) { h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2); };
    mix (bandVer[(size_t) b]); mix ((size_t) steps); mix ((size_t) variant);
    mix ((size_t) dispI.getX()); mix ((size_t) dispI.getY()); mix ((size_t) dispI.getWidth()); mix ((size_t) dispI.getHeight());
    mix (std::hash<float>() (dbRange())); mix (std::hash<double>() (scale));
    mix (std::hash<double>() (cacheFMin)); mix (std::hash<double>() (cacheFMax)); mix (std::hash<double>() (cacheFs));
    if (sb != nullptr)
    {
        mix (std::hash<double>() (sb->depthDb)); mix (std::hash<double>() (sb->freq)); mix (std::hash<double>() (sb->q));
        mix (std::hash<double>() (sb->lo)); mix (std::hash<double>() (sb->hi)); mix ((size_t) sb->shape); mix (sb->expand ? 1u : 0u);
    }
    return h;
}

void TitQEditor::paint (juce::Graphics& g)
{
    PerfScope perfP (gPaint);
    // CAPA ESTATICA (fondo + caja de la grafica + rejilla + escalas): se dibuja una sola vez y solo se rehace si cambia el tamaño, la escala de dB o el rango de Hz
    {
        const float rangeNow = dbRange();
        const int keyLang = titlang::isEn() ? 1 : 0;
        if (bgCache.isNull() || bgCache.getWidth() != getWidth() || bgCache.getHeight() != getHeight()
            || cacheViewMin != fMinView() || cacheViewMax != fMaxView() || cacheLang != keyLang)
        {
            cacheRangeDb = rangeNow; cacheViewMin = fMinView(); cacheViewMax = fMaxView(); cacheLang = keyLang;
            bgCache = juce::Image (juce::Image::ARGB, juce::jmax (1, getWidth()), juce::jmax (1, getHeight()), embedded);
            juce::Graphics bg (bgCache);
            const float s = (float) scale;
            const auto disp = displayArea();
            const int baseH = juce::roundToInt (614.0 * scale);
            bg.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            if (! embedded)
            {
                bg.setColour (juce::Colour (0xff0b0207)); bg.fillAll();
                bg.drawImage (background, juce::Rectangle<float> (0.f, 0.f, (float) getWidth(), (float) baseH), juce::RectanglePlacement::fillDestination);
            }

            bg.setColour (juce::Colours::black.withAlpha (0.5f));
            bg.fillRoundedRectangle (disp, 10.f * s);
            bg.setColour (kPink.withAlpha (0.6f));
            bg.drawRoundedRectangle (disp, 10.f * s, 1.2f);

            // rejilla de frecuencia (en cada número de la escala) y de dB (simétrica)
            for (int i = 0; i < kNumFreqLabels; ++i)
            {
                const float f = kFreqLabels[i];
                const bool strong = (f == 100.f || f == 1000.f || f == 10000.f);
                bg.setColour (juce::Colours::white.withAlpha (strong ? 0.14f : 0.06f));
                bg.drawVerticalLine ((int) freqToX (f), disp.getY(), disp.getBottom());
            }
            bg.setFont (10.f * s);
            bg.setColour (juce::Colours::white.withAlpha (0.6f));
            // escala de frecuencias inferior (20k se escribe a la izquierda de su línea y 21k a la derecha para que no se pisen)
            for (int i = 0; i < kNumFreqLabels; ++i)
            {
                const float f = kFreqLabels[i];
                if (f < fMinView() * 0.999f || f > fMaxView() * 1.001f) continue;
                const float x = freqToX (f);
                const float w = 30.f * s;
                const int y = (int) (disp.getBottom() - 15.f * s), h = (int) (13.f * s);
                if (f == 20000.f)      bg.drawText (fmtFreq (f), (int) (x - w - 1.f * s), y, (int) w, h, juce::Justification::centredRight);
                else if (f == 21000.f) bg.drawText (fmtFreq (f), (int) (x + 2.f * s), y, (int) w, h, juce::Justification::centredLeft);
                else                   bg.drawText (fmtFreq (f), (int) (x - w * 0.5f), y, (int) w, h, juce::Justification::centred);
            }
        }
    }
    g.drawImageAt (bgCache, 0, 0);
    {   // rejilla y numeros de dB: se dibujan en vivo (pocas lineas) para que la escala pueda animarse sin rehacer el fondo
        const float rangeNow = dbRange(), s0 = (float) scale;
        const auto disp0 = displayArea();
        const float dbLines[] = { -rangeNow, -rangeNow * 0.5f, rangeNow * 0.5f, rangeNow };
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        for (float db : dbLines) g.drawHorizontalLine ((int) dbToY (db), disp0.getX(), disp0.getRight());
        g.setColour (juce::Colours::white.withAlpha (0.28f));
        g.drawHorizontalLine ((int) dbToY (0.f), disp0.getX(), disp0.getRight());
        g.setFont (10.f * s0);
        g.setColour (juce::Colours::white.withAlpha (0.6f));
        for (float db : { -rangeNow, -rangeNow * 0.5f, 0.f, rangeNow * 0.5f, rangeNow })
            g.drawText (fmtDb (db), (int) disp0.getX() + 4, (int) dbToY (db) - 13, 40, 12, juce::Justification::left);
    }

    const float s = (float) scale;
    const auto disp = displayArea();
    const float range = dbRange();
    juce::ignoreUnused (range);

    // analizador FFT transparente: entrada (blanco tenue) y salida (rosa tenue); los trazados se construyen en el temporizador
    {
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (disp.toNearestInt());
        g.setColour (anaPreC.withAlpha (juce::jmin (1.f, 0.06f * opSpec)));
        g.fillPath (spFillPre);
        g.setColour (anaPreC.withAlpha (juce::jmin (1.f, 0.22f * opSpec)));
        g.strokePath (spLinePre, juce::PathStrokeType (1.f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (! spLineSc.isEmpty())   // entrada de sidechain externo (azul): para ver donde choca con la senal
        {
            g.setColour (anaScC.withAlpha (juce::jmin (1.f, 0.10f * opSpec))); g.fillPath (spFillSc);
            g.setColour (anaScC.withAlpha (juce::jmin (1.f, 0.65f * opSpec))); g.strokePath (spLineSc, juce::PathStrokeType (1.1f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        g.setColour (anaPostFill.withAlpha (juce::jmin (1.f, 0.16f * opSpec)));
        g.fillPath (spFillPost);
        g.setColour (anaPostLine.withAlpha (juce::jmin (1.f, 0.55f * opSpec)));
        g.strokePath (spLinePost, juce::PathStrokeType (1.2f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // curva de escucha del sidechain libre: filtro paso banda que se ve y se arrastra (horizontal = frecuencia, vertical = Q, rueda = Q)
    for (const auto& sbar : scBars())
    {
        const auto& strip = sbar.strip;
        const double f0 = (double) proc.apvts.getRawParameterValue (sbar.f)->load();
        const double q  = juce::jmax (0.05, (double) proc.apvts.getRawParameterValue (sbar.q)->load());
        double f1, f2; scEdges (f0, q, f1, f2);
        const auto col = sbar.sp ? spShadowColour (selected) : dynShadowColour (selected);
        const float xa = freqToX ((float) f1), xb = freqToX ((float) f2), yc = strip.getCentreY();
        { juce::Graphics::ScopedSaveState ss (g); g.reduceClipRegion (disp.toNearestInt());
          g.setColour (col.withAlpha (0.25f)); g.drawLine (xa, yc, xb, yc, 7.f * s);
          g.setColour (col.withAlpha (0.95f)); g.drawLine (xa, yc, xb, yc, 3.f * s); }
        for (float xe : { xa, xb })
        {
            g.setColour (juce::Colours::black.withAlpha (0.65f)); g.fillEllipse (xe - 6.f * s, yc - 6.f * s, 12.f * s, 12.f * s);
            g.setColour (col); g.drawEllipse (xe - 6.f * s, yc - 6.f * s, 12.f * s, 12.f * s, 1.8f * s);
        }
    }

    // CAPA DE CURVAS EN CACHE: las curvas de las bandas, sombras y la curva total solo se vuelven a dibujar cuando cambian (parametros, seleccion, escala...);
    // mientras solo se mueve el espectro se reutiliza esta imagen (asi el equipo necesita mucha menos CPU y la interfaz va fluida)
    const auto dispI = disp.toNearestInt();
    // banda que se esta arrastrando (rango dinamico o rango SP): su dibujo va aparte, cada fotograma, y NO obliga a rehacer la capa de las demas
    const int liveBand = dragRangeBand >= 0 ? dragRangeBand : dragSpBand;
    size_t othersHash = 1469598103u;   // firma de todo lo que dibuja la capa (sin la banda que se arrastra): ya no depende de curveVer, que sube cada fotograma mientras el SP trabaja
    {
        auto mix = [&] (size_t v) { othersHash ^= v + 0x9e3779b97f4a7c15ull + (othersHash << 6) + (othersHash >> 2); };
        for (int b = 0; b < kNumBands; ++b)
        {
            if (b == liveBand) continue;
            mix (bandVer[(size_t) b]); mix (isBandUsed (b) ? 1u : 0u); mix (isBandOn (b) ? 1u : 0u); mix (isDynActive (b) ? 1u : 0u); mix (magOn[(size_t) b] ? 1u : 0u);
            const auto sb = proc.readSpBand (b);
            mix (sb.active ? 1u : 0u); mix (std::hash<double>() (sb.depthDb)); mix (std::hash<double>() (sb.freq)); mix (std::hash<double>() (sb.q));
            mix (std::hash<double>() (sb.lo)); mix (std::hash<double>() (sb.hi)); mix ((size_t) sb.shape); mix (sb.expand ? 1u : 0u);
        }
        mix ((size_t) cacheSteps); mix (std::hash<double>() (cacheFs)); mix (std::hash<double>() (cacheFMin)); mix (std::hash<double>() (cacheFMax)); mix (std::hash<float>() (cacheW));
    }
    const bool layerStale = curveLayer.isNull() || curveLayer.getWidth() != dispI.getWidth() || curveLayer.getHeight() != dispI.getHeight()
                            || layerLive != liveBand || layerOthers != othersHash
                            || layerRange != dbRange() || layerSel != selected || layerMulti != multiSel || layerDrag != dragSpBand
                            || layerScale != scale || layerCol != colVer || layerX != dispI.getX() || layerY != dispI.getY();
    auto drawCurves = [&] (juce::Graphics& g, int mode)   // modo 0: capa en cache (todas las bandas menos la que se arrastra); modo 1: la banda que se arrastra + curva total, cada fotograma
    
    {
// curva total EN VIVO + curva "fantasma" con la dinámica en reposo (evaluadas a la frecuencia de muestreo real del filtrado)
juce::Path curve, ghost;
bool anyDyn = false;
for (int b = 0; b < kNumBands; ++b) anyDyn = anyDyn || isDynActive (b);

const int steps = cacheSteps;
const bool haveCache = steps >= 2 && (int) totalDb.size() == steps + 1;
if (haveCache && mode == 1)
{   // curva total: solo se rehace (y se convierte en contorno) cuando cambian sus puntos; el trazo grueso de brillo era lo mas caro de cada repintado
    size_t hk = 1469598103u;
    auto mixk = [&] (size_t v) { hk ^= v + 0x9e3779b97f4a7c15ull + (hk << 6) + (hk >> 2); };
    for (int i = 0; i <= steps; ++i) { mixk (std::hash<float>() (totalDb[(size_t) i])); mixk (std::hash<float>() (totalGhostDb[(size_t) i])); }
    mixk ((size_t) steps); mixk (std::hash<float>() (dbRange())); mixk (std::hash<double>() (scale)); mixk ((size_t) dispI.getX()); mixk ((size_t) dispI.getY()); mixk ((size_t) dispI.getWidth()); mixk ((size_t) dispI.getHeight());
    if (! totValid || hk != totKey)
    {
        totKey = hk; totValid = true;
        float lyC = 0.f, lyG = 0.f; int liC = 0, liG = 0;
        for (int i = 0; i <= steps; ++i)
        {   // reduccion de vertices: en los tramos casi planos no hace falta un punto por pixel
            const float x = disp.getX() + disp.getWidth() * (float) i / (float) steps;
            const float y  = dbToY (totalDb[(size_t) i]);
            const float yG = dbToY (totalGhostDb[(size_t) i]);
            if (i == 0) { curve.startNewSubPath (x, y); ghost.startNewSubPath (x, yG); lyC = y; lyG = yG; continue; }
            if (i == steps || std::abs (y - lyC) >= 0.35f || i - liC >= 12)  { curve.lineTo (x, y);  lyC = y;  liC = i; }
            if (i == steps || std::abs (yG - lyG) >= 0.35f || i - liG >= 12) { ghost.lineTo (x, yG); lyG = yG; liG = i; }
        }
        totGlow.clear(); totLine.clear(); totGhost.clear();
        juce::PathStrokeType (7.f * s, juce::PathStrokeType::beveled, juce::PathStrokeType::butt).createStrokedPath (totGlow, curve);   // brillo suave: esquinas simples (mucho mas barato)
        juce::PathStrokeType (2.2f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (totLine, curve);
        juce::PathStrokeType (1.2f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (totGhost, ghost);
    }
}
// relleno translúcido de cada banda (su propia curva contra la línea de 0 dB), con el color de la banda
{
    juce::Graphics::ScopedSaveState ss (g);
    g.reduceClipRegion (disp.toNearestInt());
    const float y0 = dbToY (0.f);
    for (int b = 0; b < kNumBands; ++b)
    {
        if (mode == 0 ? b == liveBand : b != liveBand) continue;
        if (! haveCache || ! magOn[(size_t) b] || ! isBandOn (b)) continue;
        const bool hot = b == selected || (multiSel & (1u << b)) != 0;
        auto& pc = pcFill[(size_t) b];
        const size_t key = gfxKey (b, steps, dispI, hot ? 2 : 1, nullptr);
        if (! pc.valid || pc.key != key)
        {   // la geometria de la banda solo se rehace si algo de ella cambio; el trazo se convierte en contorno una vez
            pc.key = key; pc.valid = true; pc.empty = true; pc.a.clear(); pc.b.clear();
            std::vector<float>& xs = gfxXs; std::vector<float>& ys = gfxYs; xs.clear(); ys.clear(); float dev = 0.f;
            for (int i = 0; i <= steps; ++i)
            {
                const float x = disp.getX() + disp.getWidth() * (float) i / (float) steps;
                const float y = dbToY (magView[(size_t) b][(size_t) i]);
                xs.push_back (x); ys.push_back (y); dev = juce::jmax (dev, std::abs (y - y0));
            }
            if (dev >= 0.6f)
            {
                juce::Path fill, edge;
                fill.startNewSubPath (xs[0], y0);
                // el borde solo se traza donde la curva se separa de 0 dB: asi no queda una linea de color cruzando todo el espectro
                bool pen = false;
                for (size_t i = 0; i < xs.size(); ++i)
                {
                    fill.lineTo (xs[i], ys[i]);
                    const bool off = std::abs (ys[i] - y0) > 2.0f * (float) scale || (i > 0 && std::abs (ys[i - 1] - y0) > 2.0f * (float) scale);   // la raya del borde solo donde la curva se separa de verdad del 0 (las colas largas de BOOBTEC High no dibujan una linea suelta)
                    if (! off) { pen = false; continue; }
                    if (! pen) { edge.startNewSubPath (xs[i > 0 ? i - 1 : i], ys[i > 0 ? i - 1 : i]); pen = true; }
                    edge.lineTo (xs[i], ys[i]);
                }
                fill.lineTo (xs.back(), y0); fill.closeSubPath();
                pc.a = fill;
                juce::PathStrokeType ((hot ? 1.4f : 1.f) * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (pc.b, edge);
                pc.empty = false;
            }
        }
        if (pc.empty) continue;
        const auto col = bandColour (b);
        g.setColour (col.withAlpha (juce::jmin (1.f, (hot ? 0.26f : 0.13f) * opFill)));
        g.fillPath (pc.a);
        g.setColour (col.withAlpha (hot ? 0.80f : 0.40f));
        g.fillPath (pc.b);
    }
}
// sombra de color de cada banda dinámica: el hueco entre su curva en reposo y su curva con la dinámica a fondo (muy transparente)
for (int b = 0; b < kNumBands; ++b)
{
    if (mode == 0 ? b == liveBand : b != liveBand) continue;
    if (! haveCache || ! magOn[(size_t) b] || ! isDynActive (b)) continue;
    auto& pc = pcDyn[(size_t) b];
    const size_t key = gfxKey (b, steps, dispI, 1, nullptr);
    if (! pc.valid || pc.key != key)
    {
        pc.key = key; pc.valid = true; pc.empty = false; pc.a.clear(); pc.b.clear();
        std::vector<float>& xs = gfxXs; std::vector<float>& ys0 = gfxYs; std::vector<float>& ys1 = gfxYs2; xs.clear(); ys0.clear(); ys1.clear();
        for (int i = 0; i <= steps; ++i)
        {
            const float x = disp.getX() + disp.getWidth() * (float) i / (float) steps;
            xs.push_back (x);
            ys0.push_back (dbToY (magGhost[(size_t) b][(size_t) i]));
            ys1.push_back (dbToY (magFull[(size_t) b][(size_t) i]));
        }
        juce::Path sh, edge;
        for (size_t i = 0; i < xs.size(); ++i) { if (i == 0) { sh.startNewSubPath (xs[i], ys0[i]); edge.startNewSubPath (xs[i], ys1[i]); } else if (i + 1 < xs.size() && std::abs (ys0[i] - ys0[i - 1]) < 0.15f && std::abs (ys1[i] - ys1[i - 1]) < 0.15f && (i % 8) != 0) continue; else { sh.lineTo (xs[i], ys0[i]); edge.lineTo (xs[i], ys1[i]); } }
        for (size_t i = xs.size(); i-- > 0;) sh.lineTo (xs[i], ys1[i]);
        sh.closeSubPath();
        pc.a = sh;
        juce::PathStrokeType (1.f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (pc.b, edge);
    }
    const auto col = dynShadowColour (b);
    g.setColour (col.withAlpha (juce::jmin (1.f, (b == selected ? 0.30f : 0.20f) * opShadow)));
    g.fillPath (pc.a);
    g.setColour (col.withAlpha (0.55f));
    g.fillPath (pc.b);
}
// sombra azul propia del SP: hasta donde puede bajar la zona de la banda (profundidad x peso de la zona), debajo de su curva estatica
for (int b = 0; b < kNumBands; ++b)
{
    if (mode == 0 ? b == liveBand : b != liveBand) continue;
    const auto sb = proc.readSpBand (b);
    if (! sb.active || ! haveCache || ! magOn[(size_t) b]) continue;
    const double gSp = spGain (b);
    auto& pc = pcSp[(size_t) b];
    const size_t key = gfxKey (b, steps, dispI, 1, &sb);
    const auto spc = spShadowColour (b);
    if (! pc.valid || pc.key != key)
    {
        pc.key = key; pc.valid = true; pc.empty = false; pc.a.clear(); pc.b.clear();
        std::vector<float>& xs = gfxXs; std::vector<float>& y0s = gfxYs; std::vector<float>& y1s = gfxYs2; xs.clear(); y0s.clear(); y1s.clear();
        for (int i = 0; i <= steps; ++i)
        {
            const float x = disp.getX() + disp.getWidth() * (float) i / (float) steps;
            const double f = stepFreq[(size_t) i];
            const double base = magGhost[(size_t) b][(size_t) i];
            xs.push_back (x); y0s.push_back (dbToY ((float) base));
            y1s.push_back (dbToY ((float) (base + sb.depthDb * spWeightAt (b, i, sb, f, gSp))));
        }
        juce::Path sh, edge;
        bool inEdge = false;   // el borde azul solo se dibuja donde la sombra se separa de la curva de la banda (fuera de la Q no hay linea)
        const float minGap = 1.6f * s;
        for (size_t i = 0; i < xs.size(); ++i)
        {
            if (i == 0) sh.startNewSubPath (xs[i], y0s[i]); else sh.lineTo (xs[i], y0s[i]);
            if (std::abs (y1s[i] - y0s[i]) > minGap)
            {
                if (! inEdge) { edge.startNewSubPath (xs[i], y1s[i]); inEdge = true; } else edge.lineTo (xs[i], y1s[i]);
            }
            else inEdge = false;
        }
        for (size_t i = xs.size(); i-- > 0;) sh.lineTo (xs[i], y1s[i]);
        sh.closeSubPath();
        pc.a = sh;
        juce::PathStrokeType (1.f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (pc.b, edge);
    }
    g.setColour (spc.withAlpha (juce::jmin (1.f, (b == selected ? 0.30f : 0.20f) * opShadow)));
    g.fillPath (pc.a);
    g.setColour (spc.withAlpha (0.55f));
    g.fillPath (pc.b);
    {   // asa del borde (se agarra y se arrastra): aro en la frecuencia de la banda
        const float xh = freqToX ((float) sb.freq);
        const int ih = juce::jlimit (0, steps, juce::roundToInt ((xh - disp.getX()) / disp.getWidth() * (float) steps));
        const double wh = spWeightAt (b, ih, sb, sb.freq, gSp);
        const float yh = dbToY ((float) (magGhost[(size_t) b][(size_t) ih] + sb.depthDb * wh));
        g.setColour (spc.withAlpha (b == selected ? 0.95f : 0.55f));
        g.drawEllipse (xh - 5.f * s, yh - 5.f * s, 10.f * s, 10.f * s, 1.4f * s);
        if (dragSpBand == b)
        {
            g.setFont (juce::Font (juce::FontOptions (12.f * s, juce::Font::bold)));
            g.setColour (juce::Colours::white);
            g.drawText (juce::String (sb.depthDb > 0.0 ? "+" : "") + juce::String (sb.depthDb, 1) + " dB", (int) (xh + 10.f * s), (int) (yh - 8.f * s), (int) (90.f * s), (int) (16.f * s), juce::Justification::centredLeft);
        }
    }
}
if (mode == 1 && anyDyn)
{
    g.setColour (juce::Colours::white.withAlpha (0.35f));
    g.fillPath (totGhost);
}
if (mode == 1)
{
    g.setColour (kPink.withAlpha (0.25f));
    g.fillPath (totGlow);
    g.setColour (kPink2);
    g.fillPath (totLine);
}

    };
    // con Dynamic o SP activos las curvas cambian en CADA fotograma: rehacer y copiar una imagen de varios MB costaba ~10 veces mas que dibujar las bandas (ya en cache) directamente
    bool curvesAnimated = proc.spRunning();
    for (int b = 0; b < kNumBands && ! curvesAnimated; ++b) curvesAnimated = isDynActive (b) && isBandUsed (b);
    if (curvesAnimated)
    {
        if (! curveLayer.isNull()) curveLayer = juce::Image();   // al parar la animacion, la capa se rehace entera
        juce::Graphics::ScopedSaveState ssDir (g);
        g.reduceClipRegion (dispI);
        drawCurves (g, 0);
    }
    else
    {
        if (layerStale)
        {
            layerVer = curveVer; layerLive = liveBand; layerOthers = othersHash; layerRange = dbRange(); layerSel = selected; layerMulti = multiSel; layerDrag = dragSpBand; layerScale = scale; layerCol = colVer; layerX = dispI.getX(); layerY = dispI.getY();
            if (curveLayer.isNull() || curveLayer.getWidth() != juce::jmax (1, dispI.getWidth()) || curveLayer.getHeight() != juce::jmax (1, dispI.getHeight()))
                curveLayer = juce::Image (juce::Image::ARGB, juce::jmax (1, dispI.getWidth()), juce::jmax (1, dispI.getHeight()), true);   // solo se reserva memoria si cambia el tamaño
            else
                curveLayer.clear (curveLayer.getBounds());   // se reutiliza la misma imagen: con Dynamic o SP la capa se rehace cada fotograma y reservar ~10 MB 60 veces por segundo era caro
            juce::Graphics lg (curveLayer);
            lg.setOrigin (-dispI.getX(), -dispI.getY());
            drawCurves (lg, 0);
        }
        g.drawImageAt (curveLayer, dispI.getX(), dispI.getY());
    }
    {   // la banda que se arrastra y la curva total se dibujan cada fotograma (son baratas); el resto sale de la imagen
        juce::Graphics::ScopedSaveState ssLive (g);
        g.reduceClipRegion (dispI);
        drawCurves (g, 1);
    }

    // circulito de creacion: aparece sobre la curva al pasar el ratón; ahí se crea la banda con un clic (fuera de la curva, arrastrar dibuja el recuadro de selección)
    if (hoverOn && dragBand < 0 && dragRangeBand < 0 && ! marqueeActive)
    {
        g.setColour (kPink2.withAlpha (0.18f));
        g.fillEllipse (hoverPt.x - 11.f * s, hoverPt.y - 11.f * s, 22.f * s, 22.f * s);
        g.setColour (kPink2.withAlpha (0.95f));
        g.drawEllipse (hoverPt.x - 7.f * s, hoverPt.y - 7.f * s, 14.f * s, 14.f * s, 1.6f * s);
    }

    // marcadores de dinámica: del nodo estático a la ganancia que tiene ahora mismo la banda
    for (int b = 0; b < kNumBands; ++b)
    {
        if (! isDynActive (b)) continue;
        const auto st = proc.readBandSettings (b);
        if (isBoobtec (st.type)) continue;
        const float amount = proc.dynAmount[(size_t) b].load();
        const float rangeDyn = rawp (b, "range")->load();
        const auto node = nodePosition (b);
        const float y1 = dbToY (st.gain + rangeDyn * amount);
        g.setColour (kPink2.withAlpha (0.85f));
        g.fillEllipse (node.x - 3.5f * s, y1 - 3.5f * s, 7.f * s, 7.f * s);   // solo el punto de la ganancia actual (sin la linea recta hasta el nodo)
        // asa de la curva de rango (la sombra): se arrastra arriba/abajo; encima de la ganancia = upward, debajo = downward
        const float yT = dbToY (st.gain + rangeDyn);
        g.setColour (kPink2.withAlpha (b == selected ? 0.95f : 0.55f));
        g.drawEllipse (node.x - 5.f * s, yT - 5.f * s, 10.f * s, 10.f * s, 1.4f * s);
        if (dragRangeBand == b)
        {
            g.setFont (juce::Font (juce::FontOptions (12.f * s, juce::Font::bold)));
            g.setColour (juce::Colours::white);
            g.drawText (juce::String (rangeDyn > 0.f ? "+" : "") + juce::String (rangeDyn, 1) + " dB", (int) (node.x + 10.f * s), (int) (yT - 8.f * s), (int) (90.f * s), (int) (16.f * s), juce::Justification::centredLeft);
        }
    }

    // nodos: solo las bandas creadas (las apagadas se ven huecas y tenues; doble clic las enciende)
    for (int b = 0; b < kNumBands; ++b)
    {
        if (! isBandUsed (b)) continue;
        const bool on = isBandOn (b);
        const auto p = nodePosition (b);
        const float r = (b == selected ? 8.f : 6.f) * s;
        g.setColour ((b == selected && on) ? kPink : juce::Colours::black.withAlpha (on ? 0.7f : 0.35f));
        g.fillEllipse (p.x - r, p.y - r, 2 * r, 2 * r);
        g.setColour (kPink2.withAlpha (on ? 1.f : 0.45f));
        g.drawEllipse (p.x - r, p.y - r, 2 * r, 2 * r, 1.5f);
        if (multiSel & (1u << b)) { g.setColour (juce::Colours::white.withAlpha (0.9f)); g.drawEllipse (p.x - r - 3.f * s, p.y - r - 3.f * s, 2 * r + 6.f * s, 2 * r + 6.f * s, 1.5f); }
        g.setColour (juce::Colours::white.withAlpha (on ? 1.f : 0.5f));
        g.setFont (10.f * s);
        g.drawText (juce::String (b + 1), (int) (p.x - r), (int) (p.y - r), (int) (2 * r), (int) (2 * r), juce::Justification::centred);
    }

    // recuadro de selección
    if (marqueeActive && marqueeMoved)
    {
        const auto r = juce::Rectangle<float> (marqueeStart, marqueeNow);
        g.setColour (juce::Colours::white.withAlpha (0.10f)); g.fillRect (r);
        g.setColour (juce::Colours::white.withAlpha (0.75f)); g.drawRect (r, 1.f);
    }

    // panel de la banda seleccionada (flotante abajo en la grafica): fondo con la opacidad de Ajustes (por defecto bastante transparente)
    if (! barRect.isEmpty())
    {
        const auto pr = barRect.toFloat();
        g.setColour (juce::Colour (0xff0a0207).withAlpha (opPanel));
        const float ps = (float) panelScale;
        g.fillRoundedRectangle (pr, 14.f * ps);
        g.setColour (kPink.withAlpha (juce::jmin (1.f, 0.35f + opPanel)));
        g.drawRoundedRectangle (pr, 14.f * ps, 1.1f);
        g.setColour (kPink.withAlpha (0.30f));
        if (! drawerL.isEmpty()) g.drawVerticalLine (drawerL.getRight(), (float) drawerL.getY(), (float) drawerL.getBottom());
        if (! drawerR.isEmpty()) g.drawVerticalLine (drawerR.getX(), (float) drawerR.getY(), (float) drawerR.getBottom());
        g.setFont (juce::Font (juce::FontOptions (10.f * ps, juce::Font::bold)));
        for (const auto& kc : knobCaps)
        {
            const auto& sl = knobs[(size_t) kc.first].s;
            const bool hot = sl.isMouseOverOrDragging() && editKnob != kc.first;
            const auto txt = hot ? const_cast<LimitedSlider&> (sl).getTextFromValue (sl.getValue()) : knobs[(size_t) kc.first].l.getText().toUpperCase();
            g.setColour (juce::Colours::black.withAlpha (0.8f));
            g.drawFittedText (txt, kc.second.translated (1, 1), juce::Justification::centred, 1, 0.7f);
            g.setColour (hot ? juce::Colours::white : juce::Colour (0xffffd0e8).withAlpha (0.85f));
            g.drawFittedText (txt, kc.second, juce::Justification::centred, 1, 0.7f);
        }
    }

    // mini ventana junto al nodo: frecuencia, ganancia y Q de la banda al pasar el raton o arrastrarla; se queda un momento
    // para poder pinchar en un valor y escribirlo
    {
        const int pb = popupBand();
        juce::Rectangle<float> box; juce::String tx[3]; int ko[3]; int nl = 0;
        if (pb >= 0 && dragRangeBand < 0 && ! marqueeActive && nodePopup (pb, box, tx, ko, nl))
        {
            const float lh = 14.f * s;
            g.setColour (juce::Colour (0xff0a0207).withAlpha (opNode)); g.fillRoundedRectangle (box, 6.f * s);
            g.setColour (bandColour (pb).withAlpha (0.35f + 0.55f * opNode)); g.drawRoundedRectangle (box, 6.f * s, 1.f);
            g.setFont (juce::Font (juce::FontOptions (10.5f * s, juce::Font::bold)));
            g.setColour (juce::Colours::white);
            for (int i = 0; i < nl; ++i)
            {
                if (editKnob == ko[i] && valueEd.isVisible() && pb == selected) continue;   // la linea que se esta escribiendo la tapa el editor
                g.drawText (tx[i], box.withTrimmedTop (4.f * s + i * lh).withHeight (lh), juce::Justification::centred);
            }
        }
    }

    // logo TIT Q en la esquina inferior derecha. La Q se dibuja a mano (anillo + cola) para que no se lea como una O.
    {
        const float fh = 30.f * s;
        const juce::Font font (juce::FontOptions (fh, juce::Font::bold));
        juce::GlyphArrangement ga;
        ga.addLineOfText (font, "TIT", 0.f, 0.f);
        const float tw = ga.getBoundingBox (0, -1, true).getWidth();

        const float capH = fh * 0.72f;              // altura de las mayúsculas
        const float th = fh * 0.13f;                // grosor del trazo
        const float qW = capH * 0.92f, gap = 5.f * s;
        const float baseline = 596.f * s;           // más arriba que antes
        const float qR = 1056.f * s;                // mismo borde derecho que antes (la cola llega hasta ~1062)
        const float qL = qR - qW;
        const float top = baseline - capH;

        g.setColour (kPink);
        g.setFont (font);
        g.drawSingleLineText ("TIT", (int) (qL - gap - tw), (int) baseline);
        g.drawEllipse (qL + th * 0.5f, top + th * 0.5f, qW - th, capH - th, th);                       // anillo de la Q
        g.drawLine (qL + qW * 0.52f, top + capH * 0.66f, qR + 5.f * s, baseline + capH * 0.20f, th);   // cola de la Q
    }
}

void TitQEditor::resized()
{
    scale = getWidth() / 1100.0;
    panelScale = juce::jmin (1.0, scale * 1.25);   // tamaño fijo del panel de parametros: al agrandar la ventana crece la grafica, no los mandos
    auto S = [this] (int v) { return juce::roundToInt ((double) v * scale); };

    osBox.setBounds (S (40), S (12), S (96), S (26));
    outLabel.setBounds (S (146), S (12), S (36), S (26));
    outSlider.setBounds (S (182), S (12), S (170), S (26));
    phaseBox.setBounds (S (362), S (12), S (112), S (26));
    lpqBox.setBounds (S (478), S (12), S (84), S (26));
    settingsBtn.setBounds (S (572), S (12), S (84), S (26));
    {   // deshacer / rehacer / A-B / autogain, alineados a la derecha en la parte alta de la gráfica
        const auto d = displayArea(); const int y = (int) d.getY() + S (10), h = S (22); int x = (int) d.getRight() - S (10);
        auto place = [&] (juce::Component& c, int w) { x -= S (w); c.setBounds (x, y, S (w), h); x -= S (4); };
        place (agBtn, 84); place (abCopyBtn, 38); place (abBtn, 28); place (redoBtn, 44); place (undoBtn, 44);
    }
    {   // Width y Look: abajo a la izquierda, fuera del espectrometro
        const auto d = displayArea(); const int x0 = (int) d.getX() + S (4), y = (int) d.getBottom() + S (6), h = S (22);
        widthLbl.setBounds (x0, y, S (46), h);            widthSlider.setBounds (x0 + S (48), y, S (170), h);
        laLbl.setBounds (x0 + S (236), y, S (46), h);     laSlider.setBounds (x0 + S (284), y, S (170), h);
    }
    { const auto d = displayArea(); meterBtn.setBounds ((int) d.getRight() + S (4), (int) d.getCentreY() - S (9), S (22), S (18)); }
    { const auto d = displayArea(); specModeBtn.setBounds ((int) d.getX() + S (10), (int) d.getY() + S (10), S (48), S (22)); }
    eqPresetBox.setBounds (S (664), S (12), S (136), S (26));
    eqSaveBtn.setBounds   (S (804), S (12), S (58),  S (26));
    eqDelBtn.setBounds    (S (866), S (12), S (66),  S (26));
    eqMenuBtn.setBounds   (S (936), S (12), S (36),  S (26));
    dbBox.setBounds (S (980), S (12), S (100), S (26));   // selector de escala de dB: esquina superior derecha

    for (int i = 0; i < kNumKnobs; ++i) knobs[(size_t) i].l.setFont (juce::Font (juce::FontOptions (13.f * (float) scale)));
    layoutPanel();
}
