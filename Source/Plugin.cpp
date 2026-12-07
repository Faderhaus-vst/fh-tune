#include "PbPlugin.h"
#include "ProEditor.h"
#include "TuneDsp.h"

using namespace juce;

/** FH Tune: Tonhöhenkorrektur für Gesang. Tonart und Skala (oder per MIDI gehaltene Noten) geben die Zielnoten
    vor. Die vier Hauptregler stehen groß unter der Anzeige: Speed (0 = hart, Roboter), Humanize (gehaltene Töne
    natürlicher), Toleranz (nahe Töne bleiben unberührt) und Vibrato (wie viel davon bleibt). Pitch und Formant
    verschieben getrennt, der Doubler legt zwei leicht verstimmte Stimmen links und rechts dazu.
    Modus Live: 20 ms Latenz (reicht bis C2). Modus Qualität (Mixing): 40 ms, volle Grains und sauberer bei sehr tiefen Stimmen.
    Die Latenz wird dem Host gemeldet, auch beim Umschalten. */
class TuneProcessor : public pb::Processor
{
public:
    TuneProcessor() : pb::Processor (createLayout()) {}

    static pb::Layout createLayout()
    {
        pb::Layout layout;
        layout.add (pb::choiceParam ("key", "param.key", TuneDsp::keyNames(), 0));
        layout.add (pb::choiceParam ("scale", "param.scale", TuneDsp::scaleNames(), 0));
        layout.add (pb::floatParam ("speed", "param.speed", 0.0f, 500.0f, 20.0f, "ms", 60.0f, 0));
        layout.add (pb::percentParam ("humanize", "param.humanize", 0.0f));
        layout.add (pb::floatParam ("pitch", "param.pitch", -12.0f, 12.0f, 0.0f, "st", 0.0f, 1));
        layout.add (pb::floatParam ("formant", "param.formant", -12.0f, 12.0f, 0.0f, "st", 0.0f, 1));
        layout.add (pb::percentParam ("doubler", "param.doubler", 0.0f));
        layout.add (pb::percentParam ("mix", "param.mix", 1.0f));
        layout.add (pb::boolParam ("midi", "param.midi", false));
        layout.add (pb::floatParam ("tolerance", "param.tolerance", 0.0f, 100.0f, 0.0f, "ct", 0.0f, 0));
        layout.add (pb::percentParam ("vibrato", "param.vibrato", 0.0f));
        layout.add (pb::choiceParam ("mode", "param.mode", { "choice.mode.live", "choice.mode.quality" }, 0));
        return layout;
    }

    StringArray getEditorParameters() const override { return {}; }   // eigener Editor (createEditor)

    // Akzent der Profi-Linie (palette.json): FH Tune
    Colour getPluginColour() const override { return pb::pro::accentFor ("Tune").dark; }

    // Editor der FH Profi-Linie (Source/ProEditor.h). Editor-Bild ohne Host (PB_DEMO): Beispielphrase, Toleranz 10 ct;
    // PB_DEMO_VIEW=graph zeigt den Verlauf (Modus Quality).
    AudioProcessorEditor* createEditor() override
    {
        std::vector<TuneDsp::Frame> demo;
        if (SystemStats::getEnvironmentVariable ("PB_DEMO", {}).isNotEmpty())
        {
            demo = demoHistory();
            if (auto* t = params.getParameter ("tolerance"))
                t->setValueNotifyingHost (t->convertTo0to1 (10.0f));
            if (auto* k = params.getParameter ("scale"))
                k->setValueNotifyingHost (k->convertTo0to1 (1.0f));   // C Dur
            if (SystemStats::getEnvironmentVariable ("PB_DEMO_VIEW", {}) == "graph")
                if (auto* m = params.getParameter ("mode"))
                    m->setValueNotifyingHost (1.0f);
        }
        return new tuneui::Editor (*this, dsp, [this] { return allowedMask(); }, demo);
    }

    // Speed in ms, Toleranz in Cent, Humanize/Vibrato/Doubler/Mix in %, Pitch/Formant in Halbtönen. Tonart, Skala
    // und Modus bleiben beim Standard - sie gehören zum Song bzw. zur Arbeitsweise, nicht zum Klang.
    // Schlüssel = deutscher Name (Wörterbuch in Source/Strings.cpp).
    std::vector<pb::Preset> getFactoryPresets() const override
    {
        return {
            { "Natürlich", "Nur nachhelfen",         { { "speed", 60 }, { "humanize", 80 }, { "tolerance", 30 }, { "vibrato", 100 } } },
            { "Natürlich", "Sanft korrigiert",       { { "speed", 40 }, { "humanize", 60 }, { "tolerance", 15 }, { "vibrato", 90 } } },
            { "Natürlich", "Studio-Gesang",          { { "speed", 25 }, { "humanize", 40 }, { "vibrato", 70 } } },
            { "Natürlich", "Live auf der Bühne",     { { "speed", 30 }, { "humanize", 50 }, { "vibrato", 70 } } },

            { "Hard-Tune", "Roboter",                { { "speed", 0 } } },
            { "Hard-Tune", "Stufen mit Kante",       { { "speed", 8 },  { "vibrato", 5 } } },
            { "Hard-Tune", "Weiche Stufen",          { { "speed", 28 }, { "vibrato", 12 } } },
            { "Hard-Tune", "Hook mit Dopplung",      { { "speed", 4 },  { "doubler", 45 } } },

            { "Doppeln", "Leicht breiter",           { { "speed", 40 }, { "humanize", 50 }, { "vibrato", 70 }, { "doubler", 35 } } },
            { "Doppeln", "Breite Dopplung",          { { "speed", 30 }, { "humanize", 40 }, { "vibrato", 60 }, { "doubler", 70 } } },
            { "Doppeln", "Chor-Hook",                { { "speed", 10 }, { "doubler", 100 } } },

            { "Stimme", "Heller, jünger",            { { "speed", 40 }, { "humanize", 50 }, { "vibrato", 80 }, { "formant", 3 } } },
            { "Stimme", "Dunkler, tiefer",           { { "speed", 40 }, { "humanize", 50 }, { "vibrato", 80 }, { "formant", -3 } } },
            { "Stimme", "Oktave hoch",               { { "speed", 30 }, { "vibrato", 60 }, { "pitch", 12 } } },
            { "Stimme", "Oktave tief",               { { "speed", 30 }, { "vibrato", 60 }, { "pitch", -12 } } },

            { "Effekt", "Zwerg",                     { { "speed", 20 }, { "pitch", 7 },  { "formant", 7 } } },
            { "Effekt", "Monster",                   { { "speed", 20 }, { "pitch", -7 }, { "formant", -6 } } },
            { "Effekt", "Quinte dazu",               { { "speed", 20 }, { "pitch", 7 },  { "mix", 50 } } },
        };
    }

    //--- MIDI: gehaltene Noten geben die Ziele vor (Oktave egal) -------------------------------
    bool acceptsMidi() const override { return true; }

    using pb::Processor::processBlock;
    void processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi) override
    {
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            if (m.isNoteOn())
                held[(size_t) m.getNoteNumber()] = true;
            else if (m.isNoteOff())
                held[(size_t) m.getNoteNumber()] = false;
            else if (m.isAllNotesOff() || m.isAllSoundOff())
                held.fill (false);
        }

        int mask = 0;
        for (int n = 0; n < 128; ++n)
            if (held[(size_t) n])
                mask |= 1 << (n % 12);
        midiMask = mask;

        pb::Processor::processBlock (buffer, midi);
    }

    void prepareDsp (double newSampleRate, int maxBlockSize, int numChannels) override
    {
        dsp.setQualityMode (param ("mode") > 0.5f);
        dsp.prepare (newSampleRate, maxBlockSize, numChannels);
        setDspLatency (dsp.getLatencySamples());
    }

    void resetDsp() override { dsp.reset(); }

    void processDsp (AudioBuffer<float>& buffer) override
    {
        TuneDsp::Settings s;
        s.key = (int) param ("key");
        s.scale = (int) param ("scale");
        s.speedMs = param ("speed");
        s.humanize = param ("humanize");
        s.toleranceCt = param ("tolerance");
        s.vibrato = param ("vibrato");
        s.quality = param ("mode") > 0.5f;
        s.pitchSt = param ("pitch");
        s.formantSt = param ("formant");
        s.doubler = param ("doubler");
        s.mix = param ("mix");
        s.midi = param ("midi") > 0.5f;
        s.midiMask = midiMask.load();
        dsp.process (buffer, s);
        setDspLatency (dsp.getLatencySamples());   // meldet nur bei Änderung (Moduswechsel)
    }

private:
    /** Erlaubte Tonklassen für die Anzeige: gehaltene MIDI-Noten (wenn an) oder die Skala. */
    int allowedMask() const
    {
        if (param ("midi") > 0.5f && midiMask.load() != 0)
            return midiMask.load();
        return TuneDsp::scaleMask ((int) param ("key"), (int) param ("scale"));
    }

    /** Beispielverlauf für Bilder ohne Audio (PB_DEMO): eine kurze Phrase mit Vibrato, korrigiert. */
    static std::vector<TuneDsp::Frame> demoHistory()
    {
        std::vector<TuneDsp::Frame> frames;
        const int notes[] = { 57, 60, 62, 64, 62 };
        const float offsets[] = { -0.35f, 0.25f, -0.2f, 0.4f, -0.1f };
        float glide = 57.0f;
        for (int i = 0; i < 1200; ++i)
        {
            const int part = i / 240;
            if (part >= 5 || i % 240 > 212)
            {
                frames.push_back ({});
                continue;
            }
            const float t = (float) (i % 240) * 0.002f;
            const float sung = (float) notes[part] + offsets[part] * (0.3f + 0.7f * std::exp (-t * 6.0f))
                               + 0.32f * std::sin (MathConstants<float>::twoPi * 5.4f * t) * jmin (1.0f, t * 3.0f);
            glide += 0.25f * ((float) notes[part] - glide);
            frames.push_back ({ sung, glide + 0.15f * (sung - (float) notes[part]), notes[part] });
        }
        return frames;
    }

    TuneDsp dsp;
    std::array<bool, 128> held {};
    std::atomic<int> midiMask { 0 };
};

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TuneProcessor(); }
