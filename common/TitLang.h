#pragma once
// Idioma de la interfaz (ingles por defecto / espanol). Se guarda en un archivo de texto compartido por los plugins TIT
// (carpeta "TIT Audio" de los datos de aplicacion): "en" o "es".
#include <juce_core/juce_core.h>

namespace titlang
{
    inline juce::File file() { return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("TIT Audio").getChildFile ("TIT_language.txt"); }
    inline bool& cache()
    {   // sin eleccion guardada: ingles
        static bool en = file().existsAsFile() ? file().loadFileAsString().trim() != "es" : true;
        return en;
    }
    inline bool isEn() { return cache(); }
    inline void setEn (bool en) { cache() = en; file().getParentDirectory().createDirectory(); file().replaceWithText (en ? "en" : "es"); }
    inline juce::String tr (const char* es, const char* en) { return juce::String::fromUTF8 (isEn() ? en : es); }
}
