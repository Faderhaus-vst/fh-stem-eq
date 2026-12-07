#include "PbPlugin.h"
#include "StemEqDsp.h"
#include "StemEqParams.h"
#include "ProEditor.h"
#include "../Tests/TestMix.h"

using namespace juce;

/** FH Stem EQ: ein EQ mit fünf Bändern für jeden Stem des fertigen Mixes (Gesang, Bass, Drums, Rest), dazu Pegel
    und Solo je Stem. Trennung klassisch ohne KI-Modell (Source/Stems), Neutralstellung bitgenau das Original.
    Latenz 4095 Samples bei 44,1/48 kHz (8191 bei 88,2/96 kHz), wird dem Host gemeldet. */
class StemEqProcessor : public pb::Processor
{
public:
    StemEqProcessor() : pb::Processor (createLayout())
    {
        const auto raw = [this] (const String& id) { return params.getRawParameterValue (id); };
        for (int s = 0; s < 4; ++s)
        {
            for (int b = 0; b < StemEqDsp::numBands; ++b)
            {
                freq[(size_t) s][(size_t) b] = raw (stemeq::freqId (s, b));
                gain[(size_t) s][(size_t) b] = raw (stemeq::gainId (s, b));
                q[(size_t) s][(size_t) b] = raw (stemeq::qId (s, b));
                type[(size_t) s][(size_t) b] = raw (stemeq::typeId (s, b));
            }
            level[(size_t) s] = raw (stemeq::levelId (s));
            solo[(size_t) s] = raw (stemeq::soloId (s));
        }
        edit = raw ("edit");
        sharp = raw ("sharp");
        bassHz = raw ("bassHz");
        output = raw ("output");
    }

    // Reihenfolge und IDs nie ändern (gespeicherte Projekte); neue Parameter nur hinten anhängen.
    static pb::Layout createLayout()
    {
        pb::Layout layout;
        for (int s = 0; s < 4; ++s)
        {
            for (int b = 0; b < StemEqDsp::numBands; ++b)
            {
                const auto f = stemeq::freqId (s, b), g = stemeq::gainId (s, b), qq = stemeq::qId (s, b);
                layout.add (pb::hzParam (f, stemeq::nameKey (f), 20.0f, 20000.0f, StemEqDsp::defaultFreq (b)));
                layout.add (pb::dbParam (g, stemeq::nameKey (g), -12.0f, 12.0f, 0.0f));
                layout.add (pb::floatParam (qq, stemeq::nameKey (qq), 0.1f, 18.0f, StemEqDsp::defaultQ (b), {}, 1.0f, 2));
            }
            const auto l = stemeq::levelId (s), so = stemeq::soloId (s);
            layout.add (pb::dbParam (l, stemeq::nameKey (l), -12.0f, 12.0f, 0.0f));
            layout.add (pb::boolParam (so, stemeq::nameKey (so), false));
        }
        layout.add (pb::choiceParam ("edit", "param.edit", { "stem.vocals", "stem.bass", "stem.drums", "stem.rest" }, 0));
        layout.add (pb::percentParam ("sharp", "param.sharp", 0.5f));
        layout.add (pb::hzParam ("bassHz", "param.bassHz", 60.0f, 400.0f, 150.0f));
        layout.add (pb::dbParam ("output", "param.output", -12.0f, 12.0f, 0.0f));
        // ab Typ-Parameter: Filtertyp je Stem und Band; Standard = bisheriger fester Typ (alte Projekte und Presets
        // klingen gleich)
        for (int s = 0; s < 4; ++s)
            for (int b = 0; b < StemEqDsp::numBands; ++b)
            {
                const auto t = stemeq::typeId (s, b);
                layout.add (pb::choiceParam (t, stemeq::nameKey (t), stemeq::typeNames(), (int) StemEqDsp::defaultType (b)));
            }
        return layout;
    }

    StringArray getEditorParameters() const override { return {}; }   // eigener Editor (createEditor)

    /** Gain nur bei Glocke und Shelf (7e.1: 45 %, entsättigt). */
    bool isControlActive (const String& id) const override
    {
        for (int s = 0; s < 4; ++s)
            for (int b = 0; b < StemEqDsp::numBands; ++b)
                if (id == stemeq::gainId (s, b))
                    return StemEqDsp::hasGain (typeOf (s, b));
        return true;
    }

    // Akzent der Profi-Linie (palette.json): FH Stem EQ
    Colour getPluginColour() const override { return pb::pro::accentFor ("Stem EQ").dark; }

    // Werks-Presets: je Kategorie von zurückhaltend bis deutlich. Nur Abweichungen vom Standard (alle Bänder 0 dB,
    // Frequenzen 80 / 250 / 1000 / 4000 / 12000 Hz). edit = Stem, der beim Laden zum Bearbeiten offen ist.
    std::vector<pb::Preset> getFactoryPresets() const override
    {
        return {
            { "Gesang",    "preset.vocalAir",      { { "edit", 0 }, { "vGain5", 3.0f }, { "vFreq5", 11000 } } },
            { "Gesang",    "preset.vocalPresence", { { "edit", 0 }, { "vFreq4", 3500 }, { "vGain4", 2.5f }, { "vQ4", 0.9f } } },
            { "Gesang",    "preset.vocalDeMud",    { { "edit", 0 }, { "vFreq2", 320 }, { "vGain2", -3.0f }, { "vQ2", 1.2f } } },
            { "Bass",      "preset.bassTight",     { { "edit", 1 }, { "bFreq1", 60 }, { "bGain1", 1.5f }, { "bFreq2", 220 }, { "bGain2", -3.0f }, { "bQ2", 1.4f } } },
            { "Bass",      "preset.bassWarm",      { { "edit", 1 }, { "bFreq1", 110 }, { "bGain1", 3.0f } } },
            { "Drums",     "preset.drumsSnap",     { { "edit", 2 }, { "dFreq2", 400 }, { "dGain2", -2.0f }, { "dFreq4", 5000 }, { "dGain4", 3.0f } } },
            { "Drums",     "preset.drumsDark",     { { "edit", 2 }, { "dFreq5", 8000 }, { "dGain5", -4.0f } } },
            { "Mix",       "preset.restCarve",     { { "edit", 3 }, { "rFreq3", 2500 }, { "rGain3", -3.0f }, { "rQ3", 0.8f } } },
            { "Mastering", "preset.masterPolish",  { { "vGain5", 1.5f }, { "dGain4", 1.0f }, { "rFreq2", 300 }, { "rGain2", -1.0f } } },
            { "Mastering", "preset.masterWarm",    { { "edit", 1 }, { "bGain1", 1.5f }, { "rGain5", -1.5f }, { "vGain2", 1.0f } } },
            { "Kreativ",   "preset.loFiVocal",     { { "edit", 0 }, { "vFreq1", 300 }, { "vGain1", -12.0f }, { "vFreq3", 1500 }, { "vGain3", 6.0f },
                                                     { "vQ3", 0.7f }, { "vFreq5", 4000 }, { "vGain5", -12.0f }, { "sharp", 70 } } },
        };
    }

    // Editor der FH Profi-Linie (Source/ProEditor.h). Editor-Bild ohne Host: PB_DEMO=1 schickt den Testmix durch den
    // DSP (Analyzer).
    AudioProcessorEditor* createEditor() override
    {
        if (SystemStats::getEnvironmentVariable ("PB_DEMO", {}) == "1")
            loadDemo();
        return new stemui::Editor (*this, dsp.meter, [this] { return getProcessingSampleRate(); });
    }

    void prepareDsp (double newSampleRate, int maxBlockSize, int numChannels) override
    {
        dsp.prepare (newSampleRate, maxBlockSize, numChannels);
        setDspLatency (dsp.getLatency());
    }

    void resetDsp() override { dsp.reset(); }

    void processDsp (AudioBuffer<float>& buffer) override { dsp.process (buffer, settings()); }

private:
    StemEqDsp::Settings settings() const
    {
        StemEqDsp::Settings s;
        for (int st = 0; st < 4; ++st)
        {
            auto& ss = s.stems[(size_t) st];
            for (int b = 0; b < StemEqDsp::numBands; ++b)
            {
                ss.bands[(size_t) b] = { freq[(size_t) st][(size_t) b]->load(), gain[(size_t) st][(size_t) b]->load(), q[(size_t) st][(size_t) b]->load() };
                ss.types[(size_t) b] = typeOf (st, b);
            }
            ss.levelDb = level[(size_t) st]->load();
            ss.solo = solo[(size_t) st]->load() > 0.5f;
        }
        s.analyse = jlimit (0, 3, roundToInt (edit->load()));
        s.sharpness = sharp->load();
        s.bassHz = bassHz->load();
        s.outputDb = output->load();
        return s;
    }

    void loadDemo()
    {
        const auto set = [this] (const String& id, float v)
        {
            if (auto* p = params.getParameter (id))
                p->setValueNotifyingHost (p->convertTo0to1 (v));
        };
        set ("vFreq2", 320.0f); set ("vGain2", -3.0f); set ("vQ2", 1.2f);
        set ("vFreq4", 3500.0f); set ("vGain4", 3.0f); set ("vGain5", 2.0f);
        set ("bGain1", 2.0f); set ("dFreq4", 5000.0f); set ("dGain4", 3.0f); set ("rFreq3", 2500.0f); set ("rGain3", -3.0f);
        dsp.prepare (48000.0, 512, 2);
        auto mix = testmix::make (48000.0, 6.0);
        const auto s = settings();
        for (int start = 0; start + 512 <= mix.mix.getNumSamples(); start += 512)
        {
            AudioBuffer<float> view (mix.mix.getArrayOfWritePointers(), 2, start, 512);
            dsp.process (view, s);
        }
    }

    StemEqDsp::Type typeOf (int st, int b) const
    {
        return (StemEqDsp::Type) jlimit (0, StemEqDsp::numTypes - 1, roundToInt (type[(size_t) st][(size_t) b]->load()));
    }

    std::array<std::array<std::atomic<float>*, StemEqDsp::numBands>, 4> freq {}, gain {}, q {}, type {};
    std::array<std::atomic<float>*, 4> level {}, solo {};
    std::atomic<float>* edit = nullptr, *sharp = nullptr, *bassHz = nullptr, *output = nullptr;
    StemEqDsp dsp;
};

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new StemEqProcessor(); }
