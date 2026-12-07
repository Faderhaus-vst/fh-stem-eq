#pragma once

#include <juce_core/juce_core.h>

/** Parameter-IDs von PB Stem EQ (nie ändern, gespeicherte Projekte). Je Stem ein Präfix: v Gesang, b Bass,
    d Drums, r Rest; Bänder 1..5. Beispiel: "vGain3" = Gesang, Band 3, Gain. */
namespace stemeq
{
    inline const char* stemPrefix (int stem)
    {
        static const char* p[] = { "v", "b", "d", "r" };
        return p[juce::jlimit (0, 3, stem)];
    }

    inline juce::String freqId (int stem, int band)  { return juce::String (stemPrefix (stem)) + "Freq" + juce::String (band + 1); }
    inline juce::String gainId (int stem, int band)  { return juce::String (stemPrefix (stem)) + "Gain" + juce::String (band + 1); }
    inline juce::String qId (int stem, int band)     { return juce::String (stemPrefix (stem)) + "Q" + juce::String (band + 1); }
    inline juce::String levelId (int stem)           { return juce::String (stemPrefix (stem)) + "Level"; }
    inline juce::String soloId (int stem)            { return juce::String (stemPrefix (stem)) + "Solo"; }
    /** Filtertyp je Band (ab Typ-Parameter; Index = StemEqDsp::Type). */
    inline juce::String typeId (int stem, int band)  { return juce::String (stemPrefix (stem)) + "Type" + juce::String (band + 1); }
    inline juce::StringArray typeNames()
    {
        return { "type.lowPass", "type.highPass", "type.bandPass", "type.notch", "type.bell", "type.lowShelf", "type.highShelf" };
    }

    /** Wörterbuch-Schlüssel des Parameternamens = "param." + ID. */
    inline juce::String nameKey (const juce::String& id) { return "param." + id; }

    inline const char* stemKey (int stem)
    {
        static const char* keys[] = { "stem.vocals", "stem.bass", "stem.drums", "stem.rest" };
        return keys[juce::jlimit (0, 3, stem)];
    }
}
