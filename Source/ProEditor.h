#pragma once

// FH Tune im Look der FH Profi-Linie (kit/FhPro.h). Vorlage: profi-linie-handoff, Abschnitt "FH Tune",
// mockups/quelle/Tune.dc.html (Maße in Design-Pixeln des Inhalts 960 x 520).
//
//   Mitte   Modus Live: Nadel-Stimmgerät -50..+50 Cent (Mittelpunkt 480/196, Radius 118, +-70°), Tolerance-Zone,
//           darunter der Zielton groß und die Abweichung in Cent. Modus Quality: Tonhöhen-Verlauf über den Notenzeilen
//           (Skalentöne hell, Eingang grau, korrigiert in Akzent) mit Chip Zielton/Cent.
//   um die Mitte  Speed (Ring), Tolerance, Vibrato, Humanize
//   unten   Mode, MIDI, Key, Scale | Klavier C3-B4 (Skalentöne hell, Grundton gerahmt, gesungener Ton in Akzent) |
//           Pitch, Formant, Doubler, Mix

#include "FhPro.h"
#include "TuneDsp.h"
#include <functional>
#include <vector>

namespace tuneui
{
    namespace pro = pb::pro;
    using juce::Colour;
    using juce::Point;
    using juce::Rectangle;

    inline float get (juce::AudioProcessorValueTreeState& p, const juce::String& id)
    {
        auto* v = p.getRawParameterValue (id);
        return v != nullptr ? v->load() : 0.0f;
    }

    /** Notenname mit echten Vorzeichen: "C♯4", "E♭3". */
    inline juce::String noteName (int midi)
    {
        if (midi < 0)
            return juce::String::fromUTF8 ("\xe2\x80\x93");
        auto n = TuneDsp::keyNames()[((midi % 12) + 12) % 12];
        n = n.replace ("#", juce::String::fromUTF8 ("\xe2\x99\xaf"));
        if (n.length() == 2 && n.endsWithChar ('b'))
            n = n.substring (0, 1) + juce::String::fromUTF8 ("\xe2\x99\xad");
        return n + juce::String (midi / 12 - 1);
    }

    inline juce::String keyName (int key)   { return noteName (key + 12).dropLastCharacters (1); }

    inline juce::String signedCents (int c)
    {
        return (c > 0 ? "+" : c < 0 ? pro::fmt::realMinus ("-") : juce::String()) + juce::String (std::abs (c)) + " ct";
    }

    /** Was die Anzeige vom DSP braucht (vom Message-Thread gefüllt). */
    struct State
    {
        static constexpr int historySize = 1200;   // ~2,4 s bei 2 ms je Punkt
        std::vector<TuneDsp::Frame> history = std::vector<TuneDsp::Frame> (historySize);
        int head = 0;
        float cents = 0.0f;         // geglättete Abweichung des gesungenen Tons vom Ziel
        int target = -1;            // Zielnote
        int sung = -1;              // gesungener (korrigierter) Ton fürs Klavier
        bool voiced = false;

        void push (const TuneDsp::Frame& f)
        {
            history[(size_t) head] = f;
            head = (head + 1) % historySize;
        }
    };

    //==============================================================================
    /** Mittlere Anzeige: Stimmgerät (Live) oder Verlauf (Quality). Keine Bedienung. */
    class Centre : public juce::Component
    {
    public:
        Centre (juce::AudioProcessorValueTreeState& p, const State& s, std::function<int()> allowedMask)
            : params (p), state (s), mask (std::move (allowedMask))
        {
            setInterceptsMouseClicks (false, false);
        }

        bool graph = false;

        void paint (juce::Graphics& g) override
        {
            if (graph) paintGraph (g);
            else       paintTuner (g);
        }

    private:
        static Point<float> P (float deg, float r)
        {
            const float a = juce::degreesToRadians (deg);
            return { 480.0f + r * std::sin (a), 196.0f - r * std::cos (a) };
        }

        void paintTuner (juce::Graphics& g)
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto acc = look.acc();
            constexpr float R = 118.0f;
            const Point<float> c (480.0f, 196.0f);
            const float tolCt = get (params, "tolerance") * 0.5f;
            const float cents = state.voiced ? state.cents : 0.0f;
            const float ang = juce::jlimit (-70.0f, 70.0f, cents * 1.4f);

            const auto round = [&g] (const juce::Path& p, float w)
            {
                g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            };
            const float tA = juce::jmax (1.0f, tolCt * 1.4f);
            g.setColour (look.A (look.dark ? 0.14f : 0.12f));
            g.strokePath (pro::arc (c, R, -tA, tA), juce::PathStrokeType (22.0f));

            juce::Path ticks;
            for (int ct = -50; ct <= 50; ct += 10)
            {
                const bool big = ct % 50 == 0;
                ticks.startNewSubPath (P ((float) ct * 1.4f, R + 12.0f));
                ticks.lineTo (P ((float) ct * 1.4f, R + (big ? 22.0f : 17.0f)));
            }
            g.setColour (T.faint);
            round (ticks, 1.4f);

            g.setColour (T.track);
            round (pro::arc (c, R, -70.0f, 70.0f), 10.0f);
            if (std::abs (ang) >= 0.5f)
            {
                const auto v = pro::arc (c, R, juce::jmin (0.0f, ang), juce::jmax (0.0f, ang));
                g.setColour (acc.withAlpha (0.18f));
                round (v, 18.0f);
                g.setColour (acc);
                round (v, 10.0f);
            }

            const auto lf = [] (bool zero) { return pro::font (11.0f, zero ? pro::Weight::bold : pro::Weight::semiBold, 0.0f, true); };
            for (int ct : { -50, 0, 50 })
            {
                const auto p = P ((float) ct * 1.4f, R + 36.0f);
                const auto text = ct > 0 ? juce::String ("+50") : ct < 0 ? pro::fmt::realMinus ("-50") : juce::String ("0");
                pro::drawText (g, text, Rectangle<float> (60.0f, pro::lineHeight (11.0f)).withCentre (p), lf (ct == 0), ct == 0 ? T.muted : T.faint);
            }

            // Nadel
            juce::Path needle;
            needle.startNewSubPath (c);
            needle.lineTo (P (ang, R - 18.0f));
            g.setColour (T.text);
            round (needle, 3.0f);
            g.fillEllipse (Rectangle<float> (16.0f, 16.0f).withCentre (c));
            g.setColour (look.dark ? Colour (0xff121417) : Colour (0xfff1f2f4));
            g.fillEllipse (Rectangle<float> (6.0f, 6.0f).withCentre (c));

            // Zielton groß, Abweichung darunter (in der Toleranz: Akzent)
            const bool inTol = state.voiced && std::abs (cents) <= tolCt + 0.5f;
            pro::drawText (g, state.target >= 0 ? noteName (state.target) : juce::String::fromUTF8 ("\xe2\x80\x93"), { 322.0f, 236.0f, 316.0f, 68.0f },
                           pro::font (64.0f, pro::Weight::bold, -0.01f), T.text);
            pro::drawText (g, state.voiced ? signedCents (juce::roundToInt (cents)) : juce::String::fromUTF8 ("\xe2\x80\x93"),
                           { 322.0f, 304.0f, 316.0f, pro::lineHeight (16.0f) }, pro::font (16.0f, pro::Weight::bold, 0.0f, true),
                           inTol ? look.accText() : T.muted);
        }

        void paintGraph (juce::Graphics& g)
        {
            // Kasten schmaler als im Mockup (206..754), damit Tolerance und Vibrato frei bleiben
            constexpr float gx0 = 314.0f, gx1 = 646.0f, rx0 = gx0 + 40.0f, rx1 = gx1 - 12.0f;
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto acc = look.acc();
            const auto lineC = look.dark ? pro::mix (juce::Colours::white, acc, 0.45f) : acc;
            const int allowed = mask();

            const auto box = Rectangle<float> (gx0, 14.0f, gx1 - gx0, 364.0f);
            g.setColour (look.dark ? Colour (10, 12, 14).withAlpha (0.55f) : juce::Colours::white.withAlpha (0.75f));
            g.fillRoundedRectangle (box, 12.0f);
            g.setColour (T.line2);
            g.drawRoundedRectangle (box.reduced (0.5f), 12.0f, 1.0f);

            // 13 Notenzeilen um den Zielton (Mockup G3-G4 für C4)
            const int centre = state.target >= 0 ? state.target : 61;
            const int lo = centre - 6, hi = centre + 6;
            const float rowH = 328.0f / (float) (hi - lo + 1);
            const auto ny = [&] (float n) { return 44.0f + ((float) hi - n + 0.5f) * rowH; };
            for (int n = lo; n <= hi; ++n)
            {
                const bool in = ((allowed >> (((n % 12) + 12) % 12)) & 1) != 0;
                g.setColour (in ? (look.dark ? juce::Colours::white.withAlpha (0.045f) : juce::Colours::white.withAlpha (0.85f))
                                : (look.dark ? juce::Colours::black.withAlpha (0.22f) : juce::Colours::black.withAlpha (0.035f)));
                g.fillRect (Rectangle<float> (rx0, ny ((float) n) - rowH * 0.5f + 0.5f, rx1 - rx0, rowH - 1.0f));
                pro::drawText (g, noteName (n), Rectangle<float> (40.0f, pro::lineHeight (9.0f)).withCentre ({ gx0 + 20.0f, ny ((float) n) }),
                               pro::font (9.0f, in ? pro::Weight::bold : pro::Weight::regular, 0.0f, true), in ? T.muted : T.faint);
            }

            // Verläufe (älteste links, neueste rechts), Lücken ohne Tonhöhe
            juce::Path in, out;
            bool pen = false;
            float lastY = -1.0f;
            const float pitchShift = get (params, "pitch");
            constexpr int step = 4;
            for (int i = 0; i < State::historySize; i += step)
            {
                const auto& f = state.history[(size_t) ((state.head + i) % State::historySize)];
                const float x = rx0 + (float) i / (float) (State::historySize - 1) * (rx1 - rx0);
                if (f.input > 0.0f)
                {
                    const float yi = juce::jlimit (30.0f, 370.0f, ny (f.input));
                    const float yo = juce::jlimit (30.0f, 370.0f, ny (f.output + pitchShift));
                    if (pen) { in.lineTo (x, yi); out.lineTo (x, yo); }
                    else     { in.startNewSubPath (x, yi); out.startNewSubPath (x, yo); }
                    pen = true;
                    lastY = yo;
                }
                else
                    pen = false;
            }
            {
                juce::Graphics::ScopedSaveState s (g);
                g.reduceClipRegion (Rectangle<float> (rx0, 18.0f, rx1 - rx0, 356.0f).toNearestInt());
                g.setColour (look.dark ? Colour (200, 206, 214).withAlpha (0.5f) : Colour (60, 66, 74).withAlpha (0.45f));
                g.strokePath (in, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.setColour (acc.withAlpha (0.16f));
                g.strokePath (out, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.setColour (lineC);
                g.strokePath (out, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            if (lastY >= 0.0f && state.voiced)
            {
                g.setColour (acc);
                g.fillEllipse (Rectangle<float> (9.0f, 9.0f).withCentre ({ rx1, lastY }));
            }

            // Legende
            const auto legF = pro::font (9.0f, pro::Weight::bold, 0.12f);
            float x = rx0 + 12.0f;
            for (int k = 0; k < 2; ++k)
            {
                const auto text = pro::upper (pb::tr (k == 0 ? "label.legendInput" : "label.legendCorrected"));
                const float w = pro::textWidth (legF, text);
                pro::drawText (g, text, { x, 24.0f, w + 1.0f, pro::lineHeight (9.0f) }, legF, T.muted, juce::Justification::centredLeft);
                g.setColour (k == 0 ? (look.dark ? Colour (200, 206, 214).withAlpha (0.5f) : Colour (60, 66, 74).withAlpha (0.45f)) : lineC);
                g.fillRect (Rectangle<float> (x + w + 6.0f, 24.0f + pro::lineHeight (9.0f) * 0.5f - 1.0f, 14.0f, 2.0f));
                x += w + 6.0f + 14.0f + 14.0f;
            }

            // Chip Zielton / Cent rechts oben
            const auto nf = pro::font (20.0f, pro::Weight::bold);
            const auto cf = pro::font (12.0f, pro::Weight::bold, 0.0f, true);
            const auto note = state.target >= 0 ? noteName (state.target) : juce::String::fromUTF8 ("\xe2\x80\x93");
            const auto cents = state.voiced ? signedCents (juce::roundToInt (state.cents)) : juce::String();
            const float nw = pro::textWidth (nf, note), cw = cents.isEmpty() ? 0.0f : pro::textWidth (cf, cents) + 8.0f;
            const float bw = 12.0f + nw + cw + 12.0f, bh = 8.0f + pro::lineHeight (20.0f);
            const auto badge = Rectangle<float> (rx1 - bw, 24.0f, bw, bh);
            g.setColour (look.dark ? juce::Colours::black.withAlpha (0.45f) : juce::Colours::white.withAlpha (0.9f));
            g.fillRoundedRectangle (badge, 12.0f);
            g.setColour (T.line2);
            g.drawRoundedRectangle (badge.reduced (0.5f), 12.0f, 1.0f);
            pro::drawText (g, note, { badge.getX() + 12.0f, badge.getY() + 4.0f, nw + 1.0f, pro::lineHeight (20.0f) }, nf, T.text,
                           juce::Justification::centredLeft);
            const bool inTol = state.voiced && std::abs (state.cents) <= get (params, "tolerance") * 0.5f + 0.5f;
            if (cw > 0.0f)
                pro::drawText (g, cents, { badge.getX() + 12.0f + nw + 8.0f, badge.getY() + 4.0f + pro::lineHeight (20.0f) - pro::lineHeight (12.0f) - 3.0f,
                                           cw, pro::lineHeight (12.0f) }, cf, inTol ? look.accText() : T.muted, juce::Justification::centredLeft);
        }

        juce::AudioProcessorValueTreeState& params;
        const State& state;
        std::function<int()> mask;
    };

    //==============================================================================
    /** Klavier über zwei Oktaven (C3-B4, 260 x 62) und Skalenname darunter. */
    class Piano : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        Piano (juce::AudioProcessorValueTreeState& p, const State& s, std::function<int()> allowedMask)
            : params (p), state (s), mask (std::move (allowedMask))
        {
            setInterceptsMouseClicks (true, false);
            pb::setTooltipKey (*this, "tip.piano");
        }

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto acc = look.acc();
            const int allowed = mask();
            const int key = juce::roundToInt (get (params, "key"));
            const int now = state.voiced ? state.sung : -1;
            constexpr float kw = 260.0f / 14.0f;
            const int white[] = { 0, 2, 4, 5, 7, 9, 11 };
            const std::pair<int, int> black[] = { { 1, 0 }, { 3, 1 }, { 6, 3 }, { 8, 4 }, { 10, 5 } };
            const auto inScale = [allowed] (int n) { return ((allowed >> n) & 1) != 0; };

            for (int o = 0; o < 2; ++o)
                for (int j = 0; j < 7; ++j)
                {
                    const int n = white[j], midi = 48 + o * 12 + n;
                    const auto r = Rectangle<float> ((float) (o * 7 + j) * kw, 0.0f, kw - 1.5f, 62.0f);
                    const bool lit = midi == now;
                    juce::Path p;
                    p.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), 4.0f, 4.0f, false, false, true, true);
                    if (lit)
                        juce::DropShadow (acc.withAlpha (0.6f), 12, { 0, 0 }).drawForPath (g, p);
                    g.setColour (lit ? acc : inScale (n) ? (look.dark ? Colour (0xffd9dde2) : juce::Colours::white)
                                                         : (look.dark ? Colour (0xff4a5058) : Colour (0xffcdd1d7)));
                    g.fillPath (p);
                    if (n == key)
                    {
                        g.setColour (acc);
                        g.strokePath (p, juce::PathStrokeType (2.0f));
                    }
                    else
                    {
                        g.setColour (look.dark ? juce::Colours::black.withAlpha (0.55f) : juce::Colours::black.withAlpha (0.14f));
                        g.strokePath (p, juce::PathStrokeType (1.0f));
                    }
                    if (n == 0 && ! lit)
                        pro::drawText (g, "C" + juce::String (3 + o), { r.getX(), r.getBottom() - 4.0f - pro::lineHeight (8.5f), r.getWidth(), pro::lineHeight (8.5f) },
                                       pro::font (8.5f, pro::Weight::bold), T.faint);
                }
            for (int o = 0; o < 2; ++o)
                for (auto [n, slot] : black)
                {
                    const int midi = 48 + o * 12 + n;
                    const float x = (float) (o * 7 + slot + 1) * kw - kw * 0.32f;
                    const auto r = Rectangle<float> (x, 0.0f, kw * 0.6f, 37.0f);
                    const bool lit = midi == now;
                    juce::Path p;
                    p.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), 3.0f, 3.0f, false, false, true, true);
                    if (lit)
                        juce::DropShadow (acc.withAlpha (0.6f), 10, { 0, 0 }).drawForPath (g, p);
                    g.setColour (lit ? acc : inScale (n) ? (look.dark ? Colour (0xff5a616b) : Colour (0xff5e656e))
                                                         : (look.dark ? Colour (0xff0f1113) : Colour (0xff22262b)));
                    g.fillPath (p);
                    g.setColour (n == key ? acc : (look.dark ? juce::Colours::black.withAlpha (0.7f) : juce::Colours::black.withAlpha (0.4f)));
                    g.strokePath (p, juce::PathStrokeType (n == key ? 2.0f : 1.0f));
                }

            const auto scaleName = pb::tr (TuneDsp::scaleNames()[juce::jlimit (0, TuneDsp::scaleNames().size() - 1, juce::roundToInt (get (params, "scale")))]);
            pro::drawText (g, pro::upper (keyName (key) + " " + scaleName), { -40.0f, 68.0f, 340.0f, pro::lineHeight (9.5f) },
                           pro::font (9.5f, pro::Weight::bold, 0.14f), T.muted);
        }

    private:
        juce::AudioProcessorValueTreeState& params;
        const State& state;
        std::function<int()> mask;
    };

    //==============================================================================
    /** Beschriftung in Großbuchstaben (10,5/700, muted), z.B. "MODE" vor den Pillen. */
    class Caption : public juce::Component
    {
    public:
        explicit Caption (const juce::String& k) : key (k)   { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override
        {
            pro::drawText (g, pro::upper (pb::tr (key)), getLocalBounds().toFloat(), pro::font (10.5f, pro::Weight::bold, 0.13f),
                           pro::lookOf (*this).tokens().muted, juce::Justification::centredLeft);
        }
        float preferredWidth() const   { return pro::textWidth (pro::font (10.5f, pro::Weight::bold, 0.13f), pro::upper (pb::tr (key))) + 1.0f; }
    private:
        juce::String key;
    };

    /** Trennlinie (line) über die Breite der unteren Leiste. */
    class Rule : public juce::Component
    {
    public:
        Rule()   { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override   { g.fillAll (pro::lookOf (*this).tokens().line); }
    };

    //==============================================================================
    class Editor : public pro::Editor
    {
    public:
        Editor (pb::Processor& p, TuneDsp& d, std::function<int()> allowedMask, const std::vector<TuneDsp::Frame>& demo)
            : pro::Editor (p, pro::accentFor ("Tune")), dsp (d), params (p.params),
              centre (p.params, state, allowedMask), piano (p.params, state, allowedMask),
              speed (p.params, "speed"), tolerance (p.params, "tolerance", 100), vibrato (p.params, "vibrato", 100),
              humanize (p.params, "humanize", 100),
              pitch (p.params, "pitch", 38), formant (p.params, "formant", 38), doubler (p.params, "doubler", 38), mix (p.params, "mix", 44),
              mode (p.params, "mode", 22, 10, 11.0f), midi (p.params, "midi", "param.midi"),
              key (p.params, "key", "param.key"), scale (p.params, "scale", "param.scale"), modeCaption ("param.mode")
        {
            // Was sich bei geschlossenem Fenster angestaut hat, ist alt: verwerfen
            TuneDsp::Frame stale[256];
            while (dsp.popFrames (stale, 256) > 0) {}

            demoMode = ! demo.empty();
            for (auto& f : demo)
                consume (f);
            if (demoMode)
            {
                // Editor-Bild: C4, 10 Cent zu tief (wie im Mockup)
                state.target = 60;
                state.sung = 60;
                state.cents = -10.0f;
                state.voiced = true;
            }

            auto& c = content();
            for (juce::Component* comp : std::initializer_list<juce::Component*> { &centre, &rule, &piano, &speed, &tolerance, &vibrato, &humanize,
                                                                                   &pitch, &formant, &doubler, &mix, &modeCaption, &mode, &midi,
                                                                                   &key, &scale })
                c.addAndMakeVisible (comp);

            const auto signedSt = [] (float v)
            {
                if (std::abs (v) < 0.05f)
                    return pro::fmt::number (0.0, 1) + " st";
                return (v > 0.0f ? "+" : pro::fmt::realMinus ("-")) + pro::fmt::number (std::abs (v), 1) + " st";
            };
            pitch.setFormatter (signedSt);
            formant.setFormatter (signedSt);
            tolerance.setFormatter ([] (float v) { return juce::String (juce::roundToInt (v)) + " ct"; });
            for (auto* d2 : { &key, &scale })
            {
                d2->setFontSize (14.0f);
            }
            speed.setTooltipKey ("tip.speed");
            tolerance.setTooltipKey ("tip.tolerance");
            vibrato.setTooltipKey ("tip.vibrato");
            humanize.setTooltipKey ("tip.humanize");
            pitch.setTooltipKey ("tip.pitch");
            formant.setTooltipKey ("tip.formant");
            doubler.setTooltipKey ("tip.doubler");
            midi.setTooltipKey ("tip.midi");
            mode.setTooltipKey ("tip.mode");

            layoutContent();
            tick();
        }

    protected:
        void layoutContent() override
        {
            centre.setBounds (0, 0, designW, 394);
            rule.setBounds (16, 394, designW - 32, 1);
            piano.setBounds (350, 410, 260, 82);

            speed.setTopCentre (96, 150 - 56);
            tolerance.setTopCentre (246, 258 - 56);
            vibrato.setTopCentre (714, 258 - 56);
            humanize.setTopCentre (864, 150 - 56);
            pitch.setTopCentre (664, 442 - 25);
            formant.setTopCentre (734, 442 - 25);
            doubler.setTopCentre (804, 442 - 25);
            mix.setTopCentre (886, 442 - 28);

            // Mode: Beschriftung + Pillen (oben 412), MIDI-Schild links bei 250, Key und Scale als Dropdowns (oben 458)
            const int cw = (int) std::ceil (modeCaption.preferredWidth());
            const int rowH = 24;
            modeCaption.setBounds (24, 412, cw, rowH);
            const auto pw = mode.preferredSize();
            mode.setBounds (24 + cw + 10, 412 + (rowH - pw.y) / 2, pw.x, pw.y);
            const auto mw = midi.preferredSize();
            midi.setBounds (250, 411, mw.x, mw.y);
            key.setBounds (24, 458, 120, 32);
            scale.setBounds (150, 458, 172, 32);
        }

        void tick() override
        {
            if (! demoMode)
            {
                TuneDsp::Frame buf[256];
                int n;
                bool any = false;
                while ((n = dsp.popFrames (buf, 256)) > 0)
                {
                    for (int i = 0; i < n; ++i)
                        consume (buf[i]);
                    any = true;
                }
                if (! any)
                    state.voiced = false;
            }

            const bool graph = get (params, "mode") > 0.5f;
            if (graph != centre.graph)
            {
                centre.graph = graph;
                setHintKey (graph ? "hint.graph" : "hint.live");
            }
            else if (! hintSet)
                setHintKey (graph ? "hint.graph" : "hint.live");
            hintSet = true;
            centre.repaint();
            piano.repaint();
        }

    private:
        void consume (const TuneDsp::Frame& f)
        {
            state.push (f);
            if (f.input > 0.0f && f.target >= 0)
            {
                const float c = (f.input - (float) f.target) * 100.0f;
                // Nadel geglättet (~50 ms bei 2 ms je Punkt)
                state.cents = state.voiced ? state.cents + 0.04f * (c - state.cents) : c;
                state.target = f.target;
                state.sung = juce::roundToInt (f.output + get (params, "pitch"));
                state.voiced = true;
            }
            else
                state.voiced = false;
        }

        TuneDsp& dsp;
        juce::AudioProcessorValueTreeState& params;
        State state;
        Centre centre;
        Rule rule;
        Piano piano;
        pro::RingKnob speed;
        pro::Knob tolerance, vibrato, humanize, pitch, formant, doubler, mix;
        pro::Pills mode;
        pro::GlowTag midi;
        pro::Dropdown key, scale;
        Caption modeCaption;
        bool demoMode = false, hintSet = false;
    };
}
