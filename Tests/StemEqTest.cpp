// Messprogramm für PB Stem EQ - läuft im Release-CI, Release nur wenn alles grün ist.
#include "StemEqDsp.h"
#include "PbTest.h"
#include "TestMix.h"
#include <chrono>

namespace
{
    constexpr double sr = 48000.0;
    const char* stemNames[] = { "Gesang", "Bass", "Drums", "Rest" };

    StemEqDsp::Settings neutral()
    {
        StemEqDsp::Settings s;
        for (auto& st : s.stems)
            for (int b = 0; b < StemEqDsp::numBands; ++b)
                st.bands[(size_t) b] = { StemEqDsp::defaultFreq (b), 0.0f, StemEqDsp::defaultQ (b) };
        return s;
    }

    void run (StemEqDsp& dsp, pbtest::Buffer& x, const StemEqDsp::Settings& s, int block = 512)
    {
        for (int start = 0; start < x.getNumSamples(); start += block)
        {
            const int n = juce::jmin (block, x.getNumSamples() - start);
            juce::AudioBuffer<float> view (x.getArrayOfWritePointers(), x.getNumChannels(), start, n);
            dsp.process (view, s);
        }
    }

    juce::String fmtArr (const std::array<double, 4>& a)
    {
        juce::String t;
        for (int j = 0; j < 4; ++j)
            t << stemNames[j] << " " << juce::String (a[(size_t) j], 2) << (j < 3 ? ", " : "");
        return t;
    }

    /** Pegel (dB) einer Frequenz im eingeschwungenen Teil, beide Kanäle gemittelt. */
    float levelAt (const pbtest::Buffer& b, double hz, int from)
    {
        const int len = b.getNumSamples() - from;
        return pbtest::toDb (0.5f * (pbtest::magnitudeAt (b, hz, sr, 0, from, len) + pbtest::magnitudeAt (b, hz, sr, 1, from, len)));
    }
}

int main()
{
    pbtest::Report r ("PB Stem EQ");
    const auto mix = testmix::make (sr, 6.0);
    const int from = (int) (1.5 * sr);

    StemEqDsp dsp;
    dsp.prepare (sr, 512, 2);
    const int lat = dsp.getLatency();
    r.check (lat == 4095, "Latenz 4095 Samples bei 48 kHz (" + juce::String (lat) + ")");

    // Neutralstellung: bitgenau der verzögerte Eingang (auch mit krummen Blockgrößen)
    {
        auto x = mix.mix;
        run (dsp, x, neutral(), 333);
        bool exact = true;
        for (int ch = 0; ch < 2 && exact; ++ch)
            for (int i = lat; i < x.getNumSamples(); ++i)
                if (x.getSample (ch, i) != mix.mix.getSample (ch, i - lat)) { exact = false; break; }
        r.check (exact, "Neutralstellung: Ausgang bitgenau = Eingang, verzögert um die Latenz");
    }

    // Rekonstruktion bei aktiven, aber flachen Stems (alle Stems laufen durch die Filter, Solo auf allen)
    {
        dsp.reset();
        auto s = neutral();
        for (auto& st : s.stems) st.solo = true;
        auto x = mix.mix;
        run (dsp, x, s);
        double err = 0.0, ref = 0.0;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = lat; i < x.getNumSamples(); ++i)
            {
                const double d = x.getSample (ch, i) - mix.mix.getSample (ch, i - lat);
                err += d * d;
                ref += juce::square ((double) mix.mix.getSample (ch, i - lat));
            }
        const double db = 10.0 * std::log10 (err / ref + 1.0e-30);
        r.check (db < -100.0, "alle Stems solo, EQ flach: Summe = Original (Fehler " + pbtest::fmt ((float) db, 1) + " dB)");
    }

    // Latenz mit Impuls
    {
        dsp.reset();
        auto x = pbtest::impulse (lat + 4096, 100);
        run (dsp, x, neutral());
        r.check (pbtest::indexOfPeak (x) == 100 + lat, "Impuls kommt nach genau " + juce::String (lat) + " Samples");
    }

    // Kurve: Formel = Filter (Glocke +6 dB bei 1 kHz, Shelf -6 dB bei 100 Hz)
    {
        StemEqDsp::StemSettings st;
        for (int b = 0; b < StemEqDsp::numBands; ++b)
            st.bands[(size_t) b] = { StemEqDsp::defaultFreq (b), 0.0f, StemEqDsp::defaultQ (b) };
        st.bands[2] = { 1000.0f, 6.0f, 1.0f };
        st.bands[0] = { 100.0f, -6.0f, 0.71f };
        r.check (pbtest::near ((float) StemEqDsp::responseDb (st, 1000.0, sr), 6.0f, 0.05f), "Glocke: +6 dB bei 1 kHz");
        r.check (pbtest::near ((float) StemEqDsp::responseDb (st, 20.0, sr), -6.0f, 0.3f), "Low-Shelf: -6 dB bei 20 Hz");
        r.check (pbtest::near ((float) StemEqDsp::responseDb (st, 15000.0, sr), 0.0f, 0.2f), "oben unbeeinflusst");
    }

    // Filtertyp je Band: Standard = bisheriger fester Typ (alte Projekte und Presets klingen gleich), Formeln der Typen
    {
        using T = StemEqDsp::Type;
        StemEqDsp::StemSettings st;
        bool defaultsOld = true;
        for (int b = 0; b < StemEqDsp::numBands; ++b)
            defaultsOld = defaultsOld && st.types[(size_t) b] == StemEqDsp::defaultType (b);
        r.check (defaultsOld, "Typ-Standard: Low-Shelf, drei Glocken, High-Shelf wie vorher");
        r.check (StemEqDsp::defaultType (0) == T::lowShelf && StemEqDsp::defaultType (2) == T::bell && StemEqDsp::defaultType (4) == T::highShelf,
                 "Standard-Typen der Bänder 1, 3, 5");
        r.check (st.isFlat(), "Standard mit 0 dB: ohne Wirkung (bitgenau-Pfad)");

        const auto one = [] (T type, float hz, float gainDb, float q)
        {
            StemEqDsp::StemSettings s;
            for (int b = 0; b < StemEqDsp::numBands; ++b)
                s.bands[(size_t) b] = { StemEqDsp::defaultFreq (b), 0.0f, StemEqDsp::defaultQ (b) };
            s.bands[2] = { hz, gainDb, q };
            s.types[2] = type;
            return s;
        };
        const auto db = [] (const StemEqDsp::StemSettings& s, double hz) { return (float) StemEqDsp::responseDb (s, hz, sr); };

        const auto lp = one (T::lowPass, 1000.0f, 0.0f, 0.707f);
        r.check (! lp.isFlat(), "Tiefpass wirkt auch mit Gain 0");
        r.check (pbtest::near (db (lp, 100.0), 0.0f, 0.1f) && pbtest::near (db (lp, 1000.0), -3.0f, 0.2f) && db (lp, 8000.0) < -30.0f,
                 "Tiefpass 1 kHz: 0 dB unten, -3 dB bei 1 kHz, < -30 dB bei 8 kHz");
        const auto hp = one (T::highPass, 1000.0f, 0.0f, 0.707f);
        r.check (pbtest::near (db (hp, 10000.0), 0.0f, 0.1f) && pbtest::near (db (hp, 1000.0), -3.0f, 0.2f) && db (hp, 125.0) < -30.0f,
                 "Hochpass 1 kHz: 0 dB oben, -3 dB bei 1 kHz, < -30 dB bei 125 Hz");
        const auto bp = one (T::bandPass, 1000.0f, 0.0f, 2.0f);
        r.check (pbtest::near (db (bp, 1000.0), 0.0f, 0.1f) && db (bp, 100.0) < -20.0f && db (bp, 10000.0) < -20.0f,
                 "Bandpass 1 kHz: 0 dB in der Mitte, außen < -20 dB");
        const auto no = one (T::notch, 1000.0f, 0.0f, 2.0f);
        r.check (db (no, 1000.0) < -40.0f && pbtest::near (db (no, 100.0), 0.0f, 0.1f), "Bandsperre 1 kHz: < -40 dB in der Mitte, außen 0 dB");
        const auto ls = one (T::lowShelf, 1000.0f, 6.0f, 0.71f);
        r.check (pbtest::near (db (ls, 20.0), 6.0f, 0.2f) && pbtest::near (db (ls, 15000.0), 0.0f, 0.2f), "Low-Shelf auf Band 3: +6 dB unten");
    }

    // Typ wirkt im DSP: Hochpass 200 Hz im Bass-Stem nimmt den Bass-Grundton (55 Hz) deutlich weg
    {
        const double bassHz = 55.0;
        dsp.reset();
        auto ref = mix.mix;
        run (dsp, ref, neutral());
        const float before = levelAt (ref, bassHz, from);
        auto s = neutral();
        s.stems[1].bands[0] = { 200.0f, 0.0f, 0.707f };
        s.stems[1].types[0] = StemEqDsp::Type::highPass;
        dsp.reset();
        auto x = mix.mix;
        run (dsp, x, s);
        r.check (pbtest::allFinite (x), "Hochpass: keine NaN/Inf");
        const float cut = levelAt (x, bassHz, from) - before;
        std::printf ("    55 Hz: Bass-Hochpass 200 Hz -> %+.2f dB\n", cut);
        r.check (cut < -10.0f, "Bass-Hochpass 200 Hz senkt den Bass-Grundton deutlich (" + pbtest::fmt (cut) + " dB)");
    }

    // Wirkung pro Stem: Pegel -12 dB, als Projektion auf die bekannten Quellen
    for (int stem = 0; stem < 4; ++stem)
    {
        dsp.reset();
        auto s = neutral();
        s.stems[(size_t) stem].levelDb = -12.0f;
        auto x = mix.mix;
        run (dsp, x, s);
        r.check (pbtest::allFinite (x), "keine NaN/Inf");
        const auto a = testmix::project (mix, x, lat, from);
        std::printf ("    %-7s -12 dB:  %s\n", stemNames[stem], fmtArr (a).toRawUTF8());
        double others = 0.0;
        for (int j = 0; j < 4; ++j) if (j != stem) others = juce::jmax (others, std::abs (a[(size_t) j] - 1.0));
        r.check (a[(size_t) stem] < 0.6, juce::String (stemNames[stem]) + " -12 dB: eigene Quelle deutlich leiser (" + juce::String (a[(size_t) stem], 2) + ")");
        r.check (others < 0.5, juce::String (stemNames[stem]) + " -12 dB: andere Quellen bleiben weitgehend (größte Abweichung " + juce::String (others, 2) + ")");
    }

    // EQ wirkt auf den richtigen Stem: Bass-Shelf hebt den Bass-Grundton, Gesangs-Shelf an derselben Stelle kaum
    {
        const double bassHz = 55.0;   // Grundton der ersten Bass-Note (0..1,5 s); gemessen wird über die ganze Länge
        dsp.reset();
        auto ref = mix.mix;
        run (dsp, ref, neutral());
        const float before = levelAt (ref, bassHz, from);

        auto s = neutral();
        s.stems[1].bands[0] = { 120.0f, 6.0f, 0.71f };
        dsp.reset();
        auto x = mix.mix;
        run (dsp, x, s);
        const float bassBoost = levelAt (x, bassHz, from) - before;

        s = neutral();
        s.stems[0].bands[0] = { 120.0f, 6.0f, 0.71f };
        dsp.reset();
        auto y = mix.mix;
        run (dsp, y, s);
        const float vocalBoost = levelAt (y, bassHz, from) - before;
        std::printf ("    55 Hz: Bass-Shelf +6 dB -> %+.2f dB, Gesangs-Shelf +6 dB -> %+.2f dB\n", bassBoost, vocalBoost);
        r.check (bassBoost > 4.0f, "Bass-Shelf +6 dB hebt den Bass (" + pbtest::fmt (bassBoost) + " dB)");
        r.check (std::abs (vocalBoost) < 1.0f, "Gesangs-Shelf bei 120 Hz lässt den Bass fast unberührt (" + pbtest::fmt (vocalBoost) + " dB)");
    }
    {
        // Gesangs-Glocke bei 1,2 kHz: Pad (Rest) bei 1176 Hz (3. Oberton von 392 Hz) bleibt weitgehend
        dsp.reset();
        auto ref = mix.mix;
        run (dsp, ref, neutral());
        auto s = neutral();
        s.stems[0].bands[2] = { 1200.0f, 9.0f, 0.7f };
        dsp.reset();
        auto x = mix.mix;
        run (dsp, x, s);
        const auto a = testmix::project (mix, x, lat, from);
        std::printf ("    Gesang +9 dB bei 1,2 kHz: %s\n", fmtArr (a).toRawUTF8());
        r.check (a[0] > 1.3 && std::abs (a[1] - 1.0) < 0.1 && std::abs (a[2] - 1.0) < 0.25,
                 "Gesangs-EQ hebt den Gesang, Bass und Drums bleiben (" + juce::String (a[0], 2) + ")");
    }

    // Solo Gesang
    {
        dsp.reset();
        auto s = neutral();
        s.stems[0].solo = true;
        auto x = mix.mix;
        run (dsp, x, s);
        const auto a = testmix::project (mix, x, lat, from);
        std::printf ("    Solo Gesang:      %s\n", fmtArr (a).toRawUTF8());
        r.check (a[0] > 0.6 && a[1] < 0.2 && a[3] < 0.45, "Solo Gesang: Gesang bleibt, Bass und Pad weitgehend weg");
    }

    // Analyzer: Bass-Stem zeigt bei 55 Hz deutlich mehr als bei 5 kHz
    {
        dsp.reset();
        auto s = neutral();
        s.analyse = 1;
        auto x = mix.mix;
        run (dsp, x, s);
        int p55 = 0, p5k = 0;
        for (int p = 0; p < StemEqDsp::specPoints; ++p)
        {
            if (std::abs (StemEqDsp::specPointHz (p) - 55.0f) < std::abs (StemEqDsp::specPointHz (p55) - 55.0f)) p55 = p;
            if (std::abs (StemEqDsp::specPointHz (p) - 5000.0f) < std::abs (StemEqDsp::specPointHz (p5k) - 5000.0f)) p5k = p;
        }
        const float lo = dsp.meter.spectrum[(size_t) p55].load(), hi = dsp.meter.spectrum[(size_t) p5k].load();
        r.check (lo > hi + 30.0f, "Analyzer zeigt den gewählten Stem (Bass: 55 Hz " + pbtest::fmt (lo, 0) + " dB, 5 kHz " + pbtest::fmt (hi, 0) + " dB)");
    }

    // Stille bleibt Stille, auch verstellt
    {
        dsp.reset();
        auto s = neutral();
        for (auto& st : s.stems) { st.bands[2].gainDb = 12.0f; st.levelDb = 6.0f; }
        auto x = pbtest::silence (1.0, sr);
        run (dsp, x, s);
        r.check (pbtest::peak (x) < 1.0e-7f, "Stille bleibt still");
    }

    // keine NaN/Inf: Rauschen, DC, laut, extreme Einstellungen, Blockgrößen 1/77/4096
    {
        dsp.reset();
        auto s = neutral();
        for (auto& st : s.stems)
            for (int b = 0; b < StemEqDsp::numBands; ++b)
                st.bands[(size_t) b] = { b % 2 == 0 ? 20.0f : 20000.0f, b % 2 == 0 ? 12.0f : -12.0f, b % 2 == 0 ? 0.1f : 18.0f };
        s.sharpness = 1.0f;
        auto n = pbtest::noise (2.0, sr, 1.0f);
        run (dsp, n, s, 1);
        auto dc = pbtest::silence (1.0, sr);
        for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < dc.getNumSamples(); ++i) dc.setSample (ch, i, 1.0f);
        run (dsp, dc, s, 4096);
        auto loud = pbtest::sine (60.0, 1.0, sr, 30.0f);
        run (dsp, loud, s, 77);
        r.check (pbtest::allFinite (n) && pbtest::allFinite (dc) && pbtest::allFinite (loud), "Rauschen, DC, +30 dB, Extremwerte: keine NaN/Inf");
    }

    // keine Knackser: Gain-Sprung mitten im Signal gleitet
    {
        dsp.reset();
        auto x = pbtest::sine (110.0, 2.0, sr, 0.5f);
        auto s = neutral();
        const int half = x.getNumSamples() / 2;
        juce::AudioBuffer<float> a (x.getArrayOfWritePointers(), 2, 0, half), b (x.getArrayOfWritePointers(), 2, half, x.getNumSamples() - half);
        run (dsp, a, s);
        s.stems[1].bands[0] = { 150.0f, 12.0f, 0.71f };
        s.stems[1].solo = true;
        run (dsp, b, s);
        const float step = pbtest::maxStep (x);
        r.check (step < 0.05f, "Gain und Solo gleiten (größter Sprung " + pbtest::fmt (step, 4) + ")");
    }

    // Mono
    {
        StemEqDsp mono;
        mono.prepare (sr, 512, 1);
        auto x = pbtest::sine (440.0, 1.0, sr, 0.5f, 1);
        const auto orig = x;
        run (mono, x, neutral());
        bool exact = true;
        for (int i = mono.getLatency(); i < x.getNumSamples(); ++i)
            exact = exact && x.getSample (0, i) == orig.getSample (0, i - mono.getLatency());
        r.check (exact, "Mono: Neutralstellung bitgenau");
    }

    // 96 kHz
    {
        StemEqDsp hi;
        hi.prepare (96000.0, 512, 2);
        r.check (hi.getLatency() == 8191, "96 kHz: Latenz 8191 Samples (85 ms)");
    }

    // CPU: 10 s Stereo bei 48 kHz, Blockgröße 256, alle vier Stems mit EQ
    {
        dsp.reset();
        auto s = neutral();
        for (auto& st : s.stems) { st.bands[1].gainDb = 3.0f; st.bands[3].gainDb = -2.0f; st.levelDb = 1.0f; }
        auto x = pbtest::noise (10.0, sr, 0.3f);
        const auto t0 = std::chrono::steady_clock::now();
        run (dsp, x, s, 256);
        const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        const double load = 100.0 * secs / 10.0;
        std::printf ("    CPU: %.2f %% eines Kerns (10 s Audio in %.3f s)\n", load, secs);
        r.check (load < 25.0, "CPU-Last vernünftig (" + juce::String (load, 2) + " % eines Kerns)");
    }

    return r.finish();
}
