#include "TuneDsp.h"

#include <cmath>

//==============================================================================
// Tonhöhenerkennung

void PitchDetector::prepare (double newSampleRate, double minHz, double maxHz)
{
    sampleRate = newSampleRate;
    minLag = juce::jmax (2, (int) std::floor (sampleRate / maxHz));
    maxLag = (int) std::ceil (sampleRate / minHz);
    fftSize = (int) juce::nextPowerOfTwo (2 * maxLag);
    fft = std::make_unique<juce::dsp::FFT> ((int) std::round (std::log2 ((double) fftSize)));
    fa.assign ((size_t) (2 * fftSize), 0.0f);
    fb.assign ((size_t) (2 * fftSize), 0.0f);
    prefix.assign ((size_t) (2 * maxLag + 2), 0.0);
    diff.assign ((size_t) (maxLag + 2), 0.0);
}

double PitchDetector::analyse (const float* data, int window, int lagMax, float& quality)
{
    quality = 0.0f;
    lagMax = juce::jlimit (minLag + 2, maxLag, lagMax);
    window = juce::jlimit (minLag, maxLag, window);
    const int total = window + lagMax;

    prefix[0] = 0.0;
    for (int i = 0; i < total; ++i)
        prefix[(size_t) i + 1] = prefix[(size_t) i] + (double) data[i] * data[i];

    const double e0 = prefix[(size_t) window];
    if (e0 / window < 1.0e-7)   // leiser als etwa -70 dBFS: keine Tonhöhe
        return 0.0;

    // Kreuzkorrelation r(t) = sum_{j<W} x[j] x[j+t] über FFT (ohne Umlauf, da fftSize >= total)
    std::fill (fa.begin(), fa.end(), 0.0f);
    std::fill (fb.begin(), fb.end(), 0.0f);
    std::copy (data, data + total, fa.begin());
    std::copy (data, data + window, fb.begin());
    fft->performRealOnlyForwardTransform (fa.data());
    fft->performRealOnlyForwardTransform (fb.data());
    for (int k = 0; k < fftSize; ++k)
    {
        const float ar = fa[(size_t) (2 * k)], ai = fa[(size_t) (2 * k + 1)];
        const float br = fb[(size_t) (2 * k)], bi = fb[(size_t) (2 * k + 1)];
        fa[(size_t) (2 * k)]     = br * ar + bi * ai;
        fa[(size_t) (2 * k + 1)] = br * ai - bi * ar;
    }
    fft->performRealOnlyInverseTransform (fa.data());

    // Skalierung der inversen FFT unabhängig von der Implementierung: r(0) muss e0 sein
    if (fa[0] <= 0.0f)
        return 0.0;
    const double scale = e0 / fa[0];

    // Differenzfunktion und kumulativ normierte Differenz (YIN)
    double running = 0.0;
    diff[0] = 1.0;
    for (int t = 1; t <= lagMax; ++t)
    {
        const double et = prefix[(size_t) (t + window)] - prefix[(size_t) t];
        const double d = juce::jmax (0.0, e0 + et - 2.0 * scale * fa[(size_t) t]);
        running += d;
        diff[(size_t) t] = running > 0.0 ? d * t / running : 1.0;
    }

    constexpr double threshold = 0.12;
    int best = -1;
    for (int t = minLag; t < lagMax; ++t)
    {
        if (diff[(size_t) t] < threshold)
        {
            while (t + 1 < lagMax && diff[(size_t) t + 1] < diff[(size_t) t])
                ++t;
            best = t;
            break;
        }
    }

    if (best < 0)
    {
        best = minLag;
        for (int t = minLag; t < lagMax; ++t)
            if (diff[(size_t) t] < diff[(size_t) best])
                best = t;
        if (diff[(size_t) best] > 0.3)
        {
            quality = (float) (1.0 - diff[(size_t) best]);
            return 0.0;
        }
    }

    // Oktavfehler nach oben (halbe Periode erkannt): bei tiefen Stimmen ist der Grundton oft schwach und die
    // zweite Harmonische stark. Ist die doppelte Periode deutlich periodischer, gilt sie (auch dreifach).
    for (int mult : { 2, 3 })
    {
        const int centre = best * mult, span = juce::jmax (2, centre / 25);
        if (centre + span >= lagMax)
            break;
        int cand = centre - span;
        for (int t = centre - span; t <= centre + span; ++t)
            if (diff[(size_t) t] < diff[(size_t) cand])
                cand = t;
        // nur wenn die kurze Periode selbst unsauber war - bei sauberen Tönen sind alle Vielfachen gleich gut
        if (diff[(size_t) best] > 0.04 && diff[(size_t) cand] < 0.5 * diff[(size_t) best] && diff[(size_t) cand] < threshold)
        {
            best = cand;
            break;
        }
    }

    if (best <= minLag || best >= lagMax - 1)
        return 0.0;

    // Parabel durch das Minimum: Periode mit Bruchteil
    const double a = diff[(size_t) best - 1], b = diff[(size_t) best], c = diff[(size_t) best + 1];
    const double denom = a - 2.0 * b + c;
    const double delta = denom > 1.0e-12 ? juce::jlimit (-1.0, 1.0, 0.5 * (a - c) / denom) : 0.0;
    quality = (float) juce::jlimit (0.0, 1.0, 1.0 - b);
    return best + delta;
}

//==============================================================================
// Skalen

juce::StringArray TuneDsp::keyNames()
{
    return { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
}

juce::StringArray TuneDsp::scaleNames()
{
    // Schlüssel für das Wörterbuch (Source/Strings.cpp); Reihenfolge nie ändern (gespeichert wird der Index)
    return { "choice.scale.chromatic", "choice.scale.major", "choice.scale.minor", "choice.scale.harmonicMinor",
             "choice.scale.majorPenta", "choice.scale.minorPenta", "choice.scale.blues", "choice.scale.dorian",
             "choice.scale.phrygian", "choice.scale.mixolydian" };
}

int TuneDsp::scaleMask (int key, int scale)
{
    static constexpr int intervals[] = {
        0xFFF,                                                          // Chromatisch
        (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11),   // Dur
        (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10),   // Moll
        (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 11),   // Harmonisch Moll
        (1 << 0) | (1 << 2) | (1 << 4) | (1 << 7) | (1 << 9),                          // Dur-Pentatonik
        (1 << 0) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 10),                         // Moll-Pentatonik
        (1 << 0) | (1 << 3) | (1 << 5) | (1 << 6) | (1 << 7) | (1 << 10),              // Blues
        (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 10),   // Dorisch
        (1 << 0) | (1 << 1) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10),   // Phrygisch
        (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 10),   // Mixolydisch
    };
    const int rel = intervals[juce::jlimit (0, (int) std::size (intervals) - 1, scale)];
    key = ((key % 12) + 12) % 12;
    return ((rel << key) | (rel >> (12 - key))) & 0xFFF;
}

juce::String TuneDsp::noteName (int midiNote)
{
    if (midiNote < 0)
        return "-";
    return keyNames()[midiNote % 12] + juce::String (midiNote / 12 - 1);
}

//==============================================================================

void TuneDsp::prepare (double newSampleRate, int, int numChannels)
{
    sampleRate = newSampleRate;
    numCh = juce::jlimit (1, 2, numChannels);

    hop = juce::jmax (16, (int) std::round (0.002 * sampleRate));
    detector.prepare (sampleRate, 50.0, 1100.0);   // bis unter C2 (65 Hz)
    configure();

    // Ring für den größeren (Qualitäts-)Modus, damit das Umschalten nichts neu anlegen muss
    ringSize = (int) juce::nextPowerOfTwo (detector.getMaxLength() + 2 * latencyFor (sampleRate, true) + (int) (0.04 * sampleRate)
                                           + 2 * detector.getMaxLag() + 256);
    ringMask = ringSize - 1;

    for (auto& c : in)
        c.assign ((size_t) ringSize, 0.0f);
    mono.assign ((size_t) ringSize, 0.0f);
    lowpassed.assign ((size_t) ringSize, 0.0f);
    analysis.assign ((size_t) detector.getMaxLength() + 4, 0.0f);
    marks.assign (512, {});

    for (auto* s : { &mainStream, &doubleA, &doubleB })
    {
        for (auto& c : s->ola)
            c.assign ((size_t) ringSize, 0.0f);
        s->wsum.assign ((size_t) ringSize, 0.0f);
    }
    doubleA.mono = doubleB.mono = true;

    mixValue.reset (sampleRate, 0.03);
    doublerValue.reset (sampleRate, 0.05);
    reset();
}

int TuneDsp::latencyFor (double sr, bool quality)
{
    // Live 20 ms: ein Grain braucht mindestens eine Periode Vorausschau, bei C2 (65 Hz) sind das 15 ms
    return (int) std::round ((quality ? 0.040 : 0.020) * sr);
}

void TuneDsp::configure()
{
    latency = latencyFor (sampleRate, qualityMode);
    halfMax = latency / 2 - 2;
    // Stimmlose Abschnitte (Rauschen, Konsonanten) in beiden Modi mit 10-ms-Fenstern
    unvoicedHop = juce::jmin (halfMax, (int) std::round (0.005 * sampleRate) - 2);
}

void TuneDsp::reset()
{
    for (auto& c : in)
        std::fill (c.begin(), c.end(), 0.0f);
    std::fill (mono.begin(), mono.end(), 0.0f);
    std::fill (lowpassed.begin(), lowpassed.end(), 0.0f);
    for (auto* s : { &mainStream, &doubleA, &doubleB })
    {
        for (auto& c : s->ola)
            std::fill (c.begin(), c.end(), 0.0f);
        std::fill (s->wsum.begin(), s->wsum.end(), 0.0f);
        s->nextSyn = 0.0;
        s->lastExact = -1.0e18;
    }

    written = 0;
    hopCounter = 0;
    markHead = markCount = 0;
    lastMarkPos = 0;
    shiftHead = shiftCount = 0;
    detCentre = 0.0;
    lp1 = lp2 = 0.0f;
    period = 0.0;
    voiced = false;
    missCount = 0;
    octaveCount = 0;
    target = -1;
    heldTarget = -1;
    unvoicedTime = 1.0;
    shift = 0.0;
    correction = noteAge = pitchNow = noteSmooth = centre1 = centre2 = 0.0;
    mixValue.setCurrentAndTargetValue (cur.mix);
    doublerValue.setCurrentAndTargetValue (cur.doubler);
    fifo.reset();
    lastInput = 0.0f;
    lastTarget = -1;
}

int TuneDsp::popFrames (Frame* dest, int maxFrames)
{
    const auto scope = fifo.read (juce::jmin (maxFrames, fifo.getNumReady()));
    int n = 0;
    for (int i = 0; i < scope.blockSize1; ++i) dest[n++] = frames[(size_t) (scope.startIndex1 + i)];
    for (int i = 0; i < scope.blockSize2; ++i) dest[n++] = frames[(size_t) (scope.startIndex2 + i)];
    return n;
}

float TuneDsp::readInterpolated (const std::vector<float>& ring, double pos) const noexcept
{
    const auto i = (int64_t) std::floor (pos);
    const auto frac = (float) (pos - (double) i);
    const float a = ring[(size_t) (i & ringMask)], b = ring[(size_t) ((i + 1) & ringMask)];
    return a + frac * (b - a);
}

//==============================================================================

int TuneDsp::chooseTarget (double pitch, int current) const
{
    int mask = (cur.midi && cur.midiMask != 0) ? cur.midiMask : scaleMask (cur.key, cur.scale);
    if (mask == 0)
        mask = 0xFFF;

    const int base = (int) std::round (pitch);
    int best = -1;
    double bestDist = 1.0e9;
    for (int k = base - 12; k <= base + 12; ++k)
    {
        if (k < 0 || k > 127 || ((mask >> (k % 12)) & 1) == 0)
            continue;
        const double d = std::abs (pitch - k);
        if (d < bestDist)
        {
            bestDist = d;
            best = k;
        }
    }

    // Hysterese: die bisherige Note bleibt, solange sie kaum schlechter passt (kein Flattern bei Vibrato)
    if (current >= 0 && ((mask >> (current % 12)) & 1) != 0 && std::abs (pitch - current) < bestDist + 0.12)
        return current;
    return best;
}

void TuneDsp::runDetector()
{
    int window = detector.getMaxLag(), lagMax = detector.getMaxLag();
    if (voiced && period > 0.0)
    {
        // Kürzeres Fenster um die bekannte Periode: aktueller und weniger rechenintensiv
        lagMax = juce::jmin (detector.getMaxLag(), (int) std::ceil (2.3 * period));
        window = juce::jlimit (detector.getMinLag() * 2, detector.getMaxLag(), (int) std::ceil (2.0 * period));
    }

    // Live: Fenster endet beim neuesten Sample. Qualität: Fenster mittig auf dem Grain, das gerade gesetzt wird
    // (die Vorausschau reicht dafür) - die Korrektur trifft dann genau die Periode, an der gemessen wurde.
    const int total = window + lagMax;
    // (Mitte der Messung knapp eine Messpause vor dem Grain, damit jedes Grain schon seinen eigenen Messwert hat)
    const int back = qualityMode ? juce::jmax (0, halfMax - hop - lagMax - window / 2) : 0;
    const int64_t start = written - back - total;
    for (int i = 0; i < total; ++i)
        analysis[(size_t) i] = mono[(size_t) ((start + i) & ringMask)];

    float quality = 0.0f;
    double p = detector.analyse (analysis.data(), window, lagMax, quality);
    // Zeitpunkt, für den die Messung gilt: Mitte des verglichenen Abschnitts (Fenster plus eine Periode)
    detCentre = (double) start + 0.5 * (window + (p > 0.0 ? p : (double) lagMax));

    // Oktavsprung gegenüber der letzten Periode erst glauben, wenn er 30 ms anhält - einzelne Fehlgriffe der
    // Erkennung (halbe/doppelte Periode) würden sonst als hörbarer Sprung um eine Oktave korrigiert
    if (p > 0.0 && voiced && period > 0.0)
    {
        const double r = p / period;
        const bool octave = std::abs (r - 0.5) < 0.06 || std::abs (r - 2.0) < 0.24 || std::abs (r - 1.0 / 3.0) < 0.04;
        if (octave && ++octaveCount * hop < (int) (0.030 * sampleRate))
            p = period;
        else if (! octave)
            octaveCount = 0;
        else
            octaveCount = 0;   // Sprung bestätigt
    }
    updateControl (p > 0.0, p);
}

void TuneDsp::updateControl (bool voicedNow, double newPeriod)
{
    const double dt = hop / sampleRate;
    const auto coeff = [dt] (double ms) { return ms <= 0.0 ? 1.0 : 1.0 - std::exp (-dt / (ms * 0.001)); };

    Frame frame;

    if (voicedNow)
    {
        missCount = 0;
        const double pitch = 69.0 + 12.0 * std::log2 (sampleRate / (newPeriod * 440.0));

        if (! voiced)
        {
            voiced = true;
            noteSmooth = centre1 = centre2 = pitch;
            correction = 0.0;   // Einsatz: vom gesungenen Ton aus ins Ziel (bei Speed 0 sofort)
            noteAge = 0.0;
            target = chooseTarget (pitch, -1);

            // Nur kurz unterbrochen (Konsonant, Atemgeräusch mitten im Ton) und derselbe Ton: dort weitermachen,
            // wo die Ausgabe war - sonst rutscht jede Silbe erst von unten/oben neu ins Ziel (Ruckeln)
            if (heldTarget >= 0 && unvoicedTime < 0.12 && chooseTarget (pitch, heldTarget) == heldTarget)
            {
                target = heldTarget;
                correction = heldOutput - pitch;
                noteAge = heldAge;
            }
        }

        period = newPeriod;
        pitchNow = pitch;
        noteSmooth += coeff (25.0) * (pitch - noteSmooth);

        const int newTarget = chooseTarget (noteSmooth, target);
        if (newTarget != target)
        {
            // neue Note: Mittellage neu (sonst schwingt das Vibrato über); die Korrektur setzt dort an,
            // wo die Ausgabe gerade war, und gleitet dann mit Speed ins neue Ziel
            const double previousOut = centre2 + correction;
            target = newTarget;
            centre1 = centre2 = pitch;
            correction = previousOut - centre2;
            noteAge = 0.0;
        }
        noteAge += dt;

        // Mittellage (zweipolig, ca. 1,5 Hz): was darüber liegt, ist Vibrato und Feinbewegung
        centre1 += coeff (70.0) * (pitch - centre1);
        centre2 += coeff (70.0) * (centre1 - centre2);

        // Toleranz: liegt die Mittellage nah genug am Ziel, bleibt sie, wie sie ist; darüber setzt die Korrektur
        // über eine kurze Rampe (halbe Toleranz, mindestens 5 ct) voll ein
        const double tol = cur.toleranceCt * 0.01;
        const double off = std::abs ((double) target - noteSmooth);
        const double amount = tol <= 0.0 ? 1.0 : juce::jlimit (0.0, 1.0, (off - tol) / juce::jmax (0.05, 0.5 * tol));
        const double wanted = amount * ((double) target - centre2);

        // Speed: Zeitkonstante, mit der die Korrektur ins Ziel läuft. Humanize macht sie auf gehaltenen Noten
        // langsamer (bis +400 ms nach 0,25 s), damit lange Töne natürlich atmen, kurze aber sauber sitzen.
        const double sustain = juce::jlimit (0.0, 1.0, noteAge / 0.25);
        const double speed = cur.speedMs + cur.humanize * 400.0 * sustain;
        correction += coeff (speed) * (wanted - correction);

        // Vibrato: Anteil der schnellen Bewegung, der stehen bleibt (0 = glatt gebügelt)
        const double outPitch = centre2 + correction + cur.vibrato * (pitch - centre2);
        shift = outPitch - pitch;
        outPitchNow = outPitch;

        const double f0 = sampleRate / newPeriod;
        lpCoeff = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * juce::jmin (f0, 0.45 * sampleRate) / sampleRate));

        frame = { (float) pitch, (float) outPitch, target };
    }
    else if (voiced && ++missCount <= 4)
    {
        // kurze Aussetzer der Erkennung überbrücken (Konsonanten, Rauschen): letzte Werte halten
        frame = { (float) pitchNow, (float) (pitchNow + shift), target };
    }
    else
    {
        if (voiced)
        {
            heldTarget = target;
            heldOutput = outPitchNow;
            heldAge = noteAge;
            unvoicedTime = 0.0;
        }
        unvoicedTime += dt;
        voiced = false;
        period = 0.0;
        shift = 0.0;
        target = -1;
        lpCoeff = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 300.0 / sampleRate));
    }

    lastInput = frame.input;
    lastTarget = frame.target;

    shiftHistory[(size_t) shiftHead] = { detCentre, voiced ? shift : 0.0 };
    shiftHead = (shiftHead + 1) % (int) shiftHistory.size();
    shiftCount = juce::jmin (shiftCount + 1, (int) shiftHistory.size());

    const auto scope = fifo.write (fifo.getFreeSpace() > 0 ? 1 : 0);
    if (scope.blockSize1 > 0) frames[(size_t) scope.startIndex1] = frame;
    else if (scope.blockSize2 > 0) frames[(size_t) scope.startIndex2] = frame;
}

void TuneDsp::placeMarks()
{
    const int64_t newest = written - 1;
    if (lastMarkPos < newest - ringSize / 2)
        lastMarkPos = newest - latency;

    for (;;)
    {
        const bool v = voiced && period > 0.0;
        const double step = v ? period : (double) unvoicedHop;
        const int radius = v ? (int) (0.25 * period) : 0;
        const int64_t candidate = lastMarkPos + (int64_t) std::llround (step);
        if (candidate + radius > newest)
            break;

        int64_t pos = candidate;
        if (radius > 0)
        {
            // auf den Gipfel des tiefpassgefilterten Signals ausrichten: Grains sitzen dann auf den Perioden
            float best = -1.0e9f;
            for (int64_t p = candidate - radius; p <= candidate + radius; ++p)
            {
                const float value = lowpassed[(size_t) (p & ringMask)];
                if (value > best && p > lastMarkPos + (int64_t) (0.5 * step))
                {
                    best = value;
                    pos = p;
                }
            }
        }

        // Gipfel auf den Bruchteil genau (Parabel): Grains und ihr Abstand folgen dann der echten Periode
        double exact = (double) pos;
        if (radius > 0)
        {
            const float a = lowpassed[(size_t) ((pos - 1) & ringMask)], b = lowpassed[(size_t) (pos & ringMask)],
                        c = lowpassed[(size_t) ((pos + 1) & ringMask)];
            const float den = a - 2.0f * b + c;
            if (den < -1.0e-12f)
                exact += juce::jlimit (-0.5, 0.5, 0.5 * (double) (a - c) / (double) den);
        }

        marks[(size_t) markHead] = { pos, exact, (float) step, v };
        markHead = (markHead + 1) % (int) marks.size();
        markCount = juce::jmin (markCount + 1, (int) marks.size());
        lastMarkPos = pos;
    }
}

double TuneDsp::shiftAt (double time) const noexcept
{
    if (shiftCount == 0)
        return 0.0;
    const int n = (int) shiftHistory.size();
    const auto& newest = shiftHistory[(size_t) ((shiftHead - 1 + n) % n)];
    if (time >= newest.time)
        return newest.shift;
    for (int i = 2; i <= shiftCount; ++i)
    {
        const auto& older = shiftHistory[(size_t) ((shiftHead - i + n) % n)];
        if (older.time <= time)
        {
            const auto& newer = shiftHistory[(size_t) ((shiftHead - i + 1 + n) % n)];
            const double span = newer.time - older.time;
            const double a = span > 0.0 ? (time - older.time) / span : 1.0;
            return older.shift + a * (newer.shift - older.shift);
        }
    }
    return shiftHistory[(size_t) ((shiftHead - shiftCount + n) % n)].shift;
}

void TuneDsp::placeGrain (Stream& s, double shiftSt)
{
    const int64_t newest = written - 1;
    const int64_t tau = newest - latency;
    const auto centre = (int64_t) std::llround (s.nextSyn);
    const double analysisTime = s.nextSyn - s.delay;
    const double f = std::pow (2.0, cur.formantSt / 12.0);
    const double fmax = juce::jmax (1.0, f);
    const int leftRoom = (int) (centre - tau - 1);

    // Analysemarke, die der Synthesezeit am nächsten liegt und deren Grain schon vollständig vorliegt
    const Mark* chosen = nullptr;
    double bestDist = 1.0e18;
    int chosenHalf = 0, chosenIndex = 0;
    for (int i = 1; i <= markCount; ++i)
    {
        const auto& m = marks[(size_t) ((markHead - i + (int) marks.size()) % (int) marks.size())];
        const double dist = std::abs (m.exact - analysisTime);
        if (chosen != nullptr && (double) m.pos < analysisTime && dist > bestDist)
            break;   // ältere Marken liegen nur noch weiter weg

        const int half = juce::jmin (m.voiced ? (int) std::lround (m.period) : unvoicedHop, halfMax, leftRoom);
        if ((double) m.pos + half * fmax + 1.0 > (double) newest)
            continue;
        if (dist < bestDist)
        {
            bestDist = dist;
            chosen = &m;
            chosenHalf = half;
            chosenIndex = i;
        }
    }

    // Takt halten: liegt die Marke direkt nach der zuletzt benutzten noch nah genug (bis knapp 2/3 Periode), bleibt es
    // bei ihr, auch wenn eine andere knapp näher wäre. Sonst kippt die Wahl bei einem Versatz um eine halbe Periode
    // ständig hin und her - jedes Kippen ist eine doppelte oder ausgelassene Periode, also ein hörbares Stolpern.
    if (chosen != nullptr && chosen->voiced)
    {
        for (int i = 1; i <= markCount; ++i)
        {
            const auto& m = marks[(size_t) ((markHead - i + (int) marks.size()) % (int) marks.size())];
            if (m.exact <= s.lastExact + 0.5)
            {
                if (i > 1)
                {
                    const auto& succ = marks[(size_t) ((markHead - i + 1 + (int) marks.size()) % (int) marks.size())];
                    const int half = juce::jmin (succ.voiced ? (int) std::lround (succ.period) : unvoicedHop, halfMax, leftRoom);
                    if (&succ != chosen && succ.voiced && std::abs (succ.exact - analysisTime) < 0.65 * succ.period
                        && (double) succ.pos + half * fmax + 1.0 <= (double) newest && half >= 8)
                    {
                        chosen = &succ;
                        chosenHalf = half;
                        chosenIndex = i - 1;
                    }
                }
                break;
            }
        }
    }

    if (chosen == nullptr || chosenHalf < 8)
    {
        s.nextSyn += unvoicedHop;
        return;
    }

    s.lastExact = chosen->exact;
    const int half = chosenHalf;
    // Abstand = echte Periode an dieser Stelle (Abstand zur nächsten Marke) geteilt durch die Verschiebung, die für
    // genau diese Stelle gemessen wurde. Ohne Verschiebung liegen die Grains dadurch exakt im Takt des Originals
    // und setzen es unverändert wieder zusammen - kein Stolpern durch übersprungene oder doppelte Perioden, wenn
    // der Ton schon stimmt. Mit Verschiebung bleibt die natürliche Feinbewegung der Stimme erhalten.
    double spacing = (double) unvoicedHop;
    if (chosen->voiced)
    {
        double local = chosen->period;
        if (chosenIndex > 1)
        {
            const auto& next = marks[(size_t) ((markHead - chosenIndex + 1 + (int) marks.size()) % (int) marks.size())];
            const double gap = next.exact - chosen->exact;
            if (next.voiced && gap > 0.75 * chosen->period && gap < 1.33 * chosen->period)
                local = gap;
        }
        // Verschiebung zur Mitte der Periode, die dieses Grain trägt
        const double total = shiftAt (chosen->exact + 0.5 * local) + shiftSt + s.detune * 0.01;
        // nie weiter als die Länge eines Grains springen: sonst entsteht ein Loch (Aussetzer) bis zum nächsten
        spacing = juce::jlimit (8.0, 2.0 * half, local / std::pow (2.0, total / 12.0));
    }

    // Fenster: Hann über zwei Perioden (klassisches PSOLA). Ist das Grain kürzer als zwei Perioden (tiefe Stimmen,
    // begrenzt durch die Latenz), bekommt es eine flache Mitte mit Hann-Flanken, die sich mit dem Nachbarn genau
    // zu 1 ergänzen - sonst entstünden Löcher zwischen den Grains.
    int ramp = half;
    if (chosen->voiced && half < (int) std::lround (chosen->period))
        ramp = juce::jlimit (8, half, (int) std::lround (2.0 * half - spacing));
    const int flat = half - ramp;
    const double invRamp = juce::MathConstants<double>::pi / ramp;

    // Grain auf den Bruchteil genau setzen: ein auf ganze Samples gerundeter Abstand ließe die Periode von Grain
    // zu Grain um bis zu ein Sample springen - bei hohen Stimmen ein hörbares Rauen ("Ruckeln") der Tonhöhe
    const double frac = s.nextSyn - (double) centre;
    for (int k = -half + 1; k <= half; ++k)
    {
        const double u = k - frac;
        const double a = std::abs (u);
        if (a >= half)
            continue;
        const auto w = a <= flat ? 1.0f : (float) (0.5 + 0.5 * std::cos ((a - flat) * invRamp));
        const double src = chosen->exact + u * f;
        const auto idx = (size_t) ((centre + k) & ringMask);
        if (s.mono)
            s.ola[0][idx] += w * readInterpolated (mono, src);
        else
            for (int ch = 0; ch < numCh; ++ch)
                s.ola[(size_t) ch][idx] += w * readInterpolated (in[(size_t) ch], src);
        s.wsum[idx] += w;
    }

    s.nextSyn += spacing;
}

//==============================================================================

void TuneDsp::process (juce::AudioBuffer<float>& buffer, const Settings& settings)
{
    cur = settings;
    if (settings.quality != qualityMode)
    {
        // Moduswechsel ändert die Latenz: neu aufsetzen (kurze Lücke, der Host bekommt die neue Latenz gemeldet)
        qualityMode = settings.quality;
        configure();
        reset();
    }
    mixValue.setTargetValue (juce::jlimit (0.0f, 1.0f, settings.mix));
    doublerValue.setTargetValue (juce::jlimit (0.0f, 1.0f, settings.doubler));

    const int channels = juce::jmin (buffer.getNumChannels(), 2);
    const int n = buffer.getNumSamples();
    auto* left = buffer.getWritePointer (0);
    auto* right = channels > 1 ? buffer.getWritePointer (1) : nullptr;

    const double modStepA = juce::MathConstants<double>::twoPi * 0.31 / sampleRate;
    const double modStepB = juce::MathConstants<double>::twoPi * 0.23 / sampleRate;
    const bool doublerActive = settings.doubler > 0.0f || doublerValue.isSmoothing() || doublerValue.getCurrentValue() > 0.0f;

    for (int i = 0; i < n; ++i)
    {
        const float x0 = left[i], x1 = right != nullptr ? right[i] : x0;
        const auto w = (size_t) (written & ringMask);
        in[0][w] = x0;
        in[1][w] = x1;
        const float m = 0.5f * (x0 + x1);
        mono[w] = m;
        lp1 += lpCoeff * (m - lp1);
        lp2 += lpCoeff * (lp1 - lp2);
        lowpassed[w] = lp2;
        ++written;

        if (++hopCounter >= hop)
        {
            hopCounter = 0;
            runDetector();
        }
        placeMarks();

        const int64_t tau = written - 1 - latency;
        const double mainShift = cur.pitchSt;   // die Korrektur holt sich placeGrain zeitrichtig aus dem Verlauf

        if (mainStream.nextSyn < (double) tau + 1.0)
            mainStream.nextSyn = (double) (tau + halfMax + 1);
        while (mainStream.nextSyn - halfMax - 1.0 <= (double) tau)
            placeGrain (mainStream, mainShift);

        modPhaseA = (float) std::fmod (modPhaseA + modStepA, juce::MathConstants<double>::twoPi);
        modPhaseB = (float) std::fmod (modPhaseB + modStepB, juce::MathConstants<double>::twoPi);

        if (doublerActive)
        {
            doubleA.delay = sampleRate * (0.014 + 0.002 * std::sin (modPhaseA));
            doubleB.delay = sampleRate * (0.021 + 0.003 * std::sin (modPhaseB));
            doubleA.detune = 9.0 + 3.0 * std::sin (modPhaseB * 1.7);
            doubleB.detune = -11.0 + 3.0 * std::sin (modPhaseA * 1.3);
            for (auto* s : { &doubleA, &doubleB })
            {
                if (s->nextSyn < (double) tau + 1.0)
                    s->nextSyn = (double) (tau + halfMax + 1);
                while (s->nextSyn - halfMax - 1.0 <= (double) tau)
                    placeGrain (*s, mainShift);
            }
        }

        // Ausgabe bei tau: wo sich mehr als ein Fenster überlappt (höher), durch die Fenstersumme teilen; Lücken
        // (tiefer) bleiben leise wie bei PSOLA üblich, sonst kämen die Nachbarperioden zurück. Platz freigeben.
        const auto t = (size_t) (tau & ringMask);
        const float norm = 1.0f / juce::jmax (mainStream.wsum[t], 1.0f);
        float wetL = mainStream.ola[0][t] * norm;
        float wetR = channels > 1 ? mainStream.ola[1][t] * norm : wetL;
        mainStream.ola[0][t] = mainStream.ola[1][t] = mainStream.wsum[t] = 0.0f;

        const float dbl = doublerValue.getNextValue();
        if (doublerActive)
        {
            const float a = doubleA.ola[0][t] / juce::jmax (doubleA.wsum[t], 1.0f);
            const float b = doubleB.ola[0][t] / juce::jmax (doubleB.wsum[t], 1.0f);
            doubleA.ola[0][t] = doubleA.wsum[t] = doubleB.ola[0][t] = doubleB.wsum[t] = 0.0f;
            const float g = 0.75f * dbl;
            const float comp = 1.0f / std::sqrt (1.0f + 2.0f * g * g);
            if (channels > 1)
            {
                wetL = (wetL + g * (a + 0.3f * b)) * comp;
                wetR = (wetR + g * (b + 0.3f * a)) * comp;
            }
            else
            {
                wetL = (wetL + g * 0.65f * (a + b)) * comp;
            }
        }

        const float mx = mixValue.getNextValue();
        const float dryL = in[0][t], dryR = in[1][t];
        left[i] = dryL + mx * (wetL - dryL);
        if (right != nullptr)
            right[i] = dryR + mx * (wetR - dryR);
    }
}
