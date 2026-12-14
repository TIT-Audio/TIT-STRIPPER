#include "StripEditor.h"
#include "../comp/PluginEditor.h"
#include "../gate/GateEditor.h"
#include "../q/PluginEditor.h"
#include "TitLang.h"
static juce::String tr (const char* es, const char* en) { return titlang::tr (es, en); }
#include <BinaryData.h>

static const juce::Colour kPink  (0xffff2e9a);
static const juce::Colour kPink2 (0xffff7ac0);

void StripEditor::Laf::drawToggleButton (juce::Graphics& g, juce::ToggleButton& btn, bool highlighted, bool)
{
    const auto b = btn.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = btn.getToggleState();
    g.setColour (on ? kPink.withAlpha (highlighted ? 0.85f : 0.75f) : juce::Colour (0xff10040b).withAlpha (highlighted ? 0.55f : 0.40f));
    g.fillRoundedRectangle (b, 4.f);
    g.setColour (kPink.withAlpha (on ? 1.0f : 0.6f));
    g.drawRoundedRectangle (b, 4.f, 1.f);
    g.setFont (juce::Font (juce::FontOptions (b.getHeight() * 0.5f, juce::Font::bold)));
    g.setColour (on ? juce::Colours::white : kPink2);
    g.drawFittedText (btn.getButtonText(), btn.getLocalBounds(), juce::Justification::centred, 1);
}

StripEditor::Laf::Laf()
{
    const auto dark = juce::Colour (0xff14060f);
    setColour (juce::ResizableWindow::backgroundColourId, juce::Colour (0xff1b0a14));
    setColour (juce::Slider::rotarySliderFillColourId, kPink);
    setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff4a1530));
    setColour (juce::Slider::thumbColourId, kPink2);
    setColour (juce::Label::textColourId, juce::Colour (0xfffff0f8));
    setColour (juce::ComboBox::backgroundColourId, dark.withAlpha (0.62f));
    setColour (juce::ComboBox::textColourId, juce::Colours::white);
    setColour (juce::ComboBox::outlineColourId, kPink);
    setColour (juce::ComboBox::arrowColourId, kPink);
    setColour (juce::PopupMenu::backgroundColourId, dark);
    setColour (juce::PopupMenu::textColourId, juce::Colours::white);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, kPink);
    setColour (juce::TextButton::buttonColourId, dark.withAlpha (0.7f));
    setColour (juce::TextButton::buttonOnColourId, kPink);
    setColour (juce::TextButton::textColourOffId, kPink2);
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    setColour (juce::AlertWindow::backgroundColourId, dark);
    setColour (juce::AlertWindow::textColourId, juce::Colours::white);
    setColour (juce::AlertWindow::outlineColourId, kPink);
    setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff2a0f1d));
    setColour (juce::TextEditor::textColourId, juce::Colours::white);
}

StripEditor::StripEditor (StripProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&laf);
    background = juce::ImageCache::getFromMemory (BinaryData::background_jpg, BinaryData::background_jpgSize);

    for (int m = 0; m < 3; ++m)
    {
        auto& c = ctl[(size_t) m];
        c.name.setButtonText (StripProcessor::moduleName (m));
        c.name.setClickingTogglesState (false);
        c.name.onClick = [this, m] { select (m); };
        c.left.onClick  = [this, m] { moveModule (m, -1); };
        c.right.onClick = [this, m] { moveModule (m, +1); };
        c.onAtt = std::make_unique<ButtonAtt> (proc.apvts, StripProcessor::onId (m), c.on);
        for (auto* b : { (juce::Component*) &c.name, (juce::Component*) &c.left, (juce::Component*) &c.right, (juce::Component*) &c.on }) addAndMakeVisible (*b);

        panels[(size_t) m].reset (proc.module (m).createEditor());
        if (auto* pc = dynamic_cast<TitCompEditor*> (panels[(size_t) m].get())) pc->setEmbedded (true);
        else if (auto* pg = dynamic_cast<GateEditor*> (panels[(size_t) m].get())) pg->setEmbedded (true);
        else if (auto* pq = dynamic_cast<TitQEditor*> (panels[(size_t) m].get())) pq->setEmbedded (true);
        panels[(size_t) m]->setResizable (false, false);   // el tamano lo manda la cadena
        addChildComponent (*panels[(size_t) m]);
    }

    presetBox.setTextWhenNothingSelected ("Presets");
    presetBox.onChange = [this]
    {
        if (presetBox.getSelectedId() > 0) loadPresetFile (presetDir().getChildFile (presetBox.getText() + ".titstrip"));
    };
    saveBtn.onClick = [this] { askSavePreset(); };
    menuBtn.onClick = [this] { showPresetMenu(); };
    addAndMakeVisible (presetBox); addAndMakeVisible (saveBtn); addAndMakeVisible (menuBtn);
    refreshPresets();

    for (auto* k : { &mixKnob, &outKnob })
    {
        k->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        k->setPopupDisplayEnabled (true, true, this);
        addAndMakeVisible (*k);
    }
    mixKnob.setTextValueSuffix (" %"); outKnob.setTextValueSuffix (" dB");
    mixKnob.setTooltip (tr ("Mix general: 0% = senal sin pasar por el strip, 100% = solo la procesada", "Overall mix: 0% = signal bypassing the strip, 100% = processed only"));
    outKnob.setTooltip (tr ("Volumen de salida general", "Overall output volume"));
    mixLbl.setText ("Mix", juce::dontSendNotification); outLbl.setText ("Out", juce::dontSendNotification);
    for (auto* l : { &mixLbl, &outLbl }) { l->setJustificationType (juce::Justification::centredRight); l->setInterceptsMouseClicks (false, false); addAndMakeVisible (*l); }
    mixAtt = std::make_unique<SliderAtt> (proc.apvts, "mix", mixKnob);
    outAtt = std::make_unique<SliderAtt> (proc.apvts, "out", outKnob);

    pageBox.addItemList (juce::StringArray { "ST", "L", "R", "M", "S" }, 1);
    pageBox.setTooltip (tr ("Que se procesa: ST = L y R juntos; L, R, M (mid) o S (side): solo ese canal, el resto pasa sin tocar", "What is processed: ST = L and R together; L, R, M (mid) or S (side): only that channel, the rest passes untouched"));
    pageAtt = std::make_unique<ComboAtt> (proc.apvts, "page", pageBox);
    lsnBtn.setTooltip (tr ("Escuchar solo ese canal ya procesado (L, R, M o S)", "Listen to that channel only, processed (L, R, M or S)"));
    lsnBtn.onClick = [this]
    {
        const int pg = pageBox.getSelectedId() - 1;
        if (pg <= 0 || ! lsnBtn.getToggleState()) return;
        static const char* lid[] = { "", "lsn_l", "lsn_r", "lsn_m", "lsn_s" };
        for (int k = 1; k < 5; ++k) if (k != pg) if (auto* p = proc.apvts.getParameter (lid[k])) { p->beginChangeGesture(); p->setValueNotifyingHost (0.f); p->endChangeGesture(); }
    };
    addAndMakeVisible (pageBox); addAndMakeVisible (lsnBtn);
    syncPage();

    select (1);
    refreshOrder();

    setResizable (true, true);   // despues de anadir los modulos, para que el tirador quede por encima
    setResizeLimits (880, 530, 1376, 830);
    getConstrainer()->setFixedAspectRatio (1100.0 / (614.0 + kBar));
    setSize (1100, 614 + kBar);
    startTimerHz (30);
}

StripEditor::~StripEditor()
{
    stopTimer();
    for (auto& pn : panels) pn.reset();   // las ventanas de los modulos usan el LookAndFeel propio, no el nuestro
    setLookAndFeel (nullptr);
}

void StripEditor::select (int m)
{
    selected = juce::jlimit (0, 2, m);
    for (int i = 0; i < 3; ++i)
    {
        panels[(size_t) i]->setVisible (i == selected);
        ctl[(size_t) i].name.setToggleState (i == selected, juce::dontSendNotification);
        ctl[(size_t) i].name.setColour (juce::TextButton::buttonColourId, i == selected ? kPink : juce::Colour (0xff14060f).withAlpha (0.7f));
        ctl[(size_t) i].name.setColour (juce::TextButton::textColourOffId, i == selected ? juce::Colours::white : kPink2);
    }
    repaint();
}

void StripEditor::moveModule (int m, int dir)
{
    auto o = proc.currentOrder();
    int k = 0;
    while (k < 3 && o[(size_t) k] != m) ++k;
    const int k2 = k + dir;
    if (k >= 3 || k2 < 0 || k2 > 2) return;
    std::swap (o[(size_t) k], o[(size_t) k2]);
    proc.setOrder (o);
    refreshOrder();
}

void StripEditor::refreshOrder()
{
    const auto o = proc.currentOrder();
    if (o == shownOrder) return;
    shownOrder = o;
    resized();
}

void StripEditor::syncPage()
{
    static const char* lid[] = { "", "lsn_l", "lsn_r", "lsn_m", "lsn_s" };
    const int pg = juce::jlimit (0, 4, (int) std::lround (proc.apvts.getRawParameterValue ("page")->load()));
    if (pg == shownPage) return;
    lsnAtt.reset();
    if (shownPage > 0 && proc.apvts.getRawParameterValue (lid[shownPage])->load() > 0.5f)
    {   // la escucha activa se va con la pagina elegida
        auto set = [this] (const char* id, float v) { if (auto* p = proc.apvts.getParameter (id)) { p->beginChangeGesture(); p->setValueNotifyingHost (v); p->endChangeGesture(); } };
        set (lid[shownPage], 0.f); if (pg > 0) set (lid[pg], 1.f);
    }
    shownPage = pg;
    if (pg > 0) lsnAtt = std::make_unique<ButtonAtt> (proc.apvts, lid[pg], lsnBtn); else lsnBtn.setToggleState (false, juce::dontSendNotification);
    lsnBtn.setEnabled (pg > 0); lsnBtn.setAlpha (pg > 0 ? 1.f : 0.3f);
}

void StripEditor::timerCallback()
{
    syncPage();
    refreshOrder();
}

void StripEditor::paint (juce::Graphics& g)
{
    if (background.isValid()) g.drawImage (background, getLocalBounds().toFloat());
    else g.fillAll (juce::Colour (0xff1b0a14));
    const float s = (float) scale, h = (float) kBar * s;
    g.setColour (juce::Colour (0xff10040b).withAlpha (0.55f));
    g.fillRect (0.f, 0.f, (float) getWidth(), h);
    g.setColour (kPink.withAlpha (0.7f));
    g.drawLine (0.f, h, (float) getWidth(), h, 1.5f);

    g.setFont (juce::Font (juce::FontOptions (18.f * s, juce::Font::bold)));
    g.setColour (juce::Colours::black.withAlpha (0.85f));
    g.drawText ("TIT STRIPPER", juce::Rectangle<float> (15.f * s, 1.f * s, 140.f * s, h), juce::Justification::centredLeft);
    g.setColour (kPink);
    g.drawText ("TIT STRIPPER", juce::Rectangle<float> (14.f * s, 0.f, 140.f * s, h), juce::Justification::centredLeft);

    // flechitas entre modulos (sentido de la senal)
    g.setColour (kPink2.withAlpha (0.8f));
    g.setFont (juce::Font (juce::FontOptions (14.f * s, juce::Font::bold)));
    for (int k = 0; k < 2; ++k)
        g.drawText (juce::String (juce::CharPointer_UTF8 ("\xe2\x86\x92")), juce::Rectangle<float> ((150.f + 178.f * (float) (k + 1) - 14.f) * s, 0.f, 14.f * s, h), juce::Justification::centred);
}

void StripEditor::resized()
{
    scale = getWidth() / 1100.0;
    auto S = [this] (double v) { return juce::roundToInt (v * scale); };
    const int barH = S (kBar);
    const int y = S (11), hh = S (30);
    const auto o = proc.currentOrder();
    for (int k = 0; k < 3; ++k)
    {
        auto& c = ctl[(size_t) o[(size_t) k]];
        const double x = 150.0 + 178.0 * k;
        c.left.setBounds  (S (x),          y, S (24), hh);
        c.name.setBounds  (S (x + 26),     y, S (70), hh);
        c.right.setBounds (S (x + 98),     y, S (24), hh);
        c.on.setBounds    (S (x + 126),    y, S (40), hh);
        c.left.setEnabled (k > 0);
        c.right.setEnabled (k < 2);
    }
    mixLbl.setBounds  (S (676), y, S (26), hh);
    mixKnob.setBounds (S (704), S (6), S (40), S (40));
    outLbl.setBounds  (S (746), y, S (26), hh);
    outKnob.setBounds (S (774), S (6), S (40), S (40));
    pageBox.setBounds (S (820), y, S (46), hh);
    lsnBtn.setBounds  (S (870), y, S (50), hh);
    presetBox.setBounds (S (926), y, S (76), hh);
    saveBtn.setBounds   (S (1006), y, S (44), hh);
    menuBtn.setBounds   (S (1054), y, S (32), hh);
    for (auto& pn : panels) pn->setBounds (0, barH, getWidth(), getHeight() - barH);
}

// ---------------------------------------------------------------- presets
juce::File StripEditor::presetDir()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("TIT STRIPPER").getChildFile ("Presets");
}

void StripEditor::refreshPresets()
{
    presetBox.clear (juce::dontSendNotification);
    auto files = presetDir().findChildFiles (juce::File::findFiles, false, "*.titstrip");
    files.sort();
    int id = 1;
    for (const auto& f : files) presetBox.addItem (f.getFileNameWithoutExtension(), id++);
}

void StripEditor::loadPresetFile (const juce::File& f)
{
    if (auto xml = juce::XmlDocument::parse (f))
        if (xml->hasTagName ("TITSTRIPPER"))
            proc.loadStateXml (*xml);
    refreshOrder();
}

void StripEditor::savePreset (const juce::String& rawName)
{
    const auto name = juce::File::createLegalFileName (rawName.trim());
    if (name.isEmpty()) return;
    auto dir = presetDir();
    dir.createDirectory();
    if (auto xml = proc.createStateXml())
        xml->writeTo (dir.getChildFile (name + ".titstrip"));
    refreshPresets();
}

void StripEditor::askSavePreset()
{
    auto* aw = new juce::AlertWindow (tr ("Guardar preset", "Save preset"), tr ("Nombre del preset:", "Name of the preset:"), juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor ("name", "", "");
    aw->addButton (tr ("Guardar", "Save"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton (tr ("Cancelar", "Cancel"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<StripEditor> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw] (int result)
    {
        if (result == 1 && safe != nullptr) safe->savePreset (aw->getTextEditorContents ("name"));
    }), true);
}

// Menu "...": guardar / cargar en cualquier sitio (pendrive, nube...), carpeta de presets y estado inicial
void StripEditor::showPresetMenu()
{
    juce::PopupMenu m;
    m.addItem (1, tr ("Guardar preset en un archivo...", "Save preset to a file..."));
    m.addItem (2, tr ("Cargar preset de un archivo...", "Load preset from a file..."));
    m.addItem (3, tr ("Abrir la carpeta de presets", "Open the presets folder"));
    m.addSeparator();
    m.addItem (4, tr ("Inicializar (valores por defecto)", "Initialize (default settings)"));
    m.addSeparator();
    // orden de arranque: se guarda en config.txt y lo usan las instancias nuevas
    juce::PopupMenu startMenu;
    const int cur = StripProcessor::configuredOrderIndex();
    for (int i = 0; i < 6; ++i)
    {
        const auto& o = StripProcessor::orders()[(size_t) i];
        startMenu.addItem (100 + i, juce::String (StripProcessor::moduleName (o[0])) + " > " + StripProcessor::moduleName (o[1]) + " > " + StripProcessor::moduleName (o[2]), true, i == cur);
    }
    m.addSubMenu (tr ("Orden de arranque de las instancias nuevas", "Start order for new instances"), startMenu);
    m.addItem (5, tr ("Usar el orden actual como orden de arranque", "Use the current order as start order"));
    m.addItem (6, tr ("Abrir el archivo de ajustes (config.txt)", "Open the settings file (config.txt)"));
    m.addSeparator(); { juce::PopupMenu lg; lg.addItem (8, juce::String::fromUTF8 ("Espa\xC3\xB1ol"), true, ! titlang::isEn()); lg.addItem (9, "English", true, titlang::isEn()); m.addSubMenu (tr ("Idioma", "Language"), lg); }
    juce::Component::SafePointer<StripEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (menuBtn), [safe] (int r)
    {
        if (safe == nullptr || r == 0) return;
        if (r == 8 || r == 9) { titlang::setEn (r == 9); if (safe != nullptr) safe->repaint(); return; }
        if (r == 3) { presetDir().createDirectory(); presetDir().revealToUser(); return; }
        if (r == 4) { safe->proc.resetToDefaults(); safe->refreshOrder(); return; }
        if (r >= 100) { StripProcessor::saveConfiguredOrderIndex (r - 100); return; }
        if (r == 5)
        {
            const auto o = safe->proc.currentOrder();
            for (int i = 0; i < 6; ++i) if (StripProcessor::orders()[(size_t) i] == o) { StripProcessor::saveConfiguredOrderIndex (i); break; }
            return;
        }
        if (r == 6) { if (! StripProcessor::configFile().existsAsFile()) StripProcessor::saveConfiguredOrderIndex (0); StripProcessor::configFile().revealToUser(); return; }
        const bool saving = (r == 1);
        safe->chooser = std::make_unique<juce::FileChooser> (saving ? tr ("Guardar preset", "Save preset") : tr ("Cargar preset", "Load preset"), presetDir(), "*.titstrip");
        const int flags = saving ? (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting)
                                 : (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles);
        safe->chooser->launchAsync (flags, [safe, saving] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (safe == nullptr || f == juce::File()) return;
            if (saving) { if (auto xml = safe->proc.createStateXml()) xml->writeTo (f.withFileExtension ("titstrip")); }
            else safe->loadPresetFile (f);
        });
    });
}
