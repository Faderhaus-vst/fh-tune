#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

/** Tonhöhenerkennung nach dem YIN-Verfahren, Differenzfunktion über FFT. Monophon (eine Stimme). */
class PitchDetector
{
public:
    void prepare (double sampleRate, double minHz, double maxHz);

    /** Größte Fensterlänge (Samples), die analyse() lesen kann. */
    int getMaxLength() const noexcept { return 2 * maxLag; }
    int getMaxLag() const noexcept    { return maxLag; }
    int getMinLag() const noexcept    { return minLag; }

    /** Analysiert data[0 .. window + lagMax) (älteste zuerst). Liefert die Periode in Samples oder 0 (stimmlos).
        quality: 1 = sauber periodisch, 0 = Rauschen. */
    double analyse (const float* data, int window, int lagMax, float& quality);

private:
    double sampleRate = 48000.0;
    int minLag = 40, maxLag = 800, fftSize = 2048;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> fa, fb;          // 2 * fftSize (komplex verschachtelt)
    std::vector<double> prefix, diff;   // Energie-Präfixsummen, Differenzfunktion
};

/** DSP von FH Tune - ohne JUCE-Processor, damit der Test ihn direkt messen kann.

    Ablauf je Sample:
      1. Erkennung (YIN) alle ~2 ms auf der Mono-Summe -> Ist-Tonhöhe in Halbtönen (MIDI-Notennummer, Kommazahl).
      2. Ziel: nächste Note der Skala (oder der per MIDI gehaltenen Noten), mit Hysterese. Ausgabe-Tonhöhe =
         gleitendes Ziel (Speed) + der schnelle Anteil der Ist-Tonhöhe (Vibrato) mal Humanize.
      3. Verschiebung mit TD-PSOLA: Analysemarken im Abstand einer Periode, Grains (Hann, 2 Perioden) werden im
         Abstand der Zielperiode neu gesetzt. Formanten bleiben dabei erhalten; Formant-Shift streckt den Inhalt
         jedes Grains, ohne seinen Abstand zu ändern - Tonhöhe und Formanten sind damit getrennt.
      4. Doubler: zwei weitere PSOLA-Ströme mit wenigen Cent Verstimmung und 12-24 ms Versatz, links und rechts.

    Latenz (wird gemeldet): Live 20 ms - mindestens eine Periode Vorausschau bis C2 (65 Hz); tiefe Stimmen bekommen
    Grains mit flacher Mitte statt zwei voller Perioden. Qualität 40 ms - volle Grains bis 60 Hz und die Erkennung mittig auf dem Grain statt
    am neuesten Sample, für Mixing statt Live. */
class TuneDsp
{
public:
    struct Settings
    {
        int key = 0;              // 0 = C .. 11 = B
        int scale = 0;            // Index in scaleNames()
        float speedMs = 0.0f;     // 0 = hart (Roboter) .. 500 = sehr weich
        float humanize = 0.0f;    // 0..1: gehaltene Noten werden langsamer korrigiert (natürlicher)
        float toleranceCt = 0.0f; // 0..100: so nah am Ziel bleibt die Mittellage unangetastet
        float vibrato = 0.0f;     // 0..1: Anteil von Vibrato und Feinbewegung, der erhalten bleibt
        bool quality = false;     // Qualitätsmodus: 40 ms Vorausschau statt 10 ms
        float pitchSt = 0.0f;     // Transponieren, Halbtöne
        float formantSt = 0.0f;   // Formanten verschieben, Halbtöne
        float doubler = 0.0f;     // 0..1
        float mix = 1.0f;         // 0..1
        bool midi = false;        // Zielnoten aus gehaltenen MIDI-Noten
        int midiMask = 0;         // gehaltene Tonklassen (Bit 0 = C .. Bit 11 = B)
    };

    static juce::StringArray keyNames();
    static juce::StringArray scaleNames();
    /** Tonklassen einer Skala in einer Tonart (Bit 0 = C). */
    static int scaleMask (int key, int scale);
    static juce::String noteName (int midiNote);

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();

    /** Verarbeitet den Block an Ort und Stelle (1 oder 2 Kanäle). */
    void process (juce::AudioBuffer<float>&, const Settings&);

    int getLatencySamples() const noexcept { return latency; }
    static int latencyFor (double sampleRate, bool quality);

    /** Modus vor prepare() setzen (danach schaltet process() über Settings::quality um). */
    void setQualityMode (bool q) noexcept { qualityMode = q; cur.quality = q; }

    //--- für die Anzeige (Audio-Thread schreibt, Message-Thread liest) --------------------------
    struct Frame
    {
        float input = 0.0f;   // Ist-Tonhöhe (MIDI-Kommazahl), 0 = stimmlos
        float output = 0.0f;  // korrigierte Tonhöhe ohne Transponieren
        int target = -1;      // Zielnote
    };

    /** Holt bis zu maxFrames neue Messpunkte (je ~2 ms). Nur ein Leser. */
    int popFrames (Frame* dest, int maxFrames);

    /** Für den Test: letzte Ist-Tonhöhe, Zielnote und Verschiebung (Halbtöne). */
    float getLastInputPitch() const noexcept   { return lastInput.load(); }
    int getLastTarget() const noexcept         { return lastTarget.load(); }

private:
    struct Mark { int64_t pos = 0; double exact = 0.0; float period = 0.0f; bool voiced = false; };

    struct Stream
    {
        double lastExact = -1.0e18;   // Analysemarke des letzten Grains (für den Takt-Halt)
        double nextSyn = 0.0;    // nächster Grain-Mittelpunkt (Ausgabezeit = Eingabezeit, um 'latency' verzögert)
        double delay = 0.0;      // Versatz der Analyse (Doubler)
        double detune = 0.0;     // Cent
        bool mono = false;       // liest die Mono-Summe (Doubler)
        std::array<std::vector<float>, 2> ola;
        std::vector<float> wsum;
    };

    void configure();
    void runDetector();
    void updateControl (bool voicedNow, double period);
    void placeMarks();
    void placeGrain (Stream&, double shiftSt);
    double shiftAt (double time) const noexcept;
    int chooseTarget (double pitch, int current) const;
    float readInterpolated (const std::vector<float>& ring, double pos) const noexcept;

    double sampleRate = 48000.0;
    int numCh = 2;
    bool qualityMode = false;
    int latency = 480, halfMax = 230, unvoicedHop = 230, hop = 96, hopCounter = 0;
    int ringSize = 0, ringMask = 0;
    int64_t written = 0;   // Anzahl geschriebener Samples; neuestes = written - 1

    std::array<std::vector<float>, 2> in;
    std::vector<float> mono, lowpassed, analysis;
    float lp1 = 0.0f, lp2 = 0.0f, lpCoeff = 0.1f;

    PitchDetector detector;

    std::vector<Mark> marks;   // Ring
    int markHead = 0, markCount = 0;
    int64_t lastMarkPos = 0;

    // Tonhöhe und Korrektur (Steuerrate)
    Settings cur;
    double period = 0.0;          // aktuelle Periode (Samples), 0 = stimmlos
    bool voiced = false;
    int missCount = 0, octaveCount = 0;
    double pitchNow = 0.0, noteSmooth = 0.0, centre1 = 0.0, centre2 = 0.0, correction = 0.0, noteAge = 0.0, outPitchNow = 69.0;
    int target = -1;
    double shift = 0.0;           // aktuelle Verschiebung der Hauptstimme in Halbtönen
    int heldTarget = -1;          // Ziel vor einer kurzen stimmlosen Lücke
    double heldOutput = 0.0, heldAge = 0.0, unvoicedTime = 1.0;
    float modPhaseA = 0.0f, modPhaseB = 0.37f;

    // Verlauf der Verschiebung über die Zeit (Mitte des Messfensters): jedes Grain bekommt die Verschiebung,
    // die zu seiner eigenen Stelle gemessen wurde, nicht die vom neuesten Sample
    struct ShiftPoint { double time = 0.0; double shift = 0.0; };
    std::array<ShiftPoint, 128> shiftHistory {};
    int shiftHead = 0, shiftCount = 0;
    double detCentre = 0.0;

    Stream mainStream, doubleA, doubleB;
    juce::SmoothedValue<float> mixValue { 1.0f }, doublerValue { 0.0f };

    // Anzeige
    juce::AbstractFifo fifo { 2048 };
    std::array<Frame, 2048> frames;
    std::atomic<float> lastInput { 0.0f };
    std::atomic<int> lastTarget { -1 };
};
