// FH Stem EQ: Wörterbuch Englisch/Deutsch (Schlüssel, Englisch, Deutsch). Anleitung: PB Kit\I18N.md.
#include "PbI18n.h"
#include "StemEqParams.h"
#include <deque>
#include <string>

const pb::i18n::Table& pb::i18n::pluginStrings()
{
    static std::deque<std::string> storage;   // feste Adressen für die erzeugten Einträge
    static const Table table = []
    {
        Table t {
            // Parameter (Host und Editor)
            { "param.edit",    "Edit Stem",      "Stem bearbeiten" },
            { "param.sharp",   "Separation",     "Trennschärfe" },
            { "param.bassHz",  "Bass Up To",     "Bass bis" },
            { "param.output",  "Output",         "Output" },

            // Stems
            { "stem.vocals",   "Vocals",         "Gesang" },
            { "stem.bass",     "Bass",           "Bass" },
            { "stem.drums",    "Drums",          "Drums" },
            { "stem.rest",     "Other",          "Rest" },

            // Anzeige und Bedienung
            { "label.freq",    "Freq",           "Freq" },
            { "label.gain",    "Gain",           "Gain" },
            { "label.q",       "Q",              "Q" },
            { "label.bandTitle", "{0} \xc2\xb7 {1}", "{0} \xc2\xb7 {1}" },
            { "label.stemLevelBox", "Stem Level", "Stem-Pegel" },
            { "label.stemLevel", "{0} level",    "Pegel {0}" },
            { "label.band",    "Band",           "Band" },

            // Filtertypen (Auswahl) und Kürzel im Tastenfeld
            { "type.lowPass",  "Low Pass",       "Tiefpass" },
            { "type.highPass", "High Pass",      "Hochpass" },
            { "type.bandPass", "Band Pass",      "Bandpass" },
            { "type.notch",    "Notch",          "Bandsperre" },
            { "type.bell",     "Bell",           "Glocke" },
            { "type.lowShelf", "Low Shelf",      "Tiefen-Shelf" },
            { "type.highShelf", "High Shelf",    "Höhen-Shelf" },
            { "key.lp",        "LP",             "TP" },
            { "key.hp",        "HP",             "HP" },
            { "key.bp",        "BP",             "BP" },
            { "key.notch",     "NO",             "BS" },
            { "key.bell",      "BL",             "GL" },
            { "key.ls",        "LS",             "TS" },
            { "key.hs",        "HS",             "HS" },
            { "section.separation", "Separation", "Trennung" },
            { "hint.footer",   "Drag the numbered points \xc2\xb7" " each stem keeps its own curve and colour",
                               "Nummerierte Punkte ziehen \xc2\xb7 jeder Stem hat seine eigene Kurve und Farbe" },
            { "tip.stemTab",   "Edit this stem's EQ", "EQ dieses Stems bearbeiten" },
            { "tip.solo",      "Solo: hear only this stem (several at once possible)",
                               "Solo: nur diesen Stem hören (mehrere zugleich möglich)" },
            { "tip.curve",     "Drag a point: frequency and gain. Wheel: Q. Double-click: band back to 0 dB",
                               "Punkt ziehen: Frequenz und Gain. Mausrad: Q. Doppelklick: Band zurück auf 0 dB" },

            // Preset-Kategorien und -Namen
            { "preset.vocalAir",      "Vocal Air",           "Gesang mit Luft" },
            { "preset.vocalPresence", "Vocal Presence",      "Gesang präsenter" },
            { "preset.vocalDeMud",    "Vocal De-Mud",        "Gesang entmulmen" },
            { "preset.bassTight",     "Tight Bass",          "Bass straffer" },
            { "preset.bassWarm",      "Warm Bass",           "Bass wärmer" },
            { "preset.drumsSnap",     "Drum Snap",           "Drums knackiger" },
            { "preset.drumsDark",     "Darker Drums",        "Drums dunkler" },
            { "preset.restCarve",     "Make Room for Vocals", "Platz für den Gesang" },
            { "preset.masterPolish",  "Master Polish",       "Master veredeln" },
            { "preset.masterWarm",    "Warm Master",         "Master warm" },
            { "preset.loFiVocal",     "Radio Vocal",         "Gesang wie im Radio" },
        };

        // je Stem und Band: Freq, Gain, Q; je Stem: Pegel, Solo
        const char* stemEn[] = { "Vocals", "Bass", "Drums", "Other" };
        const char* stemDe[] = { "Gesang", "Bass", "Drums", "Rest" };
        const auto add = [&t] (const juce::String& key, const juce::String& en, const juce::String& de)
        {
            storage.push_back (key.toStdString());
            const char* k = storage.back().c_str();
            storage.push_back (en.toStdString());
            const char* e = storage.back().c_str();
            storage.push_back (de.toStdString());
            t.push_back ({ k, e, storage.back().c_str() });
        };
        for (int s = 0; s < 4; ++s)
        {
            for (int b = 0; b < 5; ++b)
            {
                const juce::String n (b + 1);
                add (stemeq::nameKey (stemeq::freqId (s, b)), juce::String (stemEn[s]) + " Freq " + n, juce::String (stemDe[s]) + " Freq " + n);
                add (stemeq::nameKey (stemeq::gainId (s, b)), juce::String (stemEn[s]) + " Gain " + n, juce::String (stemDe[s]) + " Gain " + n);
                add (stemeq::nameKey (stemeq::qId (s, b)),    juce::String (stemEn[s]) + " Q " + n,    juce::String (stemDe[s]) + " Q " + n);
                add (stemeq::nameKey (stemeq::typeId (s, b)), juce::String (stemEn[s]) + " Type " + n, juce::String (stemDe[s]) + " Typ " + n);
            }
            add (stemeq::nameKey (stemeq::levelId (s)), juce::String (stemEn[s]) + " Level", juce::String (stemDe[s]) + " Pegel");
            add (stemeq::nameKey (stemeq::soloId (s)),  juce::String (stemEn[s]) + " Solo",  juce::String (stemDe[s]) + " Solo");
        }
        return t;
    }();
    return table;
}
