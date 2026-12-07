// Messprogramm für FH Tune - läuft im Release-CI, Release nur wenn alles grün ist.
//
// Gemessen wird die Tonhöhe des Ausgangs mit einer eigenen, vom Plugin unabhängigen Messung (normierte
// Differenzfunktion, Zeitbereich). Cent-Fehler = Abstand zur Zielnote, vor und nach dem Plugin.
#include "TuneDsp.h"
#include "PbTest.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace
{
    constexpr double sr = 48000.0;

    double midiToHz (double m) { return 440.0 * std::pow (2.0, (m - 69.0) / 12.0); }
    double cents (double hz, double refHz) { return 1200.0 * std::log2 (hz / refHz); }

    /** Periode in Samples (Bruchteil), 0 = keine klare Tonhöhe. x muss window + maxLag + 2 Samples haben. */
    double periodOf (const float* x, int window, int minLag, int maxLag)
    {
        std::vector<double> d ((size_t) maxLag + 2, 0.0);
        double running = 0.0;
        d[0] = 1.0;
        for (int t = 1; t <= maxLag + 1; ++t)
        {
            double sum = 0.0;
            for (int j = 0; j < window; ++j)
            {
                const double diff = (double) x[j] - x[j + t];
                sum += diff * diff;
            }
            running += sum;
            d[(size_t) t] = running > 0.0 ? sum * t / running : 1.0;
        }

        int best = -1;
        for (int t = minLag; t <= maxLag; ++t)
            if (d[(size_t) t] < 0.15)
            {
                while (t + 1 <= maxLag && d[(size_t) t + 1] < d[(size_t) t])
                    ++t;
                best = t;
                break;
            }
        if (best <= minLag || best >= maxLag)
            return 0.0;

        const double a = d[(size_t) best - 1], b = d[(size_t) best], c = d[(size_t) best + 1];
        const double den = a - 2.0 * b + c;
        return best + (den > 1.0e-12 ? 0.5 * (a - c) / den : 0.0);
    }

    /** Tonhöhenverlauf (MIDI-Kommazahl) eines Kanals: Fenster 'window', Schritt 'hop'. */
    std::vector<double> pitchTrack (const pbtest::Buffer& b, int start, int length, int window = 1536, int hop = 480, int channel = 0)
    {
        std::vector<double> track;
        const int minLag = (int) (sr / 1200.0), maxLag = (int) (sr / 55.0);
        const float* x = b.getReadPointer (channel);
        for (int pos = start; pos + window + maxLag + 2 < start + length && pos + window + maxLag + 2 < b.getNumSamples(); pos += hop)
        {
            const double p = periodOf (x + pos, window, minLag, maxLag);
            if (p > 0.0)
                track.push_back (69.0 + 12.0 * std::log2 (sr / (p * 440.0)));
        }
        return track;
    }

    double mean (const std::vector<double>& v)
    {
        double s = 0.0;
        for (auto x : v) s += x;
        return v.empty() ? 0.0 : s / (double) v.size();
    }

    double stddev (const std::vector<double>& v)
    {
        const double m = mean (v);
        double s = 0.0;
        for (auto x : v) s += (x - m) * (x - m);
        return v.empty() ? 0.0 : std::sqrt (s / (double) v.size());
    }

    /** Mittlere Tonhöhe in Hz eines Abschnitts (Sekunden). */
    double meanHz (const pbtest::Buffer& b, double fromSec, double toSec, int channel = 0)
    {
        const auto t = pitchTrack (b, (int) (fromSec * sr), (int) ((toSec - fromSec) * sr), 1536, 480, channel);
        return t.empty() ? 1.0 : midiToHz (mean (t));
    }

    void run (TuneDsp& dsp, pbtest::Buffer& b, const TuneDsp::Settings& s, int block = 256)
    {
        for (int pos = 0; pos < b.getNumSamples(); pos += block)
        {
            const int n = juce::jmin (block, b.getNumSamples() - pos);
            juce::AudioBuffer<float> view (b.getArrayOfWritePointers(), b.getNumChannels(), pos, n);
            dsp.process (view, s);
        }
    }

    /** Sinus mit veränderlicher Tonhöhe (MIDI-Kommazahl je Zeitpunkt). */
    template <typename PitchAt>
    pbtest::Buffer sweep (double seconds, PitchAt pitchAt, float amp = 0.5f, int channels = 2)
    {
        auto b = pbtest::silence (seconds, sr, channels);
        double phase = 0.0;
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const float v = amp * (float) std::sin (phase);
            for (int ch = 0; ch < channels; ++ch)
                b.setSample (ch, i, v);
            phase += juce::MathConstants<double>::twoPi * midiToHz (pitchAt (i / sr)) / sr;
        }
        return b;
    }

    /** Sprachähnlicher Ton: Pulsfolge (Obertöne 1/k) durch drei Formant-Resonanzen, leichtes Zittern und Hauch. */
    pbtest::Buffer voiceTone (double seconds, double f0)
    {
        auto b = pbtest::silence (seconds, sr, 2);
        juce::Random rng (7);
        double phase = 0.0, jitter = 0.0;

        // Formant-Resonatoren (Vokal "a"): 750, 1250, 2600 Hz
        juce::IIRFilter res[3];
        const double fr[] = { 750.0, 1250.0, 2600.0 }, q[] = { 6.0, 7.0, 8.0 };
        const float g[] = { 1.0f, 0.6f, 0.3f };
        for (int k = 0; k < 3; ++k)
            res[k].setCoefficients (juce::IIRCoefficients::makeBandPass (sr, fr[k], q[k]));

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            jitter += 0.002 * (rng.nextDouble() - 0.5) - 0.001 * jitter;
            const double f = f0 * (1.0 + juce::jlimit (-0.004, 0.004, jitter));
            phase += juce::MathConstants<double>::twoPi * f / sr;
            double src = 0.0;
            for (int k = 1; k * f < 6000.0; ++k)
                src += std::sin (k * phase) / k;
            src += 0.01 * (rng.nextDouble() * 2.0 - 1.0);

            float y = 0.0f;
            for (int k = 0; k < 3; ++k)
                y += g[k] * res[k].processSingleSampleRaw ((float) src);
            b.setSample (0, i, 0.5f * y);
            b.setSample (1, i, 0.5f * y);
        }
        return b;
    }

    /** Spektraler Schwerpunkt (Hz) über die Obertöne von f0 bis 6 kHz. */
    double centroid (const pbtest::Buffer& b, double f0, int start, int length)
    {
        double num = 0.0, den = 0.0;
        for (int k = 1; k * f0 < 6000.0; ++k)
        {
            const double m = pbtest::magnitudeAt (b, k * f0, sr, 0, start, length);
            num += k * f0 * m;
            den += m;
        }
        return den > 0.0 ? num / den : 0.0;
    }

    juce::String ct (double c) { return juce::String (c, 1) + " ct"; }
}

int main()
{
    pbtest::Report r ("FH Tune");

    TuneDsp::Settings base;   // C-Dur, Speed 0 (hart), Humanize 0, Mix 100 %
    base.key = 0;
    base.scale = 1;

    // --- Grundlagen ---------------------------------------------------------------------------------
    {
        TuneDsp dsp;
        dsp.prepare (sr, 512, 2);
        r.check (dsp.getLatencySamples() == 960, "Live: Latenz 20 ms (960 Samples bei 48 kHz), fest und gemeldet");

        auto x = pbtest::silence (0.5, sr);
        run (dsp, x, base);
        r.check (pbtest::peak (x) < 1.0e-6f, "Stille bleibt still");

        auto n = pbtest::noise (1.0, sr, 1.0f);
        run (dsp, n, base);
        r.check (pbtest::allFinite (n) && pbtest::peak (n) < 4.0f, juce::String::fromUTF8 ("lautes Rauschen: keine ungültigen Werte, kein Aufschwingen"));

        TuneDsp dsp44;
        dsp44.prepare (44100.0, 512, 2);
        TuneDsp dsp96;
        dsp96.prepare (96000.0, 512, 2);
        r.check (dsp44.getLatencySamples() == 882 && dsp96.getLatencySamples() == 1920, "Live: Latenz auch bei 44,1 und 96 kHz 20 ms");

        TuneDsp q;
        q.setQualityMode (true);
        q.prepare (sr, 512, 2);
        auto qs = base;
        qs.quality = true;
        auto qx = pbtest::sine (440.0, 0.2, sr, 0.5f);
        run (q, qx, qs);
        r.check (q.getLatencySamples() == 1920, juce::String::fromUTF8 ("Qualitätsmodus: Latenz 40 ms (1920 Samples), gemeldet"));

        // Umschalten im Lauf: Latenz folgt dem Modus
        TuneDsp sw;
        sw.prepare (sr, 512, 2);
        auto sx = pbtest::sine (440.0, 0.2, sr, 0.5f);
        run (sw, sx, qs);
        const int afterQuality = sw.getLatencySamples();
        run (sw, sx, base);
        r.check (afterQuality == 1920 && sw.getLatencySamples() == 960, juce::String::fromUTF8 ("Umschalten Live/Qualität ändert die gemeldete Latenz"));

    }

    // --- Ein sauberer Ton bleibt, wie er ist ---------------------------------------------------------
    {
        TuneDsp dsp;
        dsp.prepare (sr, 512, 2);
        auto x = pbtest::sine (440.0, 2.0, sr, 0.5f);
        const float inRms = pbtest::rmsDb (x, (int) (sr), (int) sr);
        run (dsp, x, base);
        const double hz = meanHz (x, 0.6, 1.9);
        const float outRms = pbtest::rmsDb (x, (int) (sr), (int) sr);
        r.check (std::abs (cents (hz, 440.0)) < 3.0, "A4 sauber bleibt A4: " + ct (cents (hz, 440.0)));
        r.check (std::abs (outRms - inRms) < 1.0f, "Pegel bleibt (" + juce::String (outRms - inRms, 2) + " dB)");
    }

    // --- Verstimmte Sinustöne werden auf die Skala gezogen (C-Dur, hart) ----------------------------
    struct Case { double inMidi; int target; const char* what; };
    const Case cases[] = {
        { 69.58, 69, "A4 +58 ct" },
        { 54.65, 55, "G3 -35 ct" },
        { 64.42, 64, "E4 +42 ct" },
        { 44.70, 45, "A2 -30 ct (tiefe Männerstimme)" },
        { 76.40, 76, "E5 +40 ct (hohe Stimme)" },
    };
    for (const auto& c : cases)
    {
        TuneDsp dsp;
        dsp.prepare (sr, 512, 2);
        auto x = pbtest::sine (midiToHz (c.inMidi), 2.0, sr, 0.5f);
        const double before = cents (meanHz (x, 0.6, 1.9), midiToHz (c.target));
        run (dsp, x, base);
        const double after = cents (meanHz (x, 0.6, 1.9), midiToHz (c.target));
        r.check (std::abs (after) < 5.0 && std::abs (before) > 25.0,
                 juce::String::fromUTF8 ("Sinus ") + juce::String::fromUTF8 (c.what) + " -> " + TuneDsp::noteName (c.target)
                 + ": vorher " + ct (before) + ", nachher " + ct (after));
    }

    // --- Sprachähnlicher Ton (Obertöne, Formanten, Zittern) -----------------------------------------
    {
        TuneDsp dsp;
        dsp.prepare (sr, 512, 2);
        auto x = voiceTone (2.5, midiToHz (56.62));   // A3 -38 ct
        const double before = cents (meanHz (x, 0.6, 2.4), midiToHz (57));
        run (dsp, x, base);
        const double after = cents (meanHz (x, 0.6, 2.4), midiToHz (57));
        r.check (std::abs (after) < 6.0 && std::abs (before) > 25.0,
                 "Sprachton A3 -38 ct -> A3: vorher " + ct (before) + ", nachher " + ct (after));
        r.check (pbtest::allFinite (x) && pbtest::peak (x) < 1.5f, juce::String::fromUTF8 ("Sprachton: Ausgang gültig, Pegel im Rahmen"));
    }

    // --- Moll-Skala in anderer Tonart: Ziel muss in der Skala liegen --------------------------------
    {
        TuneDsp dsp;
        dsp.prepare (sr, 512, 2);
        auto s = base;
        s.key = 9;    // A
        s.scale = 2;  // Moll: A B C D E F G - kein F#
        auto x = pbtest::sine (midiToHz (66.3), 2.0, sr, 0.5f);   // F#4 +30 ct -> G4 (F# ist nicht in a-Moll, G näher als F)
        run (dsp, x, s);
        const double after = cents (meanHz (x, 0.6, 1.9), midiToHz (67));
        r.check (std::abs (after) < 5.0, "a-Moll: F#4 +30 ct -> G4 (" + ct (after) + ")");
    }

    // --- Vibrato: hart entfernt, mit Humanize erhalten (Mittellage korrigiert) ----------------------
    {
        const auto vib = [] (double t) { return 69.3 + 0.5 * std::sin (juce::MathConstants<double>::twoPi * 5.5 * t); };
        auto ref = sweep (3.0, vib);
        const auto inTrack = pitchTrack (ref, (int) (0.8 * sr), (int) (2.0 * sr), 1024, 240);
        const double inDepth = stddev (inTrack);

        TuneDsp hard;
        hard.prepare (sr, 512, 2);
        auto x = sweep (3.0, vib);
        run (hard, x, base);
        const auto hardTrack = pitchTrack (x, (int) (0.8 * sr), (int) (2.0 * sr), 1024, 240);
        r.check (stddev (hardTrack) < 0.45 * inDepth && std::abs (mean (hardTrack) - 69.0) < 0.08,
                 "Hart: Vibrato von " + ct (inDepth * 100.0) + " auf " + ct (stddev (hardTrack) * 100.0)
                 + " (Streuung), Mitte " + ct ((mean (hardTrack) - 69.0) * 100.0));

        TuneDsp human;
        human.prepare (sr, 512, 2);
        auto s = base;
        s.vibrato = 1.0f;
        auto y = sweep (3.0, vib);
        run (human, y, s);
        const auto humanTrack = pitchTrack (y, (int) (0.8 * sr), (int) (2.0 * sr), 1024, 240);
        r.check (stddev (humanTrack) > 0.6 * inDepth && std::abs (mean (humanTrack) - 69.0) < 0.08,
                 "Vibrato 100 %: Vibrato bleibt (" + ct (stddev (humanTrack) * 100.0) + " von " + ct (inDepth * 100.0)
                 + "), Mitte korrigiert von +30 ct auf " + ct ((mean (humanTrack) - 69.0) * 100.0));
    }

    // --- Speed: weich gleitet langsam ins Ziel, hart sofort ----------------------------------------
    {
        const auto measure = [] (float speedMs, double& early, double& late)
        {
            TuneDsp dsp;
            dsp.prepare (sr, 512, 2);
            TuneDsp::Settings s;
            s.scale = 1;
            s.speedMs = speedMs;
            auto x = pbtest::sine (midiToHz (69.45), 2.5, sr, 0.5f);   // A4 +45 ct
            run (dsp, x, s);
            early = cents (meanHz (x, 0.05, 0.14), 440.0);
            late = cents (meanHz (x, 1.8, 2.4), 440.0);
        };
        double hardEarly = 0, hardLate = 0, softEarly = 0, softLate = 0;
        measure (0.0f, hardEarly, hardLate);
        measure (300.0f, softEarly, softLate);
        r.check (std::abs (hardEarly) < 10.0, "Speed 0: nach 50-140 ms schon im Ziel (" + ct (hardEarly) + ")");
        r.check (softEarly > 20.0 && std::abs (softLate) < 5.0,
                 "Speed 300 ms: anfangs noch " + ct (softEarly) + ", nach 2 s " + ct (softLate));
    }

    // --- Pitch-Shift und Formant-Shift getrennt ----------------------------------------------------
    {
        // Mit Sprachton: PSOLA setzt Stimmimpulse neu - ein reiner Sinus hat keine, eine Oktave höher löscht er sich aus
        for (float st : { 12.0f, -12.0f, 5.0f, -7.0f })
        {
            TuneDsp dsp;
            dsp.prepare (sr, 512, 2);
            auto s = base;
            s.scale = 0;  // chromatisch
            s.pitchSt = st;
            auto x = voiceTone (2.0, 220.0);
            run (dsp, x, s);
            const double want = 220.0 * std::pow (2.0, st / 12.0);
            const double err = cents (meanHz (x, 0.6, 1.9), want);
            r.check (std::abs (err) < 5.0, "Sprachton A3, Pitch " + juce::String (st, 0) + juce::String::fromUTF8 (" Halbtöne: ") + ct (err) + " neben dem Ziel");
        }

        // Formanten: Schwerpunkt der Obertöne wandert, Tonhöhe bleibt; Pitch-Shift lässt die Formanten stehen
        const double f0 = 220.0;
        const int a = (int) (0.8 * sr), len = (int) (1.2 * sr);
        auto s = base;
        s.scale = 0;

        auto dry = voiceTone (2.2, f0);
        TuneDsp ref;
        ref.prepare (sr, 512, 2);
        run (ref, dry, s);
        const double c0 = centroid (dry, f0, a, len);

        TuneDsp fdsp;
        fdsp.prepare (sr, 512, 2);
        auto fx = voiceTone (2.2, f0);
        auto sf = s;
        sf.formantSt = 4.0f;
        run (fdsp, fx, sf);
        const double c1 = centroid (fx, f0, a, len);
        const double pf = cents (meanHz (fx, 0.8, 2.0), f0);
        r.check (c1 > c0 * 1.15 && std::abs (pf) < 6.0,
                 "Formant +4: Schwerpunkt " + juce::String (c0, 0) + " -> " + juce::String (c1, 0) + juce::String::fromUTF8 (" Hz, Tonhöhe bleibt (") + ct (pf) + ")");

        TuneDsp pdsp;
        pdsp.prepare (sr, 512, 2);
        auto px = voiceTone (2.2, f0);
        auto sp = s;
        sp.pitchSt = 4.0f;
        run (pdsp, px, sp);
        const double f1 = f0 * std::pow (2.0, 4.0 / 12.0);
        const double c2 = centroid (px, f1, a, len);
        const double pp = cents (meanHz (px, 0.8, 2.0), f1);
        r.check (std::abs (c2 / c0 - 1.0) < 0.12 && std::abs (pp) < 6.0,
                 juce::String::fromUTF8 ("Pitch +4: Tonhöhe ") + ct (pp) + " neben dem Ziel, Formanten bleiben (Schwerpunkt " + juce::String (c2, 0) + " Hz)");
    }

    // --- MIDI-Zielnoten ---------------------------------------------------------------------------
    {
        TuneDsp dsp;
        dsp.prepare (sr, 512, 2);
        auto s = base;
        s.midi = true;
        s.midiMask = 1 << 4;   // E gehalten
        auto x = pbtest::sine (440.0, 2.0, sr, 0.5f);
        run (dsp, x, s);
        const double err = cents (meanHz (x, 0.6, 1.9), midiToHz (64));
        r.check (std::abs (err) < 5.0, "MIDI: E gehalten, A4 gesungen -> E4 (" + ct (err) + ")");

        TuneDsp none;
        none.prepare (sr, 512, 2);
        s.midiMask = 0;
        auto y = pbtest::sine (midiToHz (69.4), 2.0, sr, 0.5f);
        run (none, y, s);
        const double err2 = cents (meanHz (y, 0.6, 1.9), 440.0);
        r.check (std::abs (err2) < 5.0, "MIDI ohne gehaltene Note: Skala gilt (" + ct (err2) + ")");
    }

    // --- Doubler ----------------------------------------------------------------------------------
    {
        TuneDsp dsp;
        dsp.prepare (sr, 512, 2);
        auto s = base;
        s.doubler = 1.0f;
        auto x = voiceTone (2.0, 220.0);
        run (dsp, x, s);
        const int a = (int) (0.8 * sr), len = (int) sr;
        double diff = 0.0, sum = 0.0;
        for (int i = a; i < a + len; ++i)
        {
            const double d = x.getSample (0, i) - x.getSample (1, i);
            diff += d * d;
            sum += (double) x.getSample (0, i) * x.getSample (0, i);
        }
        const double sideDb = 10.0 * std::log10 (diff / juce::jmax (1.0e-12, sum));
        r.check (sideDb > -20.0 && pbtest::allFinite (x) && pbtest::peak (x) < 1.5f,
                 "Doubler: links und rechts verschieden (Seite " + juce::String (sideDb, 1) + " dB), Pegel im Rahmen");
        const double err = cents (meanHz (x, 0.8, 1.8), 220.0);
        r.check (std::abs (err) < 10.0, juce::String::fromUTF8 ("Doubler: Tonhöhe bleibt (") + ct (err) + ")");
    }

    // --- Toleranz: nahe Töne bleiben, weite werden korrigiert (C-Dur, hart) -----------------------
    {
        const auto runTol = [] (double inMidi, float tolCt)
        {
            TuneDsp dsp;
            dsp.prepare (sr, 512, 2);
            TuneDsp::Settings s;
            s.scale = 1;
            s.toleranceCt = tolCt;
            auto x = pbtest::sine (midiToHz (inMidi), 2.0, sr, 0.5f);
            run (dsp, x, s);
            return cents (meanHz (x, 0.6, 1.9), 440.0);
        };
        const double near = runTol (69.25, 40.0f), far = runTol (69.70, 40.0f), nearHard = runTol (69.25, 0.0f);
        r.check (std::abs (near - 25.0) < 4.0 && std::abs (far) < 5.0 && std::abs (nearHard) < 5.0,
                 "Toleranz 40 ct: A4 +25 ct bleibt (" + ct (near) + "), A4 +70 ct -> " + ct (far) + "; Toleranz 0: +25 ct -> " + ct (nearHard));
    }

    // --- Humanize: gehaltene Töne dürfen sich bewegen, der Einsatz sitzt trotzdem ------------------
    {
        // A4 +40 ct, nach 0,4 s langsames Wandern um +-25 ct (0,8 Hz)
        const auto wander = [] (double t) { return 69.4 + (t > 0.4 ? 0.25 * std::sin (juce::MathConstants<double>::twoPi * 0.8 * (t - 0.4)) : 0.0); };
        const auto measure = [&] (float humanize, double& early, double& spread)
        {
            TuneDsp dsp;
            dsp.prepare (sr, 512, 2);
            auto s = base;
            s.speedMs = 15.0f;
            s.humanize = humanize;
            auto x = sweep (3.0, wander);
            run (dsp, x, s);
            early = cents (meanHz (x, 0.08, 0.2), 440.0);
            spread = stddev (pitchTrack (x, (int) (1.0 * sr), (int) (1.9 * sr), 1024, 240)) * 100.0;
        };
        double e0 = 0, s0 = 0, e1 = 0, s1 = 0;
        measure (0.0f, e0, s0);
        measure (1.0f, e1, s1);
        r.check (std::abs (e1) < 10.0 && s1 > 2.0 * s0 + 3.0,
                 "Humanize 100 %: Einsatz " + ct (e1) + ", langes Wandern bleibt (" + ct (s1) + " statt " + ct (s0) + " Streuung)");
    }

    // --- Qualitätsmodus misst besser als Live ---------------------------------------------------
    {
        // 1) sehr tiefe Stimme (C2 -30 ct, hart): Anteil außerhalb des Grundtons (Nebengeräusch). Live hat bei C2
        //    weniger als zwei Perioden Vorausschau (Grains mit flacher Mitte), Qualität volle Grains.
        const auto purity = [] (bool quality)
        {
            TuneDsp dsp;
            dsp.setQualityMode (quality);
            dsp.prepare (sr, 512, 2);
            TuneDsp::Settings s;
            s.scale = 1;
            s.quality = quality;
            auto x = pbtest::sine (midiToHz (35.7), 2.5, sr, 0.5f);
            run (dsp, x, s);
            const int a = (int) (1.0 * sr), len = (int) (1.2 * sr);
            const double fund = pbtest::magnitudeAt (x, midiToHz (36), sr, 0, a, len);
            const double total = pbtest::rms (x, a, len);
            const double rest = juce::jmax (1.0e-12, total * total - 0.5 * fund * fund);
            return 10.0 * std::log10 (rest / (total * total));
        };
        const double pLive = purity (false), pQual = purity (true);
        r.check (pQual < pLive - 3.0,
                 juce::String::fromUTF8 ("Qualität: sehr tiefe Stimme C2 sauberer - Nebengeräusch ") + juce::String (pLive, 1) + " dB (Live) -> "
                 + juce::String (pQual, 1) + juce::String::fromUTF8 (" dB (Qualität)"));

        // 2) Hard-Tune auf Vibrato: in beiden Modi glatt (der Grain-Abstand kommt direkt aus der Zieltonhöhe)
        const auto vib = [] (double t) { return 69.3 + 0.5 * std::sin (juce::MathConstants<double>::twoPi * 5.5 * t); };
        const auto residual = [&] (bool quality)
        {
            TuneDsp dsp;
            dsp.setQualityMode (quality);
            dsp.prepare (sr, 512, 2);
            auto s = base;
            s.quality = quality;
            auto x = sweep (3.0, vib);
            run (dsp, x, s);
            return stddev (pitchTrack (x, (int) (0.8 * sr), (int) (2.0 * sr), 1024, 240)) * 100.0;
        };
        const double rLive = residual (false), rQual = residual (true);
        r.check (rQual < rLive + 1.0 && rLive < 3.0,
                 juce::String::fromUTF8 ("Hard-Tune auf Vibrato in beiden Modi glatt - Rest ") + ct (rLive) + " (Live) -> " + ct (rQual) + juce::String::fromUTF8 (" (Qualität)"));
    }

    // --- Tiefe Stimmen (C2 bis C3): Cent-Fehler, keine Oktavsprünge, keine Aussetzer, beide Modi -----
    // Sprachton mit Formanten bei 750/1250/2600 Hz: der Grundton ist schwach, die Obertöne stark - der
    // typische Fall für Oktavfehler der Erkennung.
    {
        struct Low { double inMidi; int target; const char* what; };
        const Low lows[] = {
            { 35.65, 36, "C2 -35 ct (65 Hz)" },
            { 40.40, 40, "E2 +40 ct (82 Hz)" },
            { 43.30, 43, "G2 +30 ct (98 Hz)" },
            { 44.60, 45, "A2 -40 ct (110 Hz)" },
            { 48.45, 48, "C3 +45 ct (131 Hz)" },
        };
        for (bool quality : { false, true })
        {
            for (const auto& c : lows)
            {
                TuneDsp dsp;
                dsp.setQualityMode (quality);
                dsp.prepare (sr, 512, 2);
                auto s = base;
                s.quality = quality;
                auto x = voiceTone (2.6, midiToHz (c.inMidi));
                const double before = cents (meanHz (x, 0.5, 2.5), midiToHz (c.target));
                run (dsp, x, s);

                const auto track = pitchTrack (x, (int) (0.5 * sr), (int) (2.0 * sr), 2048, 480);
                double worst = 0.0;
                for (auto p : track)
                    worst = juce::jmax (worst, std::abs (p - c.target) * 100.0);
                const double after = track.empty() ? 9999.0 : (mean (track) - c.target) * 100.0;
                const bool complete = track.size() >= (size_t) ((2.0 * sr - 2048 - sr / 55.0) / 480.0) - 2;

                // Aussetzer: kein 20-ms-Abschnitt mehr als 9 dB unter dem Median
                std::vector<float> levels;
                for (int pos = (int) (0.5 * sr); pos + 960 < (int) (2.5 * sr); pos += 960)
                    levels.push_back (pbtest::rmsDb (x, pos, 960));
                auto sorted = levels;
                std::sort (sorted.begin(), sorted.end());
                const float median = sorted[sorted.size() / 2], lowest = sorted.front();

                r.check (std::abs (after) < 6.0 && worst < 50.0 && complete && lowest > median - 9.0f,
                         juce::String::fromUTF8 (quality ? "Qualität" : "Live") + ", tiefe Stimme " + juce::String::fromUTF8 (c.what)
                         + ": vorher " + ct (before) + ", nachher " + ct (after) + juce::String::fromUTF8 (", größte Abweichung ")
                         + ct (worst) + ", tiefster Abschnitt " + juce::String (lowest - median, 1) + " dB");
            }
        }

        // Pitch-Shift bei tiefer Stimme: Tonhöhe stimmt, Formanten bleiben (Schwerpunkt der Obertöne)
        for (bool quality : { false, true })
        {
            const double f0 = 98.0;
            const int a = (int) (0.8 * sr), len = (int) (1.2 * sr);
            auto s = base;
            s.scale = 0;
            s.quality = quality;

            TuneDsp ref;
            ref.setQualityMode (quality);
            ref.prepare (sr, 512, 2);
            auto dry = voiceTone (2.2, f0);
            run (ref, dry, s);
            const double c0 = centroid (dry, f0, a, len);

            TuneDsp dsp;
            dsp.setQualityMode (quality);
            dsp.prepare (sr, 512, 2);
            auto x = voiceTone (2.2, f0);
            s.pitchSt = 5.0f;
            run (dsp, x, s);
            const double f1 = f0 * std::pow (2.0, 5.0 / 12.0);
            const double c1 = centroid (x, f1, a, len);
            const double err = cents (meanHz (x, 0.8, 2.0), f1);
            r.check (std::abs (err) < 6.0 && std::abs (c1 / c0 - 1.0) < 0.15,
                     juce::String::fromUTF8 (quality ? "Qualität" : "Live") + juce::String::fromUTF8 (", G2 +5 Halbtöne: ") + ct (err)
                     + " neben dem Ziel, Formanten bleiben (Schwerpunkt " + juce::String (c0, 0) + " -> " + juce::String (c1, 0) + " Hz)");
        }
    }

    // --- Keine Sprünge beim Umschalten, Mono, Nachklang ------------------------------------------
    {
        TuneDsp dsp;
        dsp.prepare (sr, 512, 2);
        auto x = sweep (3.0, [] (double t) { return 66.0 + 6.0 * t; });   // langsamer Glide über 18 Halbtöne
        auto s = base;
        for (int pos = 0, blk = 0; pos < x.getNumSamples(); pos += 256, ++blk)
        {
            s.key = (blk / 40) % 12;
            s.scale = (blk / 25) % 10;
            s.speedMs = (blk % 60 < 30) ? 0.0f : 80.0f;
            s.formantSt = (blk / 50) % 2 == 0 ? 0.0f : 3.0f;
            const int n = juce::jmin (256, x.getNumSamples() - pos);
            juce::AudioBuffer<float> view (x.getArrayOfWritePointers(), 2, pos, n);
            dsp.process (view, s);
        }
        float maxStep = 0.0f;
        for (int i = 1; i < x.getNumSamples(); ++i)
            maxStep = juce::jmax (maxStep, std::abs (x.getSample (0, i) - x.getSample (0, i - 1)));
        // ein Sinus mit 0,5 bei bis zu 1,3 kHz ändert sich höchstens um ~0,09 je Sample
        r.check (pbtest::allFinite (x) && maxStep < 0.2f,
                 juce::String::fromUTF8 ("Glide mit Umschalten (Tonart, Skala, Speed, Formant): kein Knacks (größter Schritt ")
                 + juce::String (maxStep, 3) + ")");

        TuneDsp mono;
        mono.prepare (sr, 512, 1);
        auto m = pbtest::sine (midiToHz (69.45), 2.0, sr, 0.5f, 1);
        auto ms = base;
        ms.doubler = 0.5f;
        run (mono, m, ms);
        const double err = cents (meanHz (m, 0.6, 1.9), 440.0);
        r.check (std::abs (err) < 6.0 && pbtest::allFinite (m), "Mono mit Doubler: A4 +45 ct -> A4 (" + ct (err) + ")");

        TuneDsp tail;
        tail.prepare (sr, 512, 2);
        auto t = pbtest::sine (440.0, 1.5, sr, 0.5f);
        for (int i = (int) sr; i < t.getNumSamples(); ++i)
        {
            t.setSample (0, i, 0.0f);
            t.setSample (1, i, 0.0f);
        }
        run (tail, t, base);
        r.check (pbtest::peak (t, (int) (1.1 * sr)) < 1.0e-5f, "nach dem Ton: Stille nach 100 ms");
    }

    return r.finish();
}
