#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "EqBand.h"

namespace titq
{
constexpr int kNumBands = 32;   // hasta 32 bandas (los proyectos y presets antiguos siguen igual: las bandas nuevas empiezan sin crear)

inline const juce::StringArray& typeNames()
{
    static const juce::StringArray n { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut",
                                       "Tilt Shelf", "Tilt Flat", "SL TIT", "BOOBTEC", "TIT SKY", "TIT 250", "AP TIT", "Notch", "Band Pass", "All Pass", "BOOBTEC High",
                                       "SL TIT Low Cut", "SL TIT High Cut", "SL TIT Low Shelf", "SL TIT High Shelf", "AP TIT Low Shelf", "AP TIT High Shelf" };
    return n;
}

inline juce::String pid (int band, const char* name)
{
    return "b" + juce::String (band + 1) + "_" + name;
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
} // namespace titq
