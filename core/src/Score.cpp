#include "staffpaper/Score.h"

#include <algorithm>
#include <cstdlib>

namespace staffpaper
{

static const int kStepSemis[7] = { 0, 2, 4, 5, 7, 9, 11 };

int Pitch::midi() const
{
    return 12 * (octave() + 1) + kStepSemis[step()] + alter;
}

Pitch spellMidi (int midiNote, int keyFifths)
{
    const int pc = ((midiNote % 12) + 12) % 12;
    const int octave = midiNote / 12 - 1;
    // natural steps
    for (int s = 0; s < 7; ++s)
        if (kStepSemis[s] == pc)
        {
            // In keys that alter this step, prefer the respelling that matches the key
            // only for black keys; white keys stay natural.
            return { octave * 7 + s, 0 };
        }
    // black key
    const bool useFlats = keyFifths < 0;
    if (useFlats)
    {
        const int s = [pc] { for (int i = 0; i < 7; ++i) if (kStepSemis[i] == pc + 1) return i; return 0; }();
        return { octave * 7 + s, -1 };
    }
    const int s = [pc] { for (int i = 0; i < 7; ++i) if (kStepSemis[i] == pc - 1) return i; return 0; }();
    return { octave * 7 + s, +1 };
}

const char* clefName (Clef c)
{
    switch (c)
    {
        case Clef::Treble: return "Treble";
        case Clef::Bass: return "Bass";
        case Clef::Alto: return "Alto";
        case Clef::Tenor: return "Tenor";
        case Clef::Soprano: return "Soprano";
        case Clef::MezzoSoprano: return "Mezzo-soprano";
        case Clef::Baritone: return "Baritone";
        case Clef::Treble8vb: return "Treble 8vb";
        case Clef::Treble8va: return "Treble 8va";
        case Clef::Bass8vb: return "Bass 8vb";
        case Clef::Bass8va: return "Bass 8va";
        case Clef::Percussion: return "Percussion";
        default: return "?";
    }
}

int clefMiddleLine (Clef c)
{
    // Diatonic numbers: C4 = 28, so B4 = 34, D3 = 22, ...
    switch (c)
    {
        case Clef::Treble: return 34;       // B4
        case Clef::Bass: return 22;         // D3
        case Clef::Alto: return 28;         // C4
        case Clef::Tenor: return 26;        // A3
        case Clef::Soprano: return 32;      // G4 (C clef on bottom line)
        case Clef::MezzoSoprano: return 30; // E4 (C clef on 2nd line)
        case Clef::Baritone: return 24;     // F3 (C clef on top line)
        case Clef::Treble8vb: return 27;    // sounds an octave lower
        case Clef::Treble8va: return 41;
        case Clef::Bass8vb: return 15;
        case Clef::Bass8va: return 29;
        case Clef::Percussion: return 34;
        default: return 34;
    }
}

int keyAlterForStep (int keyFifths, int step)
{
    // order of sharps: F C G D A E B ; flats: B E A D G C F
    static const int sharps[7] = { 3, 0, 4, 1, 5, 2, 6 };
    static const int flats[7] = { 6, 2, 5, 1, 4, 0, 3 };
    if (keyFifths > 0)
    {
        for (int i = 0; i < std::min (keyFifths, 7); ++i)
            if (sharps[i] == step) return 1;
    }
    else if (keyFifths < 0)
    {
        for (int i = 0; i < std::min (-keyFifths, 7); ++i)
            if (flats[i] == step) return -1;
    }
    return 0;
}

const char* barlineName (Barline b)
{
    switch (b)
    {
        case Barline::Single: return "Normal";
        case Barline::Double: return "Double";
        case Barline::Final: return "Final";
        case Barline::Dashed: return "Dashed";
        case Barline::Dotted: return "Dotted";
        case Barline::Thick: return "Thick";
        case Barline::Invisible: return "Invisible";
        default: return "?";
    }
}

const char* dynamicName (Dynamic d)
{
    static const char* names[] = { "pppp", "ppp", "pp", "p", "mp", "mf", "f", "ff", "fff", "ffff" };
    const int i = (int) d;
    return (i >= 0 && i < (int) Dynamic::Count) ? names[i] : "?";
}

bool StaffMeasure::multiLayer() const
{
    int used = 0;
    for (const auto& l : layers)
        if (! l.empty()) ++used;
    return used > 1;
}

Tick baseTicksForValue (int value)
{
    value = std::clamp (value, 1, 8);
    return (PPQ / 16) << (value - 1); // 1 -> 60 (64th) ... 5 -> 960 ... 8 -> 7680
}

Tick Entry::duration() const
{
    if (grace) return 0;
    const Tick base = baseTicksForValue (value);
    Tick total = base, add = base;
    for (int i = 0; i < dots; ++i)
    {
        add /= 2;
        total += add;
    }
    if (tuplet.active())
        total = total * tuplet.normal / tuplet.actual;
    return total;
}

int Entry::findNote (int dia) const
{
    for (size_t i = 0; i < notes.size(); ++i)
        if (notes[i].pitch.dia == dia) return (int) i;
    return -1;
}

void Entry::sortNotes()
{
    std::sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.pitch.dia < b.pitch.dia; });
}

// ---------------------------------------------------------------- Score

Score Score::makeEmpty (int numMeasures, bool grandStaff)
{
    Score s;
    s.staves.push_back ({});
    if (grandStaff)
    {
        Staff bass;
        bass.clef = Clef::Bass;
        s.staves.push_back (bass);
    }
    for (int i = 0; i < std::max (1, numMeasures); ++i)
        s.appendMeasure();
    return s;
}

void Score::appendMeasure()
{
    measures.push_back ({});
    for (auto& st : staves)
        st.measures.push_back ({});
}

void Score::insertMeasure (int index)
{
    index = std::clamp (index, 0, numMeasures());
    measures.insert (measures.begin() + index, MeasureInfo {});
    for (auto& st : staves)
        st.measures.insert (st.measures.begin() + index, StaffMeasure {});
}

void Score::removeMeasure (int index)
{
    if (numMeasures() <= 1 || index < 0 || index >= numMeasures()) return;
    measures.erase (measures.begin() + index);
    for (auto& st : staves)
        st.measures.erase (st.measures.begin() + index);
}

void Score::setGrandStaff (bool on)
{
    if (on && staves.size() == 1)
    {
        Staff bass;
        bass.clef = Clef::Bass;
        bass.midiChannel = staves[0].midiChannel;
        bass.measures.resize (measures.size());
        staves.push_back (bass);
    }
    else if (! on && staves.size() > 1)
    {
        staves.resize (1);
    }
}

TimeSig Score::timeSigAt (int measure) const
{
    TimeSig t = timeSig;
    for (int i = 0; i <= measure && i < numMeasures(); ++i)
        if (measures[i].timeSig) t = *measures[i].timeSig;
    return t;
}

namespace
{
struct ScaleInfo { const char* name; int toParentMajor; const char* xmlMode; };
// semitones from the root up to the major key whose signature the scale is written with
const ScaleInfo kScales[kScaleCount] = {
    { "major", 0, "major" }, { "minor", 3, "minor" }, { "Dorian", 10, "dorian" }, { "Phrygian", 8, "phrygian" },
    { "Lydian", 7, "lydian" }, { "Mixolydian", 5, "mixolydian" }, { "Locrian", 1, "locrian" },
    { "harmonic major", 0, nullptr }, { "harmonic minor", 3, nullptr }, { "overtone", 5, nullptr },
    { "jazz minor", 3, nullptr }, { "blues major", 0, nullptr }, { "blues minor", 3, nullptr },
    { "double harmonic major", 0, nullptr }, { "double harmonic minor", 3, nullptr }, { "whole tone", 0, nullptr },
    { "half-diminished", 3, nullptr }, { "diminished (whole-half)", 0, nullptr }, { "diminished (half-whole)", 0, nullptr },
    { "major pentatonic", 0, nullptr }, { "minor pentatonic", 3, nullptr }, { "major triad", 0, nullptr },
    { "minor triad", 3, nullptr },
};
}

const char* scaleName (int scale) { return kScales[std::clamp (scale, 0, kScaleCount - 1)].name; }
const char* scaleXmlMode (int scale) { return kScales[std::clamp (scale, 0, kScaleCount - 1)].xmlMode; }

int keyFifthsFor (int root, int scale)
{
    root = ((root % 12) + 12) % 12;
    const int parent = (root + kScales[std::clamp (scale, 0, kScaleCount - 1)].toParentMajor) % 12;
    int best = 0, bestAbs = 99;
    for (int f = -7; f <= 7; ++f)
    {
        if ((((f * 7) % 12) + 12) % 12 != parent) continue;
        const int a = std::abs (f);
        // six sharps or six flats: F# major keeps its sharps, the rest go flat (E flat minor...)
        if (a < bestAbs || (a == bestAbs && (f > 0) == (root == 6))) { best = f; bestAbs = a; }
    }
    return best;
}

std::string keyDisplayName (int fifths, int code)
{
    int root = ((fifths * 7) % 12 + 12) % 12, scale = 0;
    if (code >= 0) { root = (code / 32) % 12; scale = std::clamp (code % 32, 0, kScaleCount - 1); }
    const Pitch p = spellMidi (60 + root, fifths);
    std::string out (1, "CDEFGAB"[p.step()]);
    if (p.alter == 1) out += "\xe2\x99\xaf";
    if (p.alter == -1) out += "\xe2\x99\xad";
    if (p.alter == 2) out += "\xf0\x9d\x84\xaa";
    if (p.alter == -2) out += "\xf0\x9d\x84\xab";
    return out + " " + scaleName (scale);
}

int Score::keyNameAt (int measure) const
{
    int k = keyName;
    for (int i = 0; i <= measure && i < numMeasures(); ++i)
        if (measures[(size_t) i].keyFifths) k = measures[(size_t) i].keyName;
    return k;
}

int Score::keyAt (int measure) const
{
    int k = keyFifths;
    for (int i = 0; i <= measure && i < numMeasures(); ++i)
        if (measures[i].keyFifths) k = *measures[i].keyFifths;
    return k;
}

Clef Score::clefAt (int staff, int measure) const
{
    if (staff < 0 || staff >= (int) staves.size()) return Clef::Treble;
    const auto& st = staves[staff];
    Clef c = st.clef;
    for (int i = 0; i <= measure && i < (int) st.measures.size(); ++i)
    {
        if (st.measures[i].clefChange) c = *st.measures[i].clefChange;
        if (i < measure)
        {
            // the last mid-measure change (by time, in any layer) carries on
            Tick best = -1;
            for (int l = 0; l < kLayers; ++l)
            {
                Tick t = 0;
                for (const auto& e : st.measures[i].layers[l])
                {
                    if (e.clefBefore && t >= best) { best = t; c = *e.clefBefore; }
                    t += e.duration();
                }
            }
        }
    }
    return c;
}

Clef Score::clefAtTick (int staff, int measure, Tick tick) const
{
    Clef c = clefAt (staff, measure);
    if (staff < 0 || staff >= (int) staves.size() || measure < 0 || measure >= numMeasures()) return c;
    Tick best = -1;
    for (int l = 0; l < kLayers; ++l)
    {
        Tick t = 0;
        for (const auto& e : staves[staff].measures[measure].layers[l])
        {
            if (t > tick) break;
            if (e.clefBefore && t >= best) { best = t; c = *e.clefBefore; }
            t += e.duration();
        }
    }
    return c;
}

Clef Score::clefAtEntry (int staff, int measure, int entry, int layer) const
{
    if (staff < 0 || staff >= (int) staves.size() || measure < 0 || measure >= numMeasures()) return clefAt (staff, measure);
    const auto& es = staves[staff].measures[measure].layers[layer];
    if (layer == 0)
    {
        // layer 1 owns most clef changes: honour entry order (grace notes share a time)
        Clef c = clefAtTick (staff, measure, onsetOf (staff, measure, 0, entry) - 1);
        for (int i = 0; i <= entry && i < (int) es.size(); ++i)
            if (es[i].clefBefore) c = *es[i].clefBefore;
        return c;
    }
    return clefAtTick (staff, measure, onsetOf (staff, measure, layer, entry));
}

Tick Score::onsetOf (int staff, int measure, int layer, int entry) const
{
    Tick t = 0;
    const auto& es = staves[staff].measures[measure].layers[layer];
    for (int i = 0; i < entry && i < (int) es.size(); ++i) t += es[i].duration();
    return t;
}

int Score::measureAtTick (Tick t) const
{
    Tick start = 0;
    for (int m = 0; m < numMeasures(); ++m)
    {
        const Tick cap = measureCapacity (m);
        if (t < start + cap) return m;
        start += cap;
    }
    return numMeasures() - 1;
}

Tick Score::measureCapacity (int measure) const
{
    if (measure >= 0 && measure < numMeasures() && measures[measure].pickupLength > 0)
        return measures[measure].pickupLength;
    return timeSigAt (measure).measureLength();
}

Tick Score::measureStart (int measure) const
{
    Tick t = 0;
    for (int i = 0; i < measure && i < numMeasures(); ++i)
        t += measureCapacity (i);
    return t;
}

Tick Score::contentLength (int staff, int measure, int layer) const
{
    Tick t = 0;
    for (const auto& e : staves[staff].measures[measure].layers[layer])
        t += e.duration();
    return t;
}

int Score::contextAlter (int staff, int measure, int entryIndex, int dia, int layer) const
{
    const auto& entries = staves[staff].measures[measure].layers[layer];
    for (int i = std::min (entryIndex, (int) entries.size()) - 1; i >= 0; --i)
    {
        const auto& e = entries[i];
        if (e.rest) continue;
        for (const auto& n : e.notes)
            if (n.pitch.dia == dia) return n.pitch.alter;
    }
    return keyAlterForStep (keyAt (measure), ((dia % 7) + 7) % 7);
}

std::optional<int> Score::displayedAccidental (int staff, int measure, int entryIndex, int noteIndex, int layer) const
{
    const auto& e = staves[staff].measures[measure].layers[layer][entryIndex];
    if (e.rest || noteIndex < 0 || noteIndex >= (int) e.notes.size()) return std::nullopt;
    const auto& n = e.notes[noteIndex];
    if (n.accidental == AccidentalMode::Hide) return std::nullopt;
    if (n.accidental == AccidentalMode::Force) return n.pitch.alter;

    // A note tied from the previous entry does not repeat its accidental.
    if (entryIndex > 0)
    {
        const auto& prev = staves[staff].measures[measure].layers[layer][entryIndex - 1];
        for (const auto& pn : prev.notes)
            if (pn.tieToNext && pn.pitch == n.pitch) return std::nullopt;
    }
    if (contextAlter (staff, measure, entryIndex, n.pitch.dia, layer) != n.pitch.alter)
        return n.pitch.alter;
    return std::nullopt;
}

} // namespace staffpaper
