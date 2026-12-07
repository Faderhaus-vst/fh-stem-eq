#pragma once

// Künstlicher Mix mit bekannten Quellen für die Messtests von PB Rebalance und PB Stem EQ (gleiche Datei in beiden).
// Gesang (mittig, Grundton mit Vibrato, Formanten), Bass (mittig, tiefe gehaltene Töne), Drums (Kick, Snare,
// Hi-Hat) und Rest (breiter Akkord-Pad, links und rechts leicht verstimmt). Dazu eine Projektion:
// "wie viel von Quelle j steckt in Signal y" (kleinste Quadrate über alle vier Quellen gleichzeitig).

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <cmath>

namespace testmix
{
    using Buffer = juce::AudioBuffer<float>;
    constexpr int numSources = 4;   // 0 Gesang, 1 Bass, 2 Drums, 3 Rest (wie stems::Stem)

    struct Mix
    {
        std::array<Buffer, numSources> sources;
        Buffer mix;
    };

    inline Mix make (double sr, double seconds, int seed = 7)
    {
        constexpr double twoPi = juce::MathConstants<double>::twoPi;
        const int n = (int) (sr * seconds);
        Mix m;
        for (auto& b : m.sources)
        {
            b.setSize (2, n);
            b.clear();
        }
        juce::Random rng (seed);

        // Gesang: Töne je 0,75 s, Vibrato 5,5 Hz ±1,5 %, Obertöne mit Formant-Hülle (700, 1200, 2600 Hz)
        {
            const double notes[] = { 220.0, 246.9, 261.6, 293.7, 261.6, 196.0, 220.0, 246.9 };
            double phase = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const double t = i / sr;
                const int note = (int) (t / 0.75) % 8;
                const double inNote = std::fmod (t, 0.75);
                const double f0 = notes[note] * (1.0 + 0.015 * std::sin (twoPi * 5.5 * t));
                phase += twoPi * f0 / sr;
                const double env = std::min (1.0, inNote / 0.04) * std::min (1.0, (0.75 - inNote) / 0.05);
                double y = 0.0;
                for (int h = 1; h <= 30 && h * f0 < 9000.0; ++h)
                {
                    const double f = h * f0;
                    const auto formant = [f] (double c, double bw) { const double d = (f - c) / bw; return std::exp (-0.5 * d * d); };
                    const double a = 0.25 + formant (700.0, 250.0) + 0.7 * formant (1200.0, 300.0) + 0.4 * formant (2600.0, 400.0);
                    y += a / h * std::sin (h * phase);
                }
                const float v = (float) (0.12 * env * y);
                m.sources[0].setSample (0, i, v);
                m.sources[0].setSample (1, i, v);
            }
        }

        // Bass: gehaltene Töne mit 2. und 3. Oberton
        {
            const double notes[] = { 55.0, 55.0, 65.4, 73.4, 49.0, 49.0, 55.0, 61.7 };
            double phase = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const double t = i / sr;
                const int note = (int) (t / 0.75) % 8;
                const double inNote = std::fmod (t, 0.75);
                phase += twoPi * notes[note] / sr;
                const double env = std::min (1.0, inNote / 0.015) * std::min (1.0, (0.75 - inNote) / 0.02);
                const float v = (float) (0.3 * env * (std::sin (phase) + 0.35 * std::sin (2 * phase) + 0.12 * std::sin (3 * phase)));
                m.sources[1].setSample (0, i, v);
                m.sources[1].setSample (1, i, v);
            }
        }

        // Drums: Kick auf jeder Viertel (0,5 s), Snare auf 2 und 4, Hi-Hat auf Achteln (leicht verteilt)
        {
            double kickPhase = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const double t = i / sr;
                const double tk = std::fmod (t, 0.5);
                if (tk < 1.0 / sr)
                    kickPhase = 0.0;
                kickPhase += twoPi * (50.0 + 90.0 * std::exp (-tk * 30.0)) / sr;
                const double kick = 0.55 * std::exp (-tk * 18.0) * std::sin (kickPhase);

                const double ts = std::fmod (t + 0.5, 1.0);   // Snare bei 0,5 s, 1,5 s ...
                const double noiseC = rng.nextFloat() * 2.0 - 1.0;
                const double snare = ts < 0.3 ? 0.22 * std::exp (-ts * 28.0) * (noiseC + 0.6 * std::sin (twoPi * 190.0 * ts)) : 0.0;

                const double th = std::fmod (t, 0.25);
                const double hatL = rng.nextFloat() * 2.0 - 1.0, hatR = rng.nextFloat() * 2.0 - 1.0;
                const double hatEnv = 0.05 * std::exp (-th * 90.0);
                m.sources[2].setSample (0, i, (float) (kick + snare + hatEnv * (0.7 * hatL + 0.3 * hatR)));
                m.sources[2].setSample (1, i, (float) (kick + snare + hatEnv * (0.3 * hatL + 0.7 * hatR)));
            }
        }

        // Rest: breiter Pad-Akkord (G-Dur), links und rechts gegeneinander verstimmt und in der Phase versetzt
        {
            const double chord[] = { 392.0, 493.9, 587.3, 784.0 };
            for (int ch = 0; ch < 2; ++ch)
            {
                const double detune = ch == 0 ? 1.004 : 0.996;
                for (int i = 0; i < n; ++i)
                {
                    const double t = i / sr;
                    double y = 0.0;
                    for (int k = 0; k < 4; ++k)
                        for (int h = 1; h <= 6; ++h)
                            y += std::sin (twoPi * chord[k] * detune * h * t + (ch == 0 ? 0.0 : 1.7 * h + k)) / (h * 1.5);
                    const double swell = 0.7 + 0.3 * std::sin (twoPi * 0.3 * t);
                    m.sources[3].setSample (ch, i, (float) (0.03 * swell * y));
                }
            }
        }

        m.mix.setSize (2, n);
        m.mix.clear();
        for (auto& b : m.sources)
            for (int ch = 0; ch < 2; ++ch)
                m.mix.addFrom (ch, 0, b, ch, 0, n);
        return m;
    }

    /** Koeffizienten a_j mit y ≈ Σ a_j · Quelle_j (Quellen um 'latency' verzögert), gemessen ab 'from' (Samples
        im Ausgang) bis zum Ende, beide Kanäle. 1 = Quelle unverändert enthalten, 0 = ganz weg. */
    inline std::array<double, numSources> project (const Mix& m, const Buffer& y, int latency, int from)
    {
        double G[numSources][numSources] {}, b[numSources] {};
        const int n = y.getNumSamples();
        for (int ch = 0; ch < 2; ++ch)
            for (int i = std::max (from, latency); i < n; ++i)
            {
                double s[numSources];
                for (int j = 0; j < numSources; ++j)
                    s[j] = m.sources[(size_t) j].getSample (ch, i - latency);
                const double v = y.getSample (ch, i);
                for (int j = 0; j < numSources; ++j)
                {
                    b[j] += s[j] * v;
                    for (int k = 0; k < numSources; ++k)
                        G[j][k] += s[j] * s[k];
                }
            }
        // Gauß-Elimination
        for (int c = 0; c < numSources; ++c)
        {
            int p = c;
            for (int r = c + 1; r < numSources; ++r)
                if (std::abs (G[r][c]) > std::abs (G[p][c]))
                    p = r;
            for (int k = 0; k < numSources; ++k)
                std::swap (G[c][k], G[p][k]);
            std::swap (b[c], b[p]);
            for (int r = c + 1; r < numSources; ++r)
            {
                const double f = G[r][c] / G[c][c];
                for (int k = c; k < numSources; ++k)
                    G[r][k] -= f * G[c][k];
                b[r] -= f * b[c];
            }
        }
        std::array<double, numSources> a {};
        for (int c = numSources - 1; c >= 0; --c)
        {
            double v = b[c];
            for (int k = c + 1; k < numSources; ++k)
                v -= G[c][k] * a[(size_t) k];
            a[(size_t) c] = v / G[c][c];
        }
        return a;
    }

    /** Energie eines Ausschnitts (alle Kanäle). */
    inline double energyOf (const Buffer& b, int from, int to)
    {
        double e = 0.0;
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (int i = from; i < to; ++i)
                e += (double) b.getSample (ch, i) * b.getSample (ch, i);
        return e;
    }
}
