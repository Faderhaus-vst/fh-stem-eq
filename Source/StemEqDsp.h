#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include "Stems/ClassicSeparator.h"
#include <array>
#include <atomic>
#include <complex>

/** DSP von PB Stem EQ - ohne JUCE-Processor, damit der Test ihn direkt messen kann.

    Trennt den fertigen Mix in Gesang, Bass, Drums und Rest (stems::Separator, klassisch ohne KI-Modell) und gibt
    jedem Stem einen eigenen EQ mit fünf Bändern (Typ, Frequenz, Gain, Q; Standard Low-Shelf, drei Glocken,
    High-Shelf) und einen Pegel. Solo je Stem (mehrere zugleich möglich).

    Ausgang = verzögerter Eingang + Σ (w_s · EQ_s(Stem_s) · Pegel_s − Stem_s), w_s = 1 oder 0 bei Solo.
    Ein Stem ohne Wirkung (alle Gains 0 dB, Pegel 0 dB, kein Solo) wird übersprungen: in Neutralstellung ist der
    Ausgang bitgenau der verzögerte Eingang. Filter minimalphasig (RBJ-Biquads), Werte gleiten (30 ms),
    Koeffizienten alle 16 Samples neu. Latenz = Latenz der Trennung (4095 Samples bei 44,1/48 kHz). */
class StemEqDsp
{
public:
    static constexpr int numStems = stems::numStems;
    static constexpr int numBands = 5;
    static constexpr int specPoints = 192;

    /** Filtertyp je Band; Reihenfolge = Index des Typ-Parameters (nie ändern). Tiefpass/Hochpass 12 dB/Okt. */
    enum class Type { lowPass, highPass, bandPass, notch, bell, lowShelf, highShelf };
    static constexpr int numTypes = 7;
    /** Typ eines Bandes vor dem Typ-Parameter (und dessen Standard): Low-Shelf, drei Glocken, High-Shelf. */
    static Type defaultType (int band) noexcept { return band == 0 ? Type::lowShelf : band == numBands - 1 ? Type::highShelf : Type::bell; }
    static bool hasGain (Type t) noexcept { return t == Type::bell || t == Type::lowShelf || t == Type::highShelf; }

    struct Band
    {
        float freqHz = 1000.0f, gainDb = 0.0f, q = 1.0f;
    };

    struct StemSettings
    {
        std::array<Band, numBands> bands;
        std::array<Type, numBands> types { Type::lowShelf, Type::bell, Type::bell, Type::bell, Type::highShelf };
        float levelDb = 0.0f;
        bool solo = false;

        /** Band wirkt: Typen mit Gain nur bei Gain != 0, Pässe und Sperre immer. */
        bool bandActive (int b) const noexcept { return ! hasGain (types[(size_t) b]) || bands[(size_t) b].gainDb != 0.0f; }

        bool isFlat() const noexcept
        {
            for (int b = 0; b < numBands; ++b)
                if (bandActive (b))
                    return false;
            return levelDb == 0.0f;
        }
    };

    struct Settings
    {
        std::array<StemSettings, numStems> stems;
        float sharpness = 0.5f;
        float bassHz = 150.0f;
        float outputDb = 0.0f;
        int analyse = 0;                 // Stem für den Analyzer
    };

    /** Für die Anzeige: Spektrum des gewählten Stems nach dem EQ (dB je Anzeigepunkt, 20 Hz .. 20 kHz log). */
    struct Meter
    {
        std::array<std::atomic<float>, specPoints> spectrum {};
        std::array<std::atomic<float>, numStems> levelDb {};
        std::atomic<int> analysed { 0 };
    };

    StemEqDsp();

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();
    void process (juce::AudioBuffer<float>&, const Settings&);

    int getLatency() const noexcept { return separator.getLatency(); }

    static float defaultFreq (int band) noexcept;
    static float defaultQ (int band) noexcept;
    static float specPointHz (int point) noexcept;

    /** Frequenzgang (dB) des EQs eines Stems inklusive Pegel - exakt dieselben Formeln wie die Verarbeitung. */
    static double responseDb (const StemSettings&, double hz, double sampleRate);

    Meter meter;

private:
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        std::array<double, 2> z1 {}, z2 {};
        void set (Type, double hz, double gainDb, double q, double sr) noexcept;
        std::complex<double> response (double hz, double sr) const noexcept;
        double process (int ch, double x) noexcept
        {
            const double y = b0 * x + z1[(size_t) ch];
            z1[(size_t) ch] = b1 * x - a1 * y + z2[(size_t) ch];
            z2[(size_t) ch] = b2 * x - a2 * y;
            return y;
        }
        void clear() noexcept { z1 = {}; z2 = {}; }
    };

    struct StemState
    {
        std::array<Biquad, numBands> filters;
        std::array<juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative>, numBands> freq, q;
        std::array<juce::SmoothedValue<float>, numBands> gain;
        std::array<Type, numBands> type { Type::lowShelf, Type::bell, Type::bell, Type::bell, Type::highShelf };
        juce::SmoothedValue<float> level { 1.0f }, weight { 1.0f };
        bool wasActive = false;
    };

    void processChunk (juce::AudioBuffer<float>&, int start, int n);
    void analyse (const float* const* stemOut, int numCh, int n);

    stems::ClassicSeparator separator;
    stems::Options options;
    double sampleRate = 48000.0;
    int channels = 2, maxBlock = 512;
    std::array<juce::AudioBuffer<float>, numStems> stemBuf;
    juce::AudioBuffer<float> delayed, eqOut;
    std::array<StemState, numStems> state;
    juce::SmoothedValue<float> outGain { 1.0f };
    bool fresh = true;

    // Analyzer
    static constexpr int analyserOrder = 11, analyserSize = 1 << analyserOrder;
    juce::dsp::FFT analyserFft { analyserOrder };
    std::vector<float> analyserFifo, analyserWork, analyserWindow, specSmooth;
    int analyserPos = 0, analysedStem = 0;
    std::array<double, numStems> levelEnergy {};
    double levelCoeff = 0.99;
};
