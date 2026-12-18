#pragma once
#include <functional>
#include <unordered_map>
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

// Caja compacta de las secciones Dynamic / SP: sin flecha, texto centrado y corto. Con 2 opciones, un clic alterna entre ellas (no abre lista)
// Numerito de ganancia del Solo (dB): rueda del raton o escribir; de -30 a +30 dB
class SoloGainLabel : public juce::Label, private juce::Timer
{
public:
    std::function<void (double)> onWheelDb;     // paso en dB por cada muesca de la rueda
    std::function<void()> onReset;              // doble clic: vuelve a 0 dB
    void mouseUp (const juce::MouseEvent& e) override
    {   // un clic: se abre para escribir (con una pequena espera por si es el primer clic de un doble clic)
        if (e.mouseWasClicked() && e.getNumberOfClicks() == 1 && ! isBeingEdited() && contains (e.getPosition())) startTimer (260);
    }
    void mouseDoubleClick (const juce::MouseEvent&) override { stopTimer(); if (onReset) onReset(); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        const double d = (double) (w.deltaY != 0.f ? w.deltaY : 0.f);
        if (onWheelDb && d != 0.0) onWheelDb ((d > 0 ? 1.0 : -1.0) * (w.isSmooth ? juce::jmax (0.1, std::abs (d) * 3.0) : 1.0));
    }
    void timerCallback() override { stopTimer(); showEditor(); }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (juce::Colour (0xff10040b)); g.fillRoundedRectangle (r, 4.f);
        g.setColour (juce::Colour (0xffff3fb0).withAlpha (isMouseOver() ? 0.95f : 0.6f)); g.drawRoundedRectangle (r, 4.f, 1.f);
        if (! isBeingEdited())
        {
            g.setColour (juce::Colours::white); g.setFont (juce::Font (juce::FontOptions (r.getHeight() * 0.6f, juce::Font::bold)));
            g.drawFittedText (getText(), getLocalBounds().reduced (2, 0), juce::Justification::centred, 1, 0.7f);
        }
    }
};

class CompactBox : public juce::ComboBox
{
public:
    bool cycle = false;
    std::function<juce::String()> shortText;   // texto corto que se muestra en la caja (la lista conserva los nombres completos)
    void paintOverChildren (juce::Graphics& g) override
    {   // tapa lo que dibuja el ComboBox (texto y flecha) y pinta solo el texto corto centrado
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        const auto pink = juce::Colour (0xffff3fb0);
        g.setColour (juce::Colour (0xff10040b)); g.fillRoundedRectangle (r, 4.f);
        g.setColour (pink.withAlpha (isMouseOver() ? 0.95f : 0.6f)); g.drawRoundedRectangle (r, 4.f, 1.f);
        g.setColour (juce::Colours::white); g.setFont (juce::Font (juce::FontOptions (r.getHeight() * 0.52f, juce::Font::bold)));
        g.drawFittedText (shortText ? shortText() : getText(), getLocalBounds().reduced (2, 0), juce::Justification::centred, 1, 0.8f);
    }
    void showPopup() override
    {
        if (cycle && getNumItems() == 2) { setSelectedId (getSelectedId() == 1 ? 2 : 1, juce::sendNotificationSync); repaint(); }
        else juce::ComboBox::showPopup();
    }
};

class TitQEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit TitQEditor (TitQProcessor&);
    ~TitQEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void setEmbedded (bool e) { embedded = e; cacheRangeDb = -1.f; repaint(); }   // dentro de TIT STRIPPER: el fondo lo pinta la ventana del strip
    bool embedded = false;
    bool keyPressed (const juce::KeyPress&) override;
    void emptyClick (juce::Point<float> pos);   // clic sin arrastre en una zona vacía: crea una banda (o la zona de 2 clics)
    void deleteSelection();
    void copyBands();                           // copia las bandas seleccionadas al portapapeles (texto), para pegarlas en otra instancia
    void pasteBands();                          // pega las bandas del portapapeles en las primeras bandas libres                     // borra las bandas seleccionadas con el recuadro (o la banda activa)
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

    struct TitLaf : juce::LookAndFeel_V4
    {
        TitLaf();
        juce::Colour meterCol { juce::Colours::white };   // color de la linea de nivel que rodea el mando THR (Settings)
        void drawLabel (juce::Graphics&, juce::Label&) override;
        void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
        void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override;
        juce::Font getTextButtonFont (juce::TextButton& b, int buttonHeight) override
        {   // la caja de tipo de curva usa letra muy pequeña
            if (b.getProperties().getWithDefault ("tiny", false)) return juce::Font (juce::FontOptions ((float) buttonHeight * 0.46f));
            return juce::LookAndFeel_V4::getTextButtonFont (b, buttonHeight);
        }
    };

    // Slider cuyo recorrido (de tope a tope) puede acotarse a [lo, hi]: el mando llega al tope justo en esos valores
    struct LimitedSlider : juce::Slider
    {
        double lo = -1.0, hi = -1.0;    // hi <= lo: sin acotar
        std::function<void()> onDblClick;   // doble clic: el editor abre la caja para escribir el valor
        void mouseDoubleClick (const juce::MouseEvent& e) override { if (onDblClick) onDblClick(); else juce::Slider::mouseDoubleClick (e); }
        bool limited() const noexcept { return hi > lo; }
        double valueToProportionOfLength (double v) override
        {
            if (! limited()) return juce::Slider::valueToProportionOfLength (v);
            const double pl = juce::Slider::valueToProportionOfLength (lo), ph = juce::Slider::valueToProportionOfLength (hi);
            return juce::jlimit (0.0, 1.0, (juce::Slider::valueToProportionOfLength (juce::jlimit (lo, hi, v)) - pl) / (ph - pl));
        }
        double proportionOfLengthToValue (double p) override
        {
            if (! limited()) return juce::Slider::proportionOfLengthToValue (p);
            const double pl = juce::Slider::valueToProportionOfLength (lo), ph = juce::Slider::valueToProportionOfLength (hi);
            return juce::jlimit (lo, hi, juce::Slider::proportionOfLengthToValue (pl + juce::jlimit (0.0, 1.0, p) * (ph - pl)));
        }
    };

    // flecha de desplegar (abajo = cerrado, arriba = abierto), dibujada a mano para no depender de la tipografia
    struct ArrowToggle : juce::Button
    {
        ArrowToggle() : juce::Button ("expand") { setClickingTogglesState (true); }
        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            const auto b = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (juce::Colour (0xff10040b).withAlpha (over ? 0.55f : 0.35f)); g.fillRoundedRectangle (b, 4.f);
            g.setColour (juce::Colour (0xffff2e9a).withAlpha (0.75f));               g.drawRoundedRectangle (b, 4.f, 1.f);
            const auto c = b.getCentre(); const float r = juce::jmin (b.getWidth(), b.getHeight()) * 0.2f;
            juce::Path p;
            if (getToggleState()) p.addTriangle (c.x - r, c.y + r * 0.6f, c.x + r, c.y + r * 0.6f, c.x, c.y - r * 0.8f);
            else                  p.addTriangle (c.x - r, c.y - r * 0.6f, c.x + r, c.y - r * 0.6f, c.x, c.y + r * 0.8f);
            g.setColour (juce::Colour (0xffff7ac0)); g.fillPath (p);
        }
    };

    struct Knob
    {
        LimitedSlider s;
        juce::Label l;
        std::unique_ptr<SliderAtt> att;
    };

    int  boobStepped = 0;     // 0 = no; 1 = BOOBTEC Low (4 pasos); 2 = BOOBTEC High (7 pasos)              // el mando de frecuencia esta en modo BOOBTEC (4 pasos 20/30/60/100)
    void setBoobtecFreqKnob (int mode);
    void showValueEditor (int k, juce::Rectangle<int> over = {});
    juce::String shortCaption (int i) const;
    void edgeGrow (bool atEdge);          // la escala de dB sube un paso solo si se mantiene el arrastre en el borde un rato (como la referencia, sin disparar)
    juce::uint32 edgeSince = 0, shrinkSince = 0; int growMs = 600, animMs = 400; bool shrinkOn = true; double baseScale = 12.0;   // baseScale: escala elegida a mano / de arranque (la escala no baja de ahi)
    void edgeShrink();
    void showScale();
    std::vector<std::pair<int, juce::Rectangle<int>>> knobCaps;   // mando -> zona de su rotulo (se dibuja a mano debajo del mando)
    juce::Label valueEd; int editKnob = -1;
    int holdBand = -1; juce::uint32 holdUntil = 0; int popupMs = 800;   // indicador del nodo que se queda un momento
    bool nodePopup (int pb, juce::Rectangle<float>& box, juce::String* txt, int* knobOf, int& n) const;
    int popupBand() const;
    float opPanel = 0.30f, opFill = 1.f, opShadow = 1.f, opNode = 0.45f, opSpec = 1.f;          // opacidades editables en Ajustes
    bool panelClosed = false;;
    juce::TextButton closeBtn { "x" };
    void timerCallback() override;
    void selectBand (int b);
    void updateEnabledStates();
    void openSettings();
    static juce::File eqPresetDir();
    void refreshEqPresets();
    void loadEqPreset (const juce::String& name);
    void askSaveEqPreset();
    void saveEqPreset (const juce::String& name);
    void askDeleteEqPreset();
    void showPresetMenu();
    std::unique_ptr<juce::XmlElement> makePresetXml() const;
    bool applyPresetXml (juce::XmlElement xml);

    // estado de las bandas
    bool isBandUsed (int band) const;      // la banda está creada
    bool isBandOn (int band) const;        // creada y encendida
    bool isDynActive (int band) const;
    bool isFreeScOn (int band) const;
    bool scFreeActive (juce::String& fId, juce::String& qId) const;   // sidechain libre de la dinamica o del SP de la banda activa (el de la dinamica manda)
    int  firstFreeBand() const;            // primera banda libre (creación secuencial 1..32)
    float dbRange() const;
    // colores de las sombras dinámicas por banda (ajustables en Settings, como en TIT MB)
    juce::Colour slotCol[titq::kNumBands];
    juce::Colour spColour { 0xffffffff }, dyColour { 0xffff3fb0 };   // colores fijos del SP (blanco) y de Dynamic; se cambian en Ajustes
    int spColMode = 0, dyColMode = 0;             // SP: 0 color fijo, 1 color de la banda; Dynamic: 0 color de la banda, 1 color fijo
    juce::Colour spShadowColour (int b) const;
    juce::Colour dynShadowColour (int b) const;
    struct ColRange { double lo = 0, hi = 0; juce::Colour c; bool valid = false; } colRanges[6];
    int colMode = 0;                              // 0 = por banda, 1 = por rango de frecuencia
    void reloadColours(); float slopeWheelAcc = 0.f; juce::Colour anaPostFill, anaPostLine, anaPreC, anaScC;
    juce::Colour bandColour (int b) const;
    double gScale = 12.0, gShown = 12.0;           // gScale = escala objetivo; gShown = la que se ve (se acerca suave, sin saltos)                        // escala de dB visible (±3..±30), como TIT MB
    void growScaleTo (double db);                // modo "crece sola": sube la escala al siguiente paso si hace falta

    // crear / borrar bandas
    void setParamGesture (const juce::String& id, float realValue);
    void resetBandParams (int band);
    int  createNewBandAt (juce::Point<float> pos);
    int  zoneAt (juce::Point<float> pos) const;
    int  createZoneBand (juce::Point<float> pos, int zone);
    juce::uint32 lastCreateMs = 0;
    juce::uint32 lastZoneClickMs = 0;
    juce::Point<float> lastZoneClickPos;
    int  createBand (float freq, float gainDb, const juce::String& typeName, float slope);
    void deleteBand (int band);

    // geometría de la gráfica
    juce::Rectangle<float> displayArea() const;
    static void scEdges (double f0, double q, double& f1, double& f2);
    void scApply (const juce::String& fId, const juce::String& qId, double f1, double f2);
    struct ScBar { juce::String f, q; juce::Rectangle<float> strip; bool sp; };
    std::vector<ScBar> scBars() const;        // barras de sidechain libre visibles (Dynamic abajo, SP encima): pueden verse las dos a la vez
    juce::Rectangle<float> scStrip (int idx = 0) const;   // barra inferior del sidechain libre
    float freqToX (float f) const;
    float xToFreq (float x) const;
    float dbToY (float db) const;
    float yToDb (float y) const;
    bool nodeIsDraggableInGain (int type) const;
    juce::Point<float> nodePosition (int band) const;
    int findNode (juce::Point<float> p) const;
    int findDynCurve (juce::Point<float> p, bool inside = false) const;          // banda dinamica cuya curva de rango (la "sombra") esta bajo el puntero, o -1
    void showRangeEditor (int b, bool sp = false);
    void applyRangeEditor();
    void closeRangeEditor();
    bool rangeEditSp = false;
    int rangeEditBand = -1;                            // doble clic en esa curva: escribir el rango en dB
    void setParam (const juce::String& id, float realValue);
    void toggleParam (const juce::String& id);
    void buildSpectrumPaths (const titspec::StereoSpectrum& sp,
                             juce::Path& line, juce::Path& fill) const;

    mutable std::unordered_map<uint64_t, std::atomic<float>*> rawCache;   // ajustes ya buscados (banda, nombre)
    std::atomic<float>* rawp (int b, const char* name) const;
    std::atomic<float>* rawg (const char* name) const;
    TitQProcessor& proc;
    TitLaf laf;
    juce::Image background;
    double scale = 1.0;
    double panelScale = 1.0;
    double shownL = 0.0, shownR = 0.0; int targetL = 0, targetR = 0; bool animPanel = true; float sectionAlpha = 1.f;   // animacion del ancho del panel   // escala fija del panel de la banda
    double viewFs = 44100.0;     // frecuencia de muestreo real del filtrado (con oversampling) para dibujar la curva

    // globales
    juce::ComboBox osBox, dbBox, phaseBox, lpqBox;
    juce::TextButton settingsBtn { "Settings" };
    juce::ComboBox eqPresetBox;
    juce::TextButton eqSaveBtn { "Save" }, eqDelBtn { "Delete" }, eqMenuBtn { "..." };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Slider outSlider;
    juce::Label outLabel;
    std::unique_ptr<ComboAtt> osAtt, dbAtt, phaseAtt, lpqAtt;
    std::unique_ptr<SliderAtt> outAtt;

    // banda seleccionada
    int selected = 0;
    std::array<juce::TextButton, titq::kNumBands> bandButtons;
    juce::ComboBox typeBox;
    CompactBox chBox, slopeBox;                                   // canal (ST/M/S/L/R) y pendiente (solo el numero) en cajas compactas
    CompactBox scSrcBox, dirBox, spDirBox, spSrcBox;
    juce::TextButton undoBtn { "Undo" }, redoBtn { "Redo" }, abBtn { "A" }, abCopyBtn { "A>B" };
    juce::ToggleButton agBtn { "Auto Gain" };
    std::unique_ptr<ButtonAtt> agAtt;
    SoloGainLabel soloGainLbl;          // ganancia del Solo en dB (-30..+30)
    void setSoloGainDb (double db);
    juce::ToggleButton onBtn { "On" }, soloBtn { "Solo" }, dynBtn { "Dynamic" }, spBtn { "SP" }, freeBtn { "Free" }, spFreeBtn { "Free" }, spTiltBtn { "Tilt" };
    juce::TextButton deleteBtn { "Delete" };
    juce::TextButton typeBtn, prevBtn { "<" }, nextBtn { ">" };   // barra de la banda: forma (menu de curvas), banda anterior/siguiente
    juce::TextButton autoThrBtn { "A" };                          // A del umbral de Dynamic
    std::unique_ptr<ButtonAtt> autoThrAtt;
    ArrowToggle expandBtn;                                        // despliega/pliega el cajon de dinamica y SP
    std::array<float, titq::kNumBands> boobFreqShown = [] { std::array<float, titq::kNumBands> a; a.fill (-1.f); return a; }();   // frecuencia mostrada de BOOBTEC: se desliza entre pasos
    bool spOpen = true, dyOpen = true;                            // secciones SP (izquierda) y Dynamic (derecha) abiertas o plegadas
    juce::TextButton spTab { "SP" }, dyTab { "Dy" };              // cuadraditos que abren/cierran cada seccion
    juce::Rectangle<int> drawerL, drawerR;
    juce::Rectangle<int> barRect, drawerRect;                     // barra de la banda (bajo la grafica) y cajon (bajo la ventana base)
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> barCaptions;
    double logicalH = 614.0;                                      // alto logico de la ventana (614 + cajon desplegado)
    void applyWindowHeight();
    double desiredLogicalHeight() const;
    bool lastDynOn = false, lastSpOn = false; int lastBandForDrawer = -1;
    int slopeListType = -999; float slopeShown = -1.f; std::vector<float> slopeVals;
    void syncSlopeBox (int type);
    void showBandContextMenu (int b);
    void buildTypeMenu (juce::PopupMenu& m, int cur, int idOffset);
    juce::TextButton bandBtn;              // "Banda: N": desplegable en 3 columnas (4 columnas de 8)
    void showBandMenu();
    bool panelOpen = true;
    juce::Rectangle<int> panelRect;        // zona que ocupa el panel (vacia si no se ve)
    void showTypeMenu();
    void layoutPanel();
    juce::Label scWarn;
    std::unique_ptr<ComboAtt> typeAtt, scSrcAtt, dirAtt, chAtt, spDirAtt, spSrcAtt;
    std::unique_ptr<ButtonAtt> onAtt, soloAtt, dynAtt, freeAtt, spAtt, spFreeAtt, spTiltAtt, autoRelAtt, spAutoThrAtt, spAutoRelAtt;
    juce::TextButton autoRelBtn { "A" }, spAutoThrBtn { "A" }, spAutoRelBtn { "A" };   // A pequena junto a cada umbral/release automatico

    // freq gain q slope boost atten | range thr ratio attack release knee scfreq scq
    enum { kFreq, kGain, kQ, kSlope, kBoost, kAtten, kRange, kThr, kRatio, kAttack, kRelease, kKnee, kScFreq, kScQ,
           kSpThr, kSpDepth, kSpRatio, kSpKnee, kSpAtt, kSpRel, kSpDens, kSpLo, kSpHi, kSpScFreq, kSpScQ, kNumKnobs };
    std::array<Knob, kNumKnobs> knobs;

    // curva
    std::array<titq::EqBand, titq::kNumBands> viewBands;   // curva en vivo (con la dinámica actuando)
    std::array<titq::EqBand, titq::kNumBands> fullBands;   // curva con la dinámica a fondo (rango completo): su hueco con la estática es la sombra de color
    std::array<titq::EqBand, titq::kNumBands> ghostBands;  // curva estática (dinámica en reposo)
    int lastTypeSeen = -1;
    int dragBand = -1;
    // selección con recuadro (arrastrar en una zona vacía) y selección múltiple (Mayús/Ctrl + clic en un nodo)
    int histTick = 0;
    int meterFps = 30;                  // velocidad del medidor del umbral (ajuste "spMeterFps")
    double uiHz = 30.0;                 // fotogramas por segundo de la interfaz (30 o 60, ajuste "fps"); los tiempos de las animaciones salen de este valor
    // anchura estéreo y lookahead, piano y "spectrum grab"
    juce::Slider widthSlider, laSlider;
    juce::Label widthLbl, laLbl;
    std::unique_ptr<SliderAtt> widthAtt, laAtt;
    bool dragFreqLocked = false;
    double spectrumPeakNear (double f) const;    // frecuencia del pico del espectro cerca de f (1/3 de octava a cada lado)
    int hzMinSet = 20, hzMaxSet = 21000;       // rango de frecuencias de la gráfica (Ajustes)
    float fMinView() const;
    float fMaxView() const;
    uint32_t multiSel = 0;                       // bit b = banda b seleccionada
    bool marqueeActive = false, marqueeMoved = false, marqueeAdd = false;
    juce::Point<float> marqueeStart, marqueeNow;
    float dragStartY = 0.f, dragBoost0 = 0.f;   // BOOBTEC: arrastrar el nodo arriba/abajo mueve el control Boost (BOOB)
    bool dragSc = false; int dragScMode = 0; float dragScMx0 = 0.f; double dragScF1 = 100.0, dragScF2 = 1000.0; juce::String dragScF, dragScQid;
    bool meterOn = true; juce::TextButton meterBtn { "M" };
    // cache de curvas: se recalculan en el temporizador (y solo si la banda cambio), no en cada repintado
    struct CurveSig { titq::BandSettings live, still, full; double scL = 0, scS = 0, scF = 0; bool valid = false; };
    std::array<CurveSig, titq::kNumBands> curveSig;
    std::array<std::vector<float>, titq::kNumBands> magView, magGhost, magFull;   // dB por columna de la grafica
    std::array<bool, titq::kNumBands> magOn {};                                    // la banda tiene curva que dibujar
    std::vector<double> stepFreq;                                                  // frecuencia de cada columna
    std::vector<float> totalDb, totalGhostDb;                                      // curva total en vivo (con SP) y curva en reposo
    int cacheSteps = 0; double cacheFs = 0.0, cacheFMin = 0.0, cacheFMax = 0.0; float cacheW = 0.f;
    bool curveAtX (float x, float& yOut) const;                                    // y de la curva total en una x de la grafica
    bool curveHover (juce::Point<float> p, juce::Point<float>& snapped) const;     // el puntero esta cerca de la curva (se ve el circulito)
    bool hoverOn = false; juce::Point<float> hoverPt; int hoverNode = -1;
    juce::Image bgCache, curveLayer;   // curveLayer: curvas ya dibujadas (se rehace solo si cambian)
    size_t layerOthers = 0; int layerLive = -2; std::array<unsigned, titq::kNumBands> bandVer {};   // capa en cache sin la banda que se arrastra
    unsigned layerVer = 0, curveVer = 1, layerMulti = 0, colVer = 0, layerCol = 0; float layerRange = -1.f; int layerSel = -1, layerDrag = -2, layerX = 0, layerY = 0; double layerScale = 0.0;
    float cacheRangeDb = -1.f; double cacheViewMin = 0.0, cacheViewMax = 0.0; int cacheLang = -1;
    struct PathCache { size_t key = 0; bool valid = false, empty = true; juce::Path a, b; };   // a = relleno, b = contorno del trazo ya calculado
    std::array<PathCache, titq::kNumBands> pcFill, pcDyn, pcSp;                                    // geometria por banda: solo se rehace si cambia su firma
    size_t totKey = 0; bool totValid = false; juce::Path totGlow, totLine, totGhost;   // curva total y fantasma: contornos ya calculados
    struct StepTrig { double c1, s1, c2, s2; };
    std::vector<StepTrig> stepTrig;   // cos/sen de cada punto de la grafica
    std::vector<float> gfxXs, gfxYs, gfxYs2;
    size_t gfxKey (int b, int steps, juce::Rectangle<int> dispI, int variant, const titq::SpBand* sb) const;
    juce::Path spLinePre, spFillPre, spLinePost, spFillPost, spLineSc, spFillSc;
    bool curveDirty = true;
    static bool isMouseButtonDownAnywhere() { return juce::Desktop::getInstance().getMainMouseSource().isDragging(); }
    int dragSpBand = -1; float dragSpY0 = 0.f, dragSpDepth0 = 0.f, dragSpW = 1.f;   // arrastre del rango (profundidad) del SP
    double spGain (int b) const;
    mutable std::array<bool, titq::kNumBands> spAbsShape {};   // BOOBTEC: la sombra del SP sigue el valor absoluto de su curva
    double spWeightAt (int b, int i, const titq::SpBand& sb, double f, double gIn = std::numeric_limits<double>::quiet_NaN()) const;
    int findSpCurve (juce::Point<float> p, float& weightOut, bool inside = false) const;
    int dragRangeBand = -1; float dragRangeY0 = 0.f, dragRange0 = 0.f;   // arrastre de la curva de rango dinamico
    std::unique_ptr<juce::TextEditor> rangeEdit;

    // analizador
    titspec::StereoSpectrum specPre, specPost, specSc; double specFs = 0;
    bool specFft = true;                         // FFT (curva) o barritas (RTA), como en TIT METER; se recuerda entre sesiones
    juce::TextButton specModeBtn { "FFT" };
    int tick = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TitQEditor)
};
