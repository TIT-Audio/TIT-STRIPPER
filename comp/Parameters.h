#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "EqBand.h"
#include "CompCore.h"

namespace titc
{
constexpr int kNumBands = 10;   // bandas del EQ del sidechain por pagina
constexpr int kNumPages = 5;    // paginas del EQ: 0 = ST (L y R juntos), 1 = L, 2 = R, 3 = M, 4 = S

// curvas disponibles en el EQ del sidechain (coinciden con los primeros valores de titq::BandType)
inline const juce::StringArray& typeNames()
{
    static const juce::StringArray n { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Tilt Shelf" };
    return n;
}
inline const juce::StringArray& modeNames()
{
    static const juce::StringArray n { "Clean", "VCA TIT", "FET TIT", "FET TIT B", "TUBE TIT", "FAIR TIT", "TIT MU", "DXX TIT", "TIT DIGITAL", "UPWARD TIT", "SL TIT", "AP TIT" };
    return n;
}
inline juce::String pid (int band, const char* name) { return "b" + juce::String (band + 1) + "_" + name; }
// pagina 0 (ST) conserva los ids de siempre (los presets antiguos siguen valiendo); L/R/M/S llevan prefijo
inline juce::String pidp (int page, int band, const char* name)
{
    static const char* pre[] = { "", "l_", "r_", "m_", "s_" };
    return juce::String (pre[juce::jlimit (0, kNumPages - 1, page)]) + pid (band, name);
}
inline const char* pageName (int page) { static const char* n[] = { "ST", "L", "R", "M", "S" }; return n[juce::jlimit (0, kNumPages - 1, page)]; }

juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

// Archivo de configuracion <datos de usuario>/TIT Audio/<nombre del plugin>/config.txt (lo comparten TIT COMP y TIT STRIPPER con su propia carpeta)
juce::File configFile();
bool autogainDefault();            // "autogain = on/off": estado del Autogain en una instancia nueva (por defecto off)
void saveAutogainDefault (bool on);
juce::File defaultPresetFile();    // preset por defecto: lo cargan las instancias nuevas
} // namespace titc
