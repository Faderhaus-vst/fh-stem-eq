#include "StemEqDsp.h"

using namespace juce;

namespace
{
    constexpr float defaultFreqs[] = { 80.0f, 250.0f, 1000.0f, 4000.0f, 12000.0f };
    constexpr int coeffInterval = 16;
}

StemEqDsp::StemEqDsp() = default;

float StemEqDsp::defaultFreq (int band) noexcept { return defaultFreqs[jlimit (0, numBands - 1, band)]; }
float StemEqDsp::defaultQ (int band) noexcept    { return defaultType (band) == Type::bell ? 1.0f : 0.71f; }

float StemEqDsp::specPointHz (int point) noexcept
{
    return 20.0f * std::pow (1000.0f, (float) point / (float) (specPoints - 1));
}

//==============================================================================
void StemEqDsp::Biquad::set (Type type, double hz, double gainDb, double q, double sr) noexcept
{
    // RBJ-Kochbuch; Shelf mit Q statt Steilheit
    const double A = std::pow (10.0, gainDb / 40.0);
    const double w0 = MathConstants<double>::twoPi * jlimit (10.0, sr * 0.49, hz) / sr;
    const double cw = std::cos (w0), sw = std::sin (w0);
    const double alpha = sw / (2.0 * jmax (0.05, q));
    double B0, B1, B2, A0, A1, A2;
    switch (type)
    {
        case Type::lowPass:
            B0 = (1.0 - cw) * 0.5; B1 = 1.0 - cw; B2 = (1.0 - cw) * 0.5;
            A0 = 1.0 + alpha;      A1 = -2.0 * cw; A2 = 1.0 - alpha;
            break;
        case Type::highPass:
            B0 = (1.0 + cw) * 0.5; B1 = -(1.0 + cw); B2 = (1.0 + cw) * 0.5;
            A0 = 1.0 + alpha;      A1 = -2.0 * cw;  A2 = 1.0 - alpha;
            break;
        case Type::bandPass:   // Spitze 0 dB
            B0 = alpha;       B1 = 0.0;       B2 = -alpha;
            A0 = 1.0 + alpha; A1 = -2.0 * cw; A2 = 1.0 - alpha;
            break;
        case Type::notch:
            B0 = 1.0;         B1 = -2.0 * cw; B2 = 1.0;
            A0 = 1.0 + alpha; A1 = -2.0 * cw; A2 = 1.0 - alpha;
            break;
        case Type::bell:
            B0 = 1.0 + alpha * A; B1 = -2.0 * cw; B2 = 1.0 - alpha * A;
            A0 = 1.0 + alpha / A; A1 = -2.0 * cw; A2 = 1.0 - alpha / A;
            break;
        case Type::lowShelf:
        {
            const double s = 2.0 * std::sqrt (A) * alpha;
            B0 = A * ((A + 1) - (A - 1) * cw + s); B1 = 2 * A * ((A - 1) - (A + 1) * cw); B2 = A * ((A + 1) - (A - 1) * cw - s);
            A0 = (A + 1) + (A - 1) * cw + s;       A1 = -2 * ((A - 1) + (A + 1) * cw);    A2 = (A + 1) + (A - 1) * cw - s;
            break;
        }
        case Type::highShelf:
        default:
        {
            const double s = 2.0 * std::sqrt (A) * alpha;
            B0 = A * ((A + 1) + (A - 1) * cw + s); B1 = -2 * A * ((A - 1) + (A + 1) * cw); B2 = A * ((A + 1) + (A - 1) * cw - s);
            A0 = (A + 1) - (A - 1) * cw + s;       A1 = 2 * ((A - 1) - (A + 1) * cw);      A2 = (A + 1) - (A - 1) * cw - s;
            break;
        }
    }
    b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0;
}

std::complex<double> StemEqDsp::Biquad::response (double hz, double sr) const noexcept
{
    const double w = MathConstants<double>::twoPi * hz / sr;
    const std::complex<double> z1c = std::polar (1.0, -w), z2c = std::polar (1.0, -2.0 * w);
    return (b0 + b1 * z1c + b2 * z2c) / (1.0 + a1 * z1c + a2 * z2c);
}

double StemEqDsp::responseDb (const StemSettings& s, double hz, double sr)
{
    double db = s.levelDb;
    for (int b = 0; b < numBands; ++b)
    {
        const auto& band = s.bands[(size_t) b];
        if (! s.bandActive (b))
            continue;
        Biquad f;
        f.set (s.types[(size_t) b], band.freqHz, band.gainDb, band.q, sr);
        db += 20.0 * std::log10 (jmax (1.0e-12, std::abs (f.response (hz, sr))));
    }
    return db;
}

//==============================================================================
void StemEqDsp::prepare (double sr, int maxBlockSize, int numChannels)
{
    sampleRate = sr;
    channels = jlimit (1, 2, numChannels);
    maxBlock = jlimit (1, 1024, maxBlockSize);
    separator.prepare (sr, maxBlock, channels);
    for (auto& b : stemBuf)
        b.setSize (channels, maxBlock);
    delayed.setSize (channels, maxBlock);
    eqOut.setSize (channels, maxBlock);
    for (auto& st : state)
    {
        for (int b = 0; b < numBands; ++b)
        {
            st.freq[(size_t) b].reset (sr, 0.03);
            st.q[(size_t) b].reset (sr, 0.03);
            st.gain[(size_t) b].reset (sr, 0.03);
        }
        st.level.reset (sr, 0.03);
        st.weight.reset (sr, 0.03);
    }
    outGain.reset (sr, 0.03);

    analyserFifo.assign ((size_t) analyserSize, 0.0f);
    analyserWork.assign ((size_t) analyserSize * 2, 0.0f);
    analyserWindow.resize ((size_t) analyserSize);
    for (int i = 0; i < analyserSize; ++i)
        analyserWindow[(size_t) i] = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * (float) i / (float) analyserSize);
    specSmooth.assign ((size_t) specPoints, -120.0f);
    levelCoeff = std::exp (-1.0 / (0.3 * sr));
    reset();
}

void StemEqDsp::reset()
{
    separator.reset();
    for (auto& st : state)
    {
        for (auto& f : st.filters)
            f.clear();
        st.wasActive = false;
    }
    fresh = true;
    analyserPos = 0;
    std::fill (analyserFifo.begin(), analyserFifo.end(), 0.0f);
    std::fill (specSmooth.begin(), specSmooth.end(), -120.0f);
    levelEnergy.fill (0.0);
    for (auto& v : meter.spectrum)
        v.store (-120.0f);
}

void StemEqDsp::process (AudioBuffer<float>& buffer, const Settings& s)
{
    ScopedNoDenormals noDenormals;
    bool anySolo = false;
    for (auto& st : s.stems)
        anySolo = anySolo || st.solo;

    for (int i = 0; i < numStems; ++i)
    {
        auto& st = state[(size_t) i];
        const auto& set = s.stems[(size_t) i];
        for (int b = 0; b < numBands; ++b)
        {
            const auto& band = set.bands[(size_t) b];
            st.freq[(size_t) b].setTargetValue (jlimit (20.0f, 20000.0f, band.freqHz));
            st.q[(size_t) b].setTargetValue (jlimit (0.1f, 18.0f, band.q));
            st.gain[(size_t) b].setTargetValue (band.gainDb);
            st.type[(size_t) b] = set.types[(size_t) b];
        }
        st.level.setTargetValue (Decibels::decibelsToGain (set.levelDb, -100.0f));
        st.weight.setTargetValue (anySolo && ! set.solo ? 0.0f : 1.0f);
        if (fresh)
        {
            for (int b = 0; b < numBands; ++b)
            {
                st.freq[(size_t) b].setCurrentAndTargetValue (st.freq[(size_t) b].getTargetValue());
                st.q[(size_t) b].setCurrentAndTargetValue (st.q[(size_t) b].getTargetValue());
                st.gain[(size_t) b].setCurrentAndTargetValue (st.gain[(size_t) b].getTargetValue());
            }
            st.level.setCurrentAndTargetValue (st.level.getTargetValue());
            st.weight.setCurrentAndTargetValue (st.weight.getTargetValue());
        }
    }
    outGain.setTargetValue (Decibels::decibelsToGain (s.outputDb, -100.0f));
    if (fresh)
        outGain.setCurrentAndTargetValue (outGain.getTargetValue());
    fresh = false;
    options = { s.sharpness, s.bassHz };
    if (s.analyse != analysedStem)
    {
        analysedStem = jlimit (0, numStems - 1, s.analyse);
        std::fill (specSmooth.begin(), specSmooth.end(), -120.0f);
    }
    meter.analysed.store (analysedStem, std::memory_order_relaxed);

    for (int start = 0; start < buffer.getNumSamples(); start += maxBlock)
        processChunk (buffer, start, jmin (maxBlock, buffer.getNumSamples() - start));
}

void StemEqDsp::processChunk (AudioBuffer<float>& buffer, int start, int n)
{
    const int numCh = jlimit (1, channels, buffer.getNumChannels());
    const float* in[2] = { buffer.getReadPointer (0, start), buffer.getReadPointer (numCh - 1, start) };
    float* stemPtr[numStems][2];
    float* const* stemOut[numStems];
    for (int st = 0; st < numStems; ++st)
    {
        for (int ch = 0; ch < 2; ++ch)
            stemPtr[st][ch] = stemBuf[(size_t) st].getWritePointer (jmin (ch, channels - 1));
        stemOut[st] = stemPtr[st];
    }
    float* delPtr[2] = { delayed.getWritePointer (0), delayed.getWritePointer (channels - 1) };
    separator.process (in, numCh, n, stemOut, delPtr, options);

    float* out[2] = { buffer.getWritePointer (0, start), buffer.getWritePointer (numCh - 1, start) };
    for (int ch = 0; ch < numCh; ++ch)
        FloatVectorOperations::copy (out[ch], delPtr[ch], n);

    float* eq[2] = { eqOut.getWritePointer (0), eqOut.getWritePointer (channels - 1) };
    bool analysedDone = false;

    for (int s = 0; s < numStems; ++s)
    {
        auto& st = state[(size_t) s];
        bool eqActive = st.level.isSmoothing() || st.level.getTargetValue() != 1.0f;
        for (int b = 0; b < numBands; ++b)
            eqActive = eqActive || ! hasGain (st.type[(size_t) b])
                       || st.gain[(size_t) b].isSmoothing() || st.gain[(size_t) b].getTargetValue() != 0.0f;
        const bool active = eqActive || st.weight.isSmoothing() || st.weight.getTargetValue() != 1.0f;

        if (! active)
        {
            st.wasActive = false;
            if (s == analysedStem)
            {
                for (int ch = 0; ch < numCh; ++ch)
                    FloatVectorOperations::copy (eq[ch], stemPtr[s][ch], n);
                analysedDone = true;
            }
            continue;
        }
        if (! st.wasActive)
            for (auto& f : st.filters)
                f.clear();
        st.wasActive = true;

        for (int i0 = 0; i0 < n; i0 += coeffInterval)
        {
            const int len = jmin (coeffInterval, n - i0);
            for (int b = 0; b < numBands; ++b)
            {
                const float f = st.freq[(size_t) b].getNextValue(), q = st.q[(size_t) b].getNextValue(), g = st.gain[(size_t) b].getNextValue();
                st.freq[(size_t) b].skip (len - 1);
                st.q[(size_t) b].skip (len - 1);
                st.gain[(size_t) b].skip (len - 1);
                st.filters[(size_t) b].set (st.type[(size_t) b], f, g, q, sampleRate);
            }
            for (int i = i0; i < i0 + len; ++i)
            {
                const float lvl = st.level.getNextValue(), w = st.weight.getNextValue();
                for (int ch = 0; ch < numCh; ++ch)
                {
                    const float x = stemPtr[s][ch][i];
                    double y = x;
                    for (int b = 0; b < numBands; ++b)
                        y = st.filters[(size_t) b].process (ch, y);
                    const float yl = (float) y * lvl;
                    if (s == analysedStem)
                        eq[ch][i] = yl;
                    out[ch][i] += w * yl - x;
                }
            }
        }
        if (s == analysedStem)
            analysedDone = true;
    }
    if (analysedDone)
        analyse (eq, numCh, n);   // Analyzer: gewählter Stem nach EQ und Pegel (vor Solo)

    // Pegel je Stem (für die Anzeige)
    const double a = std::pow (levelCoeff, (double) n);
    for (int s = 0; s < numStems; ++s)
    {
        double e = 0.0;
        for (int ch = 0; ch < numCh; ++ch)
            for (int i = 0; i < n; ++i)
                e += (double) stemPtr[s][ch][i] * stemPtr[s][ch][i];
        levelEnergy[(size_t) s] = a * levelEnergy[(size_t) s] + (1.0 - a) * e / (n * numCh);
        meter.levelDb[(size_t) s].store ((float) (10.0 * std::log10 (levelEnergy[(size_t) s] + 1.0e-12)), std::memory_order_relaxed);
    }

    // Ausgang
    if (outGain.isSmoothing() || outGain.getTargetValue() != 1.0f)
        for (int i = 0; i < n; ++i)
        {
            const float g = outGain.getNextValue();
            for (int ch = 0; ch < numCh; ++ch)
                out[ch][i] *= g;
        }
}

void StemEqDsp::analyse (const float* const* x, int numCh, int n)
{
    const float scale = 1.0f / (float) numCh;
    for (int i = 0; i < n; ++i)
    {
        float v = x[0][i];
        if (numCh > 1)
            v += x[1][i];
        analyserFifo[(size_t) analyserPos] = v * scale;
        if (++analyserPos < analyserSize)
            continue;

        // voller Rahmen: Hann, FFT, auf die Anzeigepunkte verteilen; dann halben Rahmen weiterschieben
        for (int k = 0; k < analyserSize; ++k)
            analyserWork[(size_t) k] = analyserFifo[(size_t) k] * analyserWindow[(size_t) k];
        std::fill (analyserWork.begin() + analyserSize, analyserWork.end(), 0.0f);
        analyserFft.performFrequencyOnlyForwardTransform (analyserWork.data(), true);
        const float norm = 4.0f / (float) analyserSize;   // Sinus Amplitude 1 -> 0 dB (Hann: Summe = N/2)
        const float binHz = (float) (sampleRate / analyserSize);
        for (int p = 0; p < specPoints; ++p)
        {
            const float f0 = specPointHz (jmax (0, p - 1)), f1 = specPointHz (jmin (specPoints - 1, p + 1));
            int k0 = jmax (1, (int) std::floor (0.5f * (f0 + specPointHz (p)) / binHz));
            int k1 = jmin (analyserSize / 2, (int) std::ceil (0.5f * (f1 + specPointHz (p)) / binHz));
            float m = 0.0f;
            if (k1 - k0 >= 2)
            {
                for (int k = k0; k <= k1; ++k)
                    m = jmax (m, analyserWork[(size_t) k]);
            }
            else
            {
                // im Bass liegen mehrere Anzeigepunkte in einem Bin: zwischen den Bins interpolieren statt Treppen
                const float pos = specPointHz (p) / binHz;
                const int k = jlimit (0, analyserSize / 2 - 1, (int) pos);
                const float frac = jlimit (0.0f, 1.0f, pos - (float) k);
                m = analyserWork[(size_t) k] + frac * (analyserWork[(size_t) (k + 1)] - analyserWork[(size_t) k]);
            }
            const float db = Decibels::gainToDecibels (m * norm, -120.0f);
            auto& sm = specSmooth[(size_t) p];
            sm = db > sm ? 0.5f * sm + 0.5f * db : jmax (db, sm - 1.5f);
            meter.spectrum[(size_t) p].store (sm, std::memory_order_relaxed);
        }
        std::copy (analyserFifo.begin() + analyserSize / 2, analyserFifo.end(), analyserFifo.begin());
        analyserPos = analyserSize / 2;
    }
}
