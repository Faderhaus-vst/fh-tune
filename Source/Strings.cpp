// FH Tune: Wörterbuch Englisch/Deutsch (Schlüssel, Englisch, Deutsch). Anleitung: PB Kit\I18N.md.
// Preset-Namen und -Kategorien: Schlüssel = deutscher Name (steht so in gespeicherten Projekten), nie ändern.
#include "PbI18n.h"

const pb::i18n::Table& pb::i18n::pluginStrings()
{
    static const Table table {
        // Parameter (Host und Editor)
        { "param.key",        "Key",        "Tonart" },
        { "param.scale",      "Scale",      "Skala" },
        { "param.speed",      "Speed",      "Speed" },
        { "param.humanize",   "Humanize",   "Humanize" },
        { "param.tolerance",  "Tolerance",  "Toleranz" },
        { "param.vibrato",    "Vibrato",    "Vibrato" },
        { "param.pitch",      "Pitch",      "Pitch" },
        { "param.formant",    "Formant",    "Formant" },
        { "param.doubler",    "Doubler",    "Doubler" },
        { "param.mix",        "Mix",        "Mix" },
        { "param.midi",       "MIDI",       "MIDI" },
        { "param.mode",       "Mode",       "Modus" },

        // Auswahl (Reihenfolge steht in TuneDsp::scaleNames bzw. Plugin.cpp)
        { "choice.scale.chromatic",     "Chromatic",   "Chromat." },
        { "choice.scale.major",         "Major",       "Dur" },
        { "choice.scale.minor",         "Minor",       "Moll" },
        { "choice.scale.harmonicMinor", "Harm. Min",   "Harm. Moll" },
        { "choice.scale.majorPenta",    "Pent. Maj",   "Pent. Dur" },
        { "choice.scale.minorPenta",    "Pent. Min",   "Pent. Moll" },
        { "choice.scale.blues",         "Blues",       "Blues" },
        { "choice.scale.dorian",        "Dorian",      "Dorisch" },
        { "choice.scale.phrygian",      "Phrygian",    "Phrygisch" },
        { "choice.scale.mixolydian",    "Mixolyd.",    "Mixolyd." },
        { "choice.mode.live",           "Live",        "Live" },
        { "choice.mode.quality",        "Quality",     "Qualität" },

        // Oberfläche (Profi-Linie, ProEditor.h)
        { "label.legendInput",     "Input",      "Eingang" },
        { "label.legendCorrected", "Corrected",  "Korrigiert" },
        { "hint.live",  "Live: needle swings with the deviation from the target note · shaded zone = tolerance",
                        "Live: Die Nadel zeigt die Abweichung vom Zielton · Schattierung = Toleranz" },
        { "hint.graph", "Quality: grey = input pitch · line = corrected pitch",
                        "Qualität: grau = gesungene Tonhöhe · Linie = korrigierte Tonhöhe" },
        { "tip.mode",   "Live: 20 ms latency, tuner view. Quality (mixing): 40 ms, cleaner on very low voices, pitch graph.",
                        "Live: 20 ms Latenz, Stimmgerät. Qualität (Mixing): 40 ms, sauberer bei sehr tiefen Stimmen, Tonhöhen-Verlauf." },
        { "tip.midi",   "Held MIDI notes set the target notes (octave does not matter)",
                        "Gehaltene MIDI-Noten geben die Zielnoten vor (Oktave egal)" },
        { "tip.pitch",  "Transposes the voice in semitones", "Transponiert die Stimme in Halbtönen" },
        { "tip.formant","Shifts the formants (voice character) in semitones, separately from the pitch",
                        "Verschiebt die Formanten (Stimmcharakter) in Halbtönen, getrennt von der Tonhöhe" },
        { "tip.doubler","Adds two slightly detuned voices left and right", "Legt zwei leicht verstimmte Stimmen links und rechts dazu" },
        { "tip.piano",  "Scale tones bright, root framed, the sung note lights up",
                        "Skalentöne hell, Grundton gerahmt, der gesungene Ton leuchtet" },

        { "tip.speed",     "How fast the voice is pulled to the target note. 0 ms = hard steps (robot effect).",
                           "Wie schnell die Stimme ins Ziel gezogen wird. 0 ms = harte Stufen (Roboter-Effekt)." },
        { "tip.humanize",  "Corrects held notes more gently than short ones, so long notes keep breathing.",
                           "Korrigiert gehaltene Töne sanfter als kurze, damit lange Töne lebendig bleiben." },
        { "tip.tolerance", "Notes this close to the target (in cents) are left untouched. 0 = always correct.",
                           "So nah am Ziel (in Cent) bleiben Töne unberührt. 0 = immer korrigieren." },
        { "tip.vibrato",   "How much of the sung vibrato and fine movement stays. 0 % = smoothed out.",
                           "Wie viel vom gesungenen Vibrato und der Feinbewegung bleibt. 0 % = geglättet." },

        // Preset-Kategorien ("Effekt" kommt aus dem Kit)
        { "Natürlich", "Natural",  "Natürlich" },
        { "Hard-Tune", "Hard-Tune", "Hard-Tune" },
        { "Doppeln",   "Doubling", "Doppeln" },
        { "Stimme",    "Voice",    "Stimme" },

        // Presets
        { "Nur nachhelfen",     "Just a Nudge",        "Nur nachhelfen" },
        { "Sanft korrigiert",   "Gently Corrected",    "Sanft korrigiert" },
        { "Studio-Gesang",      "Studio Vocal",        "Studio-Gesang" },
        { "Live auf der Bühne", "Live on Stage",       "Live auf der Bühne" },
        { "Roboter",            "Robot",               "Roboter" },
        { "Stufen mit Kante",   "Hard Steps",          "Stufen mit Kante" },
        { "Weiche Stufen",      "Soft Steps",          "Weiche Stufen" },
        { "Hook mit Dopplung",  "Doubled Hook",        "Hook mit Dopplung" },
        { "Leicht breiter",     "A Bit Wider",         "Leicht breiter" },
        { "Breite Dopplung",    "Wide Double",         "Breite Dopplung" },
        { "Chor-Hook",          "Choir Hook",          "Chor-Hook" },
        { "Heller, jünger",     "Brighter, Younger",   "Heller, jünger" },
        { "Dunkler, tiefer",    "Darker, Deeper",      "Dunkler, tiefer" },
        { "Oktave hoch",        "Octave Up",           "Oktave hoch" },
        { "Oktave tief",        "Octave Down",         "Oktave tief" },
        { "Zwerg",              "Dwarf",               "Zwerg" },
        { "Monster",            "Monster",             "Monster" },
        { "Quinte dazu",        "Add a Fifth",         "Quinte dazu" },
    };
    return table;
}
