#pragma once

// FH Stem EQ im Look der FH Profi-Linie (kit/FhPro.h). Vorlage: profi-linie-handoff, Abschnitt "FH Stem EQ",
// mockups/quelle/StemEQ.dc.html (Maße in Design-Pixeln des Inhalts 960 x 520).
//
//   Anzeige   vier Kurven, eine je Stem in Stemfarbe; der gewählte Stem kräftig mit Fläche und nummerierten Punkten
//             (ziehen = Frequenz/Gain, Mausrad = Q, Doppelklick = 0 dB), die anderen blass; Analyzer des gewählten Stems;
//             rechts der Kasten "Stem Level" mit vier Fadern; oben Stem-Kapseln (Parameter "edit") mit S (Solo)
//   Konsole   Band n · Stem, Bandauswahl 1–5, Typ-Symbole, Gain als Ring in Stemfarbe (ohne Gain: Freq), Freq und Q;
//             Separation und Bass up to als Bogenschieber; Fuß Output

#include "FhPro.h"
#include "StemEqDsp.h"
#include "StemEqParams.h"
#include "FhSmooth.h"
#include <functional>
#include <memory>

namespace stemui
{
    namespace pro = pb::pro;
    using Type = StemEqDsp::Type;

    constexpr float plotL = 40.0f, plotR = 752.0f, Z = 170.0f;
    constexpr int numBands = StemEqDsp::numBands;

    inline float xFor (double hz)    { return plotL + (float) (std::log (hz / 20.0) / std::log (1000.0)) * (plotR - plotL); }
    inline double hzFor (float x)    { return 20.0 * std::pow (1000.0, (double) ((x - plotL) / (plotR - plotL))); }
    inline float yFor (float db)     { return Z - db / 12.0f * 110.0f; }
    inline float dbFor (float y)     { return (Z - y) / 110.0f * 12.0f; }

    /** Stemfarben (Mockup): Gesang Orange, Bass = Plugin-Akzent, Drums Rot, Rest Grau. */
    inline pro::Accent stemAccent (int stem)
    {
        static const juce::uint32 dark[] = { 0xfff4b66a, 0xff56cdfd, 0xffff8a7a, 0xffb7bec8 };
        static const juce::uint32 light[] = { 0xff955a10, 0xff1180a5, 0xffb23a2a, 0xff5e656e };
        static const juce::uint32 text[] = { 0xff955a10, 0xff0f7394, 0xffb23a2a, 0xff5e656e };
        const int s = juce::jlimit (0, 3, stem);
        return { juce::Colour (dark[s]), juce::Colour (light[s]), juce::Colour (text[s]) };
    }

    inline juce::Colour stemColour (int stem, bool dark)   { const auto a = stemAccent (stem); return dark ? a.dark : a.light; }

    /** Typen in der Reihenfolge des Mockups (Glocke, Shelves, Pässe, Sperre) mit Index des Typ-Parameters. */
    struct TypeKey { Type type; const char* nameKey; const char* abbrKey; const char* icon; };
    inline const std::array<TypeKey, 7>& typeKeys()
    {
        static const std::array<TypeKey, 7> t { {
            { Type::bell,      "type.bell",      "key.bell",  "M1 9C6 9 7 2 10 2S14 9 19 9" },
            { Type::lowShelf,  "type.lowShelf",  "key.ls",    "M1 3C6 3 7 3 10 6S14 9 19 9" },
            { Type::highShelf, "type.highShelf", "key.hs",    "M1 9C6 9 7 9 10 6S14 3 19 3" },
            { Type::lowPass,   "type.lowPass",   "key.lp",    "M1 3H10C13 3 16 4 19 11" },
            { Type::highPass,  "type.highPass",  "key.hp",    "M1 11C4 4 7 3 10 3H19" },
            { Type::bandPass,  "type.bandPass",  "key.bp",    "M1 11C5 3 8 2 10 2S15 3 19 11" },
            { Type::notch,     "type.notch",     "key.notch", "M1 3H8L10 11L12 3H19" } } };
        return t;
    }

    inline float get (juce::AudioProcessorValueTreeState& p, const juce::String& id)
    {
        auto* v = p.getRawParameterValue (id);
        return v != nullptr ? v->load() : 0.0f;
    }

    inline void setOnce (juce::AudioProcessorValueTreeState& p, const juce::String& id, float plain)
    {
        if (auto* q = p.getParameter (id))
        {
            q->beginChangeGesture();
            q->setValueNotifyingHost (q->convertTo0to1 (plain));
            q->endChangeGesture();
        }
    }

    //==============================================================================
    /** Gemeinsamer Zustand: Parameter, gewählter Stem (Parameter "edit") und gewähltes Band (nur Oberfläche). */
    struct Model
    {
        explicit Model (juce::AudioProcessorValueTreeState& p) : params (p) {}
        juce::AudioProcessorValueTreeState& params;
        int band = 2;

        int stem() const                 { return juce::jlimit (0, 3, juce::roundToInt (get (params, "edit"))); }
        Type type (int s, int b) const   { return (Type) juce::jlimit (0, StemEqDsp::numTypes - 1, juce::roundToInt (get (params, stemeq::typeId (s, b)))); }

        StemEqDsp::StemSettings settings (int s) const
        {
            StemEqDsp::StemSettings st;
            for (int b = 0; b < numBands; ++b)
            {
                st.bands[(size_t) b] = { get (params, stemeq::freqId (s, b)), get (params, stemeq::gainId (s, b)), get (params, stemeq::qId (s, b)) };
                st.types[(size_t) b] = type (s, b);
            }
            st.levelDb = 0.0f;   // die Kurve zeigt nur den EQ, den Pegel zeigt der Fader
            return st;
        }
    };

    //==============================================================================
    /** Anzeige oben (0..308): Stem-Kapseln, Kurven, Punkte, Kasten "Stem Level". */
    class Display : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        Display (Model& m, StemEqDsp::Meter& meterToShow, std::function<double()> sr)
            : model (m), meter (meterToShow), sampleRate (std::move (sr))
        {
            advance (0.0);
            spec.snap();
        }

        /** Je Bild: Spektrum vom DSP holen und weich nachführen. */
        void advance (double dt)
        {
            spec.feed ([this] (int i) { return juce::jmax (-84.0f, meter.spectrum[(size_t) i].load (std::memory_order_relaxed)); }, 1.5f);
            if (dt > 0.0)
                spec.advance (dt, 40.0f, 90.0f);
        }

        std::function<void()> bandChanged;
        static constexpr float height = 308.0f;
        pb::smooth::SmoothValues spec { StemEqDsp::specPoints, -84.0f };

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const bool dark = look.dark;
            const int sel = model.stem();
            const double sr = rate();

            //--- Raster
            static const double gridHz[] = { 50, 100, 200, 500, 1000, 2000, 5000, 10000 };
            static const char* gridText[] = { "50", "100", "200", "500", "1k", "2k", "5k", "10k" };
            const auto sf = pro::font (10.0f, pro::Weight::semiBold, 0.0f, true);
            for (int i = 0; i < 8; ++i)
            {
                g.setColour (T.grid);
                g.fillRect (juce::Rectangle<float> (xFor (gridHz[i]) - 0.5f, 40.0f, 1.0f, 250.0f));
                pro::drawText (g, gridText[i], { xFor (gridHz[i]) + 3.0f, 290.0f, 40.0f, pro::lineHeight (10.0f) }, sf, T.faint,
                               juce::Justification::centredLeft);
            }
            for (int db : { 12, 6, 0, -6, -12 })
            {
                g.setColour (db != 0 ? T.grid : T.grid2);
                g.fillRect (juce::Rectangle<float> (plotL, yFor ((float) db) - 0.5f, plotR - plotL, 1.0f));
                const auto text = db == 0 ? juce::String ("0") : pro::fmt::realMinus ((db > 0 ? "+" : "-") + juce::String (std::abs (db)));
                pro::drawText (g, text, { 0.0f, yFor ((float) db) - 7.0f, 32.0f, pro::lineHeight (10.0f) }, sf, T.faint,
                               juce::Justification::centredRight);
            }

            //--- Analyzer des gewählten Stems (nach dem EQ), blass
            if (meter.analysed.load() == sel)
            {
                std::vector<juce::Point<float>> pts;
                for (int i = 0; i < StemEqDsp::specPoints; ++i)
                {
                    const float hz = StemEqDsp::specPointHz (i);
                    const float db = spec[(size_t) i] + 3.0f * std::log2 (hz / 1000.0f);
                    pts.push_back ({ xFor (hz), juce::jlimit (40.0f, 290.0f, 290.0f - (db + 84.0f) / 84.0f * 230.0f) });
                }
                juce::Path p;
                p.startNewSubPath (pts.front().x, 290.0f);
                pb::smooth::addCurve (p, pts, false);
                p.lineTo (xFor (20000.0), 290.0f);
                p.closeSubPath();
                const auto specC = dark ? juce::Colour (0xff9aa3ae) : juce::Colour (0xff7a818a);
                g.setGradientFill (juce::ColourGradient::vertical (specC.withAlpha (dark ? 0.12f : 0.10f), p.getBounds().getY(),
                                                                   specC.withAlpha (0.0f), 290.0f));
                g.fillPath (p);
            }

            //--- Kurven: andere Stems blass, gewählter kräftig mit Fläche
            for (int pass = 0; pass < 2; ++pass)
                for (int s = 0; s < 4; ++s)
                {
                    if ((pass == 1) != (s == sel))
                        continue;
                    const auto st = model.settings (s);
                    juce::Path curve;
                    for (float x = plotL; x <= plotR + 0.01f; x += 3.0f)
                    {
                        const float y = juce::jlimit (42.0f, 288.0f, yFor ((float) StemEqDsp::responseDb (st, hzFor (x), sr)));
                        if (x == plotL) curve.startNewSubPath (x, y); else curve.lineTo (x, y);
                    }
                    const auto c = stemColour (s, dark);
                    if (s == sel)
                    {
                        juce::Path fill (curve);
                        fill.lineTo (plotR, Z);
                        fill.lineTo (plotL, Z);
                        fill.closeSubPath();
                        g.setColour (c.withAlpha (dark ? 0.18f : 0.14f));
                        g.fillPath (fill);
                    }
                    g.setColour (c.withAlpha (s == sel ? 1.0f : 0.45f));
                    g.strokePath (curve, juce::PathStrokeType (s == sel ? 2.4f : 1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }

            //--- Punkte des gewählten Stems
            const auto col = stemColour (sel, dark);
            for (int pass = 0; pass < 2; ++pass)
                for (int b = 0; b < numBands; ++b)
                {
                    const bool on = b == model.band;
                    if ((pass == 1) != on)
                        continue;
                    const auto c = pointFor (sel, b);
                    const float r = (b == hovered || b == dragging) ? 11.0f * pro::interact::hoverGrow : 11.0f;
                    if (on)
                    {
                        g.setColour (col.withAlpha (0.2f));
                        g.fillEllipse (juce::Rectangle<float> (2.0f * r + 12.0f, 2.0f * r + 12.0f).withCentre (c));
                    }
                    const auto dot = juce::Rectangle<float> (2.0f * r, 2.0f * r).withCentre (c);
                    g.setColour (on ? col : (dark ? juce::Colour (0xff16181b) : juce::Colours::white));
                    g.fillEllipse (dot);
                    g.setColour (col);
                    g.drawEllipse (dot.reduced (1.0f), 2.0f);
                    pro::drawText (g, juce::String (b + 1), dot, pro::font (10.5f, pro::Weight::bold, 0.0f, true),
                                   on ? (dark ? juce::Colour (0xff111111) : juce::Colours::white) : T.text);
                }

            //--- Stem-Kapseln mit Solo oben links
            for (int s = 0; s < 4; ++s)
            {
                const auto c = stemColour (s, dark);
                const bool on = s == sel;
                const auto r = stemBox (s);
                if (on)
                {
                    g.setColour (c.withAlpha (0.15f));
                    g.fillRoundedRectangle (r, 12.0f);
                }
                g.setColour (on ? c : T.line2);
                g.drawRoundedRectangle (r.reduced (0.5f), 11.5f, 1.0f);
                auto inner = r.reduced (12.0f, 0.0f);
                g.setColour (c);
                g.fillEllipse (inner.removeFromLeft (7.0f).withSizeKeepingCentre (7.0f, 7.0f));
                inner.removeFromLeft (7.0f);
                pro::drawText (g, stemText (s), inner, stemFont(), on ? T.text : T.muted, juce::Justification::centredLeft);

                const auto sr2 = soloBox (s);
                const bool so = get (model.params, stemeq::soloId (s)) > 0.5f;
                const auto yellow = dark ? juce::Colour (0xfff4d35e) : juce::Colour (0xff8a6a00);
                if (so)
                {
                    g.setColour (yellow);
                    g.fillEllipse (sr2);
                }
                else
                {
                    g.setColour (T.line2);
                    g.drawEllipse (sr2.reduced (0.5f), 1.0f);
                }
                pro::drawText (g, "S", sr2, pro::font (10.5f, pro::Weight::bold), so ? (dark ? juce::Colour (0xff111111) : juce::Colours::white) : T.muted);
            }

            //--- Kasten "Stem Level"
            const auto box = juce::Rectangle<float> (770.0f, 40.0f, 176.0f, 262.0f);
            g.setColour (dark ? juce::Colour (12, 14, 16).withAlpha (0.55f) : juce::Colours::white.withAlpha (0.7f));
            g.fillRoundedRectangle (box, 10.0f);
            g.setColour (T.line2);
            g.drawRoundedRectangle (box.reduced (0.5f), 10.0f, 1.0f);
            pro::drawText (g, pro::upper (pb::tr ("label.stemLevelBox")), { 770.0f, 50.0f, 176.0f, pro::lineHeight (9.5f) },
                           pro::font (9.5f, pro::Weight::bold, 0.14f), T.muted);
            for (int s = 0; s < 4; ++s)
            {
                const auto c = stemColour (s, dark);
                const float x = 786.0f + (float) s * 40.0f;
                const auto name = pro::upper (pb::tr (stemeq::stemKey (s))).substring (0, 3);
                pro::drawText (g, name, { x - 5.0f, 70.0f, 40.0f, pro::lineHeight (9.5f) }, pro::font (9.5f, pro::Weight::bold, 0.08f), c);
                const auto f = faderBox (s);
                const float v = get (model.params, stemeq::levelId (s));
                const float y = (1.0f - (v + 12.0f) / 24.0f) * (f.getHeight() - 12.0f);
                g.setColour (T.track);
                g.fillRoundedRectangle ({ f.getX() + 8.0f, f.getY(), 4.0f, f.getHeight() }, 2.0f);
                g.setColour (T.faint);
                g.fillRect (juce::Rectangle<float> (f.getX() + 3.0f, f.getY() + f.getHeight() * 0.5f, 14.0f, 1.0f));
                const float a = juce::jmin (f.getHeight() * 0.5f, y + 6.0f), b = juce::jmax (f.getHeight() * 0.5f, y + 6.0f);
                g.setColour (c);
                g.fillRoundedRectangle ({ f.getX() + 8.0f, f.getY() + a, 4.0f, b - a }, 2.0f);
                const auto cap = juce::Rectangle<float> (f.getX(), f.getY() + y, 20.0f, 12.0f);
                g.setGradientFill (juce::ColourGradient::vertical (dark ? juce::Colour (0xff4a4f57) : juce::Colours::white, cap.getY(),
                                                                   dark ? juce::Colour (0xff24272c) : juce::Colour (0xffdadde2), cap.getBottom()));
                g.fillRoundedRectangle (cap, 4.0f);
                g.setColour (c);
                g.drawRoundedRectangle (cap.reduced (0.5f), 3.5f, 1.0f);
                const auto vt = std::abs (v) < 0.05f ? pro::fmt::number (0.0, 1)
                                                     : pro::fmt::realMinus ((v > 0.0f ? "+" : "-") + pro::fmt::number (std::abs (v), 1));
                pro::drawText (g, vt, { x - 10.0f, f.getBottom() + 6.0f, 50.0f, pro::lineHeight (10.5f) },
                               pro::font (10.5f, pro::Weight::bold, 0.0f, true), faderDrag == s ? col : T.text);
            }

            //--- Trennlinie zur Konsole
            g.setColour (T.line);
            g.fillRect (juce::Rectangle<float> (0.0f, 308.0f, 960.0f, 1.0f));
        }

        //--- Maus --------------------------------------------------------------------
        void mouseMove (const juce::MouseEvent& e) override
        {
            const int h = hitBand (e.position);
            if (h != hovered)
            {
                hovered = h;
                repaint();
            }
            setMouseCursor (h >= 0 ? juce::MouseCursor::DraggingHandCursor
                                   : faderAt (e.position) >= 0 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
        }

        void mouseExit (const juce::MouseEvent&) override   { hovered = -1; repaint(); }

        void mouseDown (const juce::MouseEvent& e) override
        {
            const int s = model.stem();
            for (int i = 0; i < 4; ++i)
            {
                if (stemBox (i).contains (e.position))
                {
                    setOnce (model.params, "edit", (float) i);
                    if (bandChanged) bandChanged();
                    return;
                }
                if (soloBox (i).contains (e.position))
                {
                    setOnce (model.params, stemeq::soloId (i), get (model.params, stemeq::soloId (i)) > 0.5f ? 0.0f : 1.0f);
                    repaint();
                    return;
                }
            }
            if (const int f = faderAt (e.position); f >= 0)
            {
                faderDrag = f;
                faderStart = get (model.params, stemeq::levelId (f));
                model.params.getParameter (stemeq::levelId (f))->beginChangeGesture();
                return;
            }
            const int b = hitBand (e.position);
            if (b < 0)
                return;
            model.band = b;
            if (bandChanged) bandChanged();
            dragging = b;
            dragHasGain = StemEqDsp::hasGain (model.type (s, b));
            dragOffset = pointFor (s, b) - e.position;
            dragStart = e.position;
            startHz = get (model.params, stemeq::freqId (s, b));
            startDb = get (model.params, stemeq::gainId (s, b));
            model.params.getParameter (stemeq::freqId (s, b))->beginChangeGesture();
            if (dragHasGain)
                model.params.getParameter (stemeq::gainId (s, b))->beginChangeGesture();
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            const bool fine = e.mods.isShiftDown();
            if (faderDrag >= 0)
            {
                const float v = faderStart - (float) e.getDistanceFromDragStartY() * 24.0f / 138.0f * (fine ? pro::interact::fineFactor : 1.0f);
                setValue (stemeq::levelId (faderDrag), juce::jlimit (-12.0f, 12.0f, std::round (v * 10.0f) / 10.0f));
                repaint();
                return;
            }
            if (dragging < 0)
                return;
            const int s = model.stem();
            float hz, db;
            if (fine)
            {
                const auto d = (e.position - dragStart) * pro::interact::fineFactor;
                hz = (float) (startHz * std::pow (1000.0, d.x / (plotR - plotL)));
                db = startDb + dbFor (Z + d.y) ;
            }
            else
            {
                const auto p = e.position + dragOffset;
                hz = (float) hzFor (p.x);
                db = dbFor (p.y);
            }
            setValue (stemeq::freqId (s, dragging), juce::jlimit (20.0f, 20000.0f, hz));
            if (dragHasGain)
                setValue (stemeq::gainId (s, dragging), juce::jlimit (-12.0f, 12.0f, std::round (db * 10.0f) / 10.0f));
            repaint();
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (faderDrag >= 0)
            {
                model.params.getParameter (stemeq::levelId (faderDrag))->endChangeGesture();
                faderDrag = -1;
            }
            if (dragging >= 0)
            {
                const int s = model.stem();
                model.params.getParameter (stemeq::freqId (s, dragging))->endChangeGesture();
                if (dragHasGain)
                    model.params.getParameter (stemeq::gainId (s, dragging))->endChangeGesture();
                dragging = -1;
            }
            repaint();
        }

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (const int f = faderAt (e.position); f >= 0)
            {
                setOnce (model.params, stemeq::levelId (f), 0.0f);
                return;
            }
            if (const int b = hitBand (e.position); b >= 0)
                setOnce (model.params, stemeq::gainId (model.stem(), b), 0.0f);
        }

        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            int b = hitBand (e.position);
            if (b < 0)
                b = model.band;
            const auto id = stemeq::qId (model.stem(), b);
            const float delta = (std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : -w.deltaX) * (w.isReversed ? -1.0f : 1.0f);
            setOnce (model.params, id, juce::jlimit (0.1f, 18.0f, get (model.params, id) * std::exp (delta * (e.mods.isShiftDown() ? 0.5f : 2.0f))));
        }

        juce::String getTooltip() override
        {
            const auto p = getMouseXYRelative().toFloat();
            for (int s = 0; s < 4; ++s)
            {
                if (stemBox (s).contains (p))   return pb::tr ("tip.stemTab");
                if (soloBox (s).contains (p))   return pb::tr ("tip.solo");
            }
            if (const int f = faderAt (p); f >= 0)
                return pb::tr ("label.stemLevel", pb::tr (stemeq::stemKey (f)));
            if (p.x >= plotL && p.x <= plotR && p.y > 36.0f && p.y < 300.0f)
                return pb::tr ("tip.curve");
            return {};
        }

    private:
        double rate() const   { const auto r = sampleRate(); return r > 0.0 ? r : 48000.0; }

        void setValue (const juce::String& id, float plain)
        {
            if (auto* p = model.params.getParameter (id))
                p->setValueNotifyingHost (p->convertTo0to1 (plain));
        }

        juce::Point<float> pointFor (int s, int b) const
        {
            const bool g = StemEqDsp::hasGain (model.type (s, b));
            return { xFor (get (model.params, stemeq::freqId (s, b))), g ? yFor (get (model.params, stemeq::gainId (s, b))) : Z };
        }

        int hitBand (juce::Point<float> p) const
        {
            const int s = model.stem();
            int best = -1;
            float bestDist = 13.0f;
            for (int b = 0; b < numBands; ++b)
            {
                const float d = pointFor (s, b).getDistanceFrom (p) - (b == model.band ? 0.5f : 0.0f);
                if (d < bestDist)
                {
                    bestDist = d;
                    best = b;
                }
            }
            return best;
        }

        static juce::Font stemFont()   { return pro::font (10.5f, pro::Weight::bold, 0.14f); }
        static juce::String stemText (int s)   { return pro::upper (pb::tr (stemeq::stemKey (s))); }

        juce::Rectangle<float> stemBox (int s) const
        {
            float x = 14.0f;
            for (int i = 0; i < 4; ++i)
            {
                const float w = std::ceil (24.0f + 14.0f + pro::textWidth (stemFont(), stemText (i)));
                if (i == s)
                    return { x, 8.0f, w, 24.0f };
                x += w + 2.0f + 24.0f + 6.0f;
            }
            return {};
        }

        juce::Rectangle<float> soloBox (int s) const   { return { stemBox (s).getRight() + 2.0f, 8.0f, 24.0f, 24.0f }; }
        static juce::Rectangle<float> faderBox (int s)   { return { 786.0f + (float) s * 40.0f + 5.0f, 70.0f + pro::lineHeight (9.5f) + 8.0f, 20.0f, 150.0f }; }

        int faderAt (juce::Point<float> p) const
        {
            for (int s = 0; s < 4; ++s)
                if (faderBox (s).expanded (6.0f, 4.0f).contains (p))
                    return s;
            return -1;
        }

        Model& model;
        StemEqDsp::Meter& meter;
        std::function<double()> sampleRate;
        int hovered = -1, dragging = -1, faderDrag = -1;
        bool dragHasGain = false;
        juce::Point<float> dragOffset, dragStart;
        float startHz = 1000.0f, startDb = 0.0f, faderStart = 0.0f;
    };

    //==============================================================================
    /** Linker Teil der Konsole: "BAND 3 · Vocals", Bandauswahl 1–5, Typ-Symbole (4 + 3), Typname. */
    class BandPanel : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit BandPanel (Model& m) : model (m) {}
        std::function<void()> bandChanged;

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const int s = model.stem();
            const auto col = stemColour (s, look.dark);

            const auto cap = pro::upper (pb::tr ("label.band"));
            const auto capF = pro::font (10.5f, pro::Weight::bold, 0.13f);
            const float cw = std::ceil (pro::textWidth (capF, cap)) + 1.0f;
            // Grundlinien angleichen: Beschriftung 10,5 px neben Titel 15 px
            pro::drawText (g, cap, { 0.0f, 3.0f, cw, pro::lineHeight (10.5f) }, capF, T.muted, juce::Justification::centredLeft);
            pro::drawText (g, pb::tr ("label.bandTitle", model.band + 1, pb::tr (stemeq::stemKey (s))), { cw + 8.0f, 0.0f, 300.0f, pro::lineHeight (15.0f) },
                           pro::font (15.0f, pro::Weight::bold), T.text, juce::Justification::centredLeft);

            // Bandauswahl (Pillen in Stemfarbe)
            for (int b = 0; b < numBands; ++b)
            {
                const auto r = bandBox (b);
                const bool on = b == model.band;
                if (on)
                {
                    g.setColour (col.withAlpha (look.dark ? 0.15f : 0.10f));
                    g.fillRoundedRectangle (r, 12.0f);
                    g.setColour (col);
                    g.drawRoundedRectangle (r.reduced (0.5f), 11.5f, 1.0f);
                }
                pro::drawText (g, juce::String (b + 1), r, pro::font (12.0f, pro::Weight::bold, 0.0f, true), on ? (look.dark ? col : T.text) : T.muted);
            }

            // Typ-Symbole
            const auto cur = model.type (s, model.band);
            juce::String curName;
            for (int i = 0; i < 7; ++i)
            {
                const auto& k = typeKeys()[(size_t) i];
                const auto r = typeBox (i);
                const bool on = k.type == cur;
                if (on)
                    curName = pb::tr (k.nameKey);
                g.setColour (on ? col.withAlpha (0.18f) : T.ctrl);
                g.fillRoundedRectangle (r, 7.0f);
                if (on)
                {
                    g.setColour (col);
                    g.drawRoundedRectangle (r.reduced (0.5f), 6.5f, 1.0f);
                }
                const auto c = on ? (look.dark ? col : T.text) : (i == hoverType ? T.text : T.muted);
                auto icon = juce::Drawable::parseSVGPath (k.icon);
                const auto ib = juce::Rectangle<float> (r.getCentreX() - 10.0f, r.getY() + 5.0f, 20.0f, 11.0f);
                icon.applyTransform (juce::AffineTransform::scale (20.0f / 20.0f, 11.0f / 12.0f).translated (ib.getX(), ib.getY()));
                g.setColour (c);
                g.strokePath (icon, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                pro::drawText (g, pb::tr (k.abbrKey), { r.getX(), r.getY() + 17.0f, r.getWidth(), 11.0f }, pro::font (8.5f, pro::Weight::bold, 0.06f), c);
            }
            pro::drawText (g, curName, { 0.0f, 150.0f, 200.0f, pro::lineHeight (12.5f) }, pro::font (12.5f, pro::Weight::bold),
                           look.dark ? col : stemAccent (s).textLight, juce::Justification::centredLeft);
        }

        void mouseMove (const juce::MouseEvent& e) override
        {
            int t = -1;
            for (int i = 0; i < 7; ++i)
                if (typeBox (i).contains (e.position))
                    t = i;
            if (t != hoverType)
            {
                hoverType = t;
                repaint();
            }
        }

        void mouseExit (const juce::MouseEvent&) override   { hoverType = -1; repaint(); }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (! e.mouseWasClicked())
                return;
            for (int b = 0; b < numBands; ++b)
                if (bandBox (b).contains (e.position))
                {
                    model.band = b;
                    if (bandChanged) bandChanged();
                    return;
                }
            for (int i = 0; i < 7; ++i)
                if (typeBox (i).contains (e.position))
                {
                    setOnce (model.params, stemeq::typeId (model.stem(), model.band), (float) (int) typeKeys()[(size_t) i].type);
                    if (bandChanged) bandChanged();
                    return;
                }
        }

        juce::String getTooltip() override
        {
            const auto p = getMouseXYRelative().toFloat();
            for (int i = 0; i < 7; ++i)
                if (typeBox (i).contains (p))
                    return pb::tr (typeKeys()[(size_t) i].nameKey);
            return {};
        }

    private:
        static juce::Rectangle<float> bandBox (int b)
        {
            const float w = bandW();
            return { (float) b * (w + 2.0f), 28.0f, w, 24.0f };
        }
        static float bandW()   { return std::ceil (pro::textWidth (pro::font (12.0f, pro::Weight::bold, 0.0f, true), "5") + 20.0f); }
        static juce::Rectangle<float> typeBox (int i)   { return { (float) (i % 4) * 44.0f, 64.0f + (float) (i / 4) * 36.0f, 40.0f, 32.0f }; }

        Model& model;
        int hoverType = -1;
    };

    //==============================================================================
    /** Fläche mit eigener Akzentfarbe (Stemfarbe) für Ring und Regler des gewählten Bandes. */
    class StemLayer : public juce::Component, public pro::LookHolder
    {
    public:
        StemLayer()   { setInterceptsMouseClicks (false, true); }
    };

    //==============================================================================
    class Editor : public pro::Editor
    {
    public:
        Editor (pb::Processor& p, StemEqDsp::Meter& meter, std::function<double()> sampleRate)
            : pro::Editor (p, pro::accentFor ("Stem EQ")), processor (p), model (p.params), display (model, meter, std::move (sampleRate)),
              panel (model), sharp (p.params, "sharp", 90), bassHz (p.params, "bassHz", 90), sepCaption ("section.separation")
        {
            auto& c = content();
            c.addAndMakeVisible (display);
            c.addAndMakeVisible (panel);
            c.addAndMakeVisible (layer);
            c.addAndMakeVisible (sepCaption);
            c.addAndMakeVisible (divider);
            c.addAndMakeVisible (sharp);
            c.addAndMakeVisible (bassHz);
            sharp.setCaptionKey ("param.sharp");
            display.bandChanged = [this] { rebuild(); };
            panel.bandChanged = [this] { rebuild(); };
            setFooterItems ({ { "output" } });
            setHintKey ("hint.footer");
            rebuild();
            layoutContent();
            tick();
        }

    protected:
        void layoutContent() override
        {
            display.setBounds (0, 0, designW, contentH);
            panel.setBounds (18, 320, 300, 180);
            layer.setBounds (0, 0, designW, contentH);
            if (ring != nullptr)   ring->setTopCentre (300, 340);
            const int knobTop = 414 - (64 + 12) / 2;
            if (freq != nullptr)   freq->setTopCentre (430, knobTop);
            if (q != nullptr)      q->setTopCentre (freq != nullptr ? 540 : 430, knobTop);
            divider.setBounds (680, 320, 1, 180);
            sepCaption.setBounds (700, 320, 240, (int) std::ceil (pro::lineHeight (10.5f)));
            sharp.setTopCentre (760, 350);
            bassHz.setTopCentre (880, 350);
        }

        void tick() override
        {
            const int s = model.stem();
            const bool g = StemEqDsp::hasGain (model.type (s, model.band));
            if (s != builtStem || model.band != builtBand || g != builtGain)
                rebuild();
            // Akzent der Fläche = Stemfarbe, Modus und Bypass wie der Inhalt
            const auto& base = pro::lookOf (content());
            layer.look = pro::Look::make (base.dark, stemAccent (s), base.bypassed);
            layer.repaint();
            panel.repaint();   // die Anzeige zeichnet der Bildtakt
        }

    private:
        void rebuild()
        {
            for (juce::Component* comp : std::initializer_list<juce::Component*> { ring.get(), freq.get(), q.get() })
                if (comp != nullptr)
                    layer.removeChildComponent (comp);
            ring.reset();
            freq.reset();
            q.reset();
            const int s = model.stem(), b = model.band;
            builtStem = s;
            builtBand = b;
            builtGain = StemEqDsp::hasGain (model.type (s, b));
            auto& params = processor.params;
            ring = std::make_unique<pro::RingKnob> (params, builtGain ? stemeq::gainId (s, b) : stemeq::freqId (s, b));
            ring->setCaptionKey (builtGain ? "label.gain" : "label.freq");
            layer.addAndMakeVisible (*ring);
            if (builtGain)
            {
                freq = std::make_unique<pro::Knob> (params, stemeq::freqId (s, b), 64);
                freq->setCaptionKey ("label.freq");
                layer.addAndMakeVisible (*freq);
            }
            q = std::make_unique<pro::Knob> (params, stemeq::qId (s, b), 64);
            q->setCaptionKey ("label.q");
            layer.addAndMakeVisible (*q);
            const auto& base = pro::lookOf (content());
            layer.look = pro::Look::make (base.dark, stemAccent (s), base.bypassed);
            layoutContent();
            display.repaint();
            panel.repaint();
        }

        /** Beschriftung "Separation" der rechten Konsole mit Trennlinie davor. */
        struct Caption : juce::Component
        {
            explicit Caption (juce::String k) : key (std::move (k))   { setInterceptsMouseClicks (false, false); }
            void paint (juce::Graphics& g) override
            {
                pro::drawText (g, pro::upper (pb::tr (key)), getLocalBounds().toFloat(), pro::font (10.5f, pro::Weight::bold, 0.13f),
                               pro::lookOf (*this).tokens().muted, juce::Justification::centredLeft);
            }
            juce::String key;
        };

        /** Trennlinie der Konsole vor "Separation" (x 680, 320..500). */
        struct Divider : juce::Component
        {
            Divider()   { setInterceptsMouseClicks (false, false); }
            void paint (juce::Graphics& g) override   { g.fillAll (pro::lookOf (*this).tokens().line); }
        };

        pb::Processor& processor;
        Model model;
        Display display;
        BandPanel panel;
        StemLayer layer;
        pro::ArcSlider sharp, bassHz;
        Caption sepCaption;
        Divider divider;
        std::unique_ptr<pro::RingKnob> ring;
        std::unique_ptr<pro::Knob> freq, q;
        int builtStem = -1, builtBand = -1;
        bool builtGain = true;
        pb::smooth::FrameClock clock { display, [this] (double dt)
        {
            display.advance (dt);
            display.repaint();
        } };   // zuletzt: wird zuerst gelöscht
    };
}
