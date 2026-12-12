#include "staffpaper/Score.h"

#include <algorithm>
#include <cctype>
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
    // each loop keeps its music: a measure put in before it moves it on, one inside makes it longer
    for (auto& l : loops)
    {
        if (index <= l.from) { ++l.from; ++l.to; }
        else if (index <= l.to) ++l.to;
    }
}

void Score::removeMeasure (int index)
{
    if (numMeasures() <= 1 || index < 0 || index >= numMeasures()) return;
    measures.erase (measures.begin() + index);
    for (auto& st : staves)
        st.measures.erase (st.measures.begin() + index);
    for (auto it = loops.begin(); it != loops.end();)
    {
        auto& l = *it;
        if (index >= l.from && index <= l.to && l.from == l.to) { it = loops.erase (it); continue; } // its only measure went
        if (index == l.from) l.fromTick = 0; // the measure it starts or ends in went: it keeps the rest
        if (index == l.to) l.toTick = 0;
        if (index < l.from) --l.from;
        if (index <= l.to) --l.to;
        ++it;
    }
    tidyLoops();
}

Tick Score::loopStart (const LoopBracket& l) const
{
    if (measures.empty()) return 0;
    const int m = std::clamp (l.from, 0, numMeasures() - 1);
    return measureStart (m) + std::clamp<Tick> (l.fromTick, 0, measureCapacity (m));
}

Tick Score::loopEnd (const LoopBracket& l) const
{
    if (measures.empty()) return 0;
    const int m = std::clamp (l.to, 0, numMeasures() - 1);
    const Tick cap = measureCapacity (m);
    return measureStart (m) + (l.toTick > 0 ? std::min (l.toTick, cap) : cap);
}

void Score::placeLoop (LoopBracket& l, Tick start, Tick end) const
{
    if (measures.empty()) return;
    const Tick total = measureStart (numMeasures());
    start = std::clamp<Tick> (start, 0, std::max<Tick> (0, total - 1));
    end = std::clamp<Tick> (end, start + 1, std::max<Tick> (start + 1, total));
    l.from = measureAtTick (start);
    l.fromTick = start - measureStart (l.from);
    l.to = measureAtTick (end - 1);
    l.toTick = end - measureStart (l.to);
    if (l.toTick >= measureCapacity (l.to)) l.toTick = 0; // the whole measure
}

void Score::tidyLoops()
{
    if (measures.empty()) { loops.clear(); return; }
    const int last = numMeasures() - 1;
    for (auto& l : loops)
    {
        l.from = std::clamp (l.from, 0, last);
        l.to = std::clamp (l.to, l.from, last);
        l.passes = std::clamp (l.passes, 0, kMaxPasses);
        l.custom.passes = std::clamp (l.custom.passes, 0, kMaxPasses);
    }
    std::stable_sort (loops.begin(), loops.end(), [this] (const LoopBracket& a, const LoopBracket& b) { return loopStart (a) < loopStart (b); });
    std::vector<LoopBracket> kept;
    for (const auto& l : loops)
    {
        LoopBracket c = l;
        Tick start = loopStart (c);
        const Tick end = loopEnd (c);
        if (! kept.empty()) start = std::max (start, loopEnd (kept.back()));
        if (start >= end) continue;
        placeLoop (c, start, end);
        kept.push_back (c);
    }
    loops = std::move (kept);
    // every bracket its own id
    uint32_t top = 0;
    for (const auto& l : loops) if (l.id < LoopBracket::kGoOn) top = std::max (top, l.id);
    for (size_t i = 0; i < loops.size(); ++i)
    {
        bool own = loops[i].id != 0 && loops[i].id < LoopBracket::kGoOn;
        for (size_t k = 0; k < i; ++k) own = own && loops[k].id != loops[i].id;
        if (! own) loops[i].id = ++top;
    }
}

void Score::nextLoopMode (LoopBracket& l)
{
    switch (l.mode)
    {
        case BracketMode::Loop:
            if (l.direction == PlayDirection::PingPong) setLoopMode (l, BracketMode::Once);
            else setLoopMode (l, BracketMode::Loop, nextDirection (l.direction));
            break;
        case BracketMode::Once: setLoopMode (l, BracketMode::Next); break;
        case BracketMode::Next: setLoopMode (l, BracketMode::Custom, l.custom.direction); break;
        default: setLoopMode (l, BracketMode::Loop); break;
    }
}

void Score::setLoopMode (LoopBracket& l, BracketMode m, PlayDirection d)
{
    if (l.mode == BracketMode::Custom) l.custom.direction = l.direction;
    l.mode = m;
    l.direction = d;
    if (m == BracketMode::Custom) l.custom.direction = d;
}

int Score::loopAtTick (Tick t) const
{
    for (int i = 0; i < (int) loops.size(); ++i)
        if (t >= loopStart (loops[(size_t) i]) && t < loopEnd (loops[(size_t) i])) return i;
    return -1;
}

int Score::loopAt (int m) const
{
    for (int i = 0; i < (int) loops.size(); ++i)
        if (m >= loops[(size_t) i].from && m <= loops[(size_t) i].to) return i;
    return -1;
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

// ---------------------------------------------------------------- typed meters

namespace
{
struct Ratio
{
    long long p = 0, q = 1;
};

long long gcdOf (long long a, long long b)
{
    a = a < 0 ? -a : a;
    b = b < 0 ? -b : b;
    while (b != 0) { const long long t = a % b; a = b; b = t; }
    return a == 0 ? 1 : a;
}

Ratio norm (Ratio r)
{
    if (r.q < 0) { r.p = -r.p; r.q = -r.q; }
    const long long g = gcdOf (r.p, r.q);
    return { r.p / g, r.q / g };
}

struct MeterParser
{
    const std::string& s;
    size_t i = 0;
    std::string error;
    std::vector<long long> bottoms; // numbers right after a fraction bar: the meter's bottom number candidates
    static constexpr long long kLimit = 1000000;

    char peek() const { return i < s.size() ? s[i] : '\0'; }
    bool fail (const std::string& e) { if (error.empty()) error = e; return false; }
    bool big (const Ratio& r) { return r.p > kLimit || r.p < -kLimit || r.q > kLimit; }

    bool expr (Ratio& out)
    {
        if (! term (out)) return false;
        while (peek() == '+' || peek() == '-')
        {
            const char op = s[i++];
            Ratio b;
            if (! term (b)) return false;
            out = norm ({ op == '+' ? out.p * b.q + b.p * out.q : out.p * b.q - b.p * out.q, out.q * b.q });
            if (big (out)) return fail ("Those numbers are too big");
        }
        return true;
    }
    bool term (Ratio& out)
    {
        if (! factor (out)) return false;
        while (peek() == '*' || peek() == ':' || peek() == '/')
        {
            const char op = s[i++];
            const bool literalBottom = op == '/' && std::isdigit ((unsigned char) peek());
            const size_t at = i;
            Ratio b;
            if (! factor (b)) return false;
            if (literalBottom && i - at == std::to_string (b.p).size() && b.q == 1) bottoms.push_back (b.p);
            if (op == '*') out = norm ({ out.p * b.p, out.q * b.q });
            else
            {
                if (b.p == 0) return fail ("Can't divide by zero");
                out = norm ({ out.p * b.q, out.q * b.p });
            }
            if (big (out)) return fail ("Those numbers are too big");
        }
        return true;
    }
    bool factor (Ratio& out)
    {
        if (peek() == '(')
        {
            ++i;
            if (! expr (out)) return false;
            if (peek() != ')') return fail ("A bracket isn't closed");
            ++i;
            return true;
        }
        if (! std::isdigit ((unsigned char) peek()))
            return fail (peek() == '\0' ? "Something is missing at the end" : std::string ("Unexpected \"") + peek() + "\"");
        long long v = 0;
        while (std::isdigit ((unsigned char) peek()))
        {
            v = v * 10 + (s[i++] - '0');
            if (v > kLimit) return fail ("Those numbers are too big");
        }
        out = { v, 1 };
        return true;
    }
};

// "2/8+3/8" or "(2+3)/8": the additive parts; empty when it is anything else
std::vector<std::pair<int, int>> additiveParts (const std::string& t)
{
    std::vector<std::pair<int, int>> parts;
    std::vector<std::string> terms;
    int depth = 0;
    size_t start = 0;
    for (size_t k = 0; k < t.size(); ++k)
    {
        const char c = t[k];
        if (c == '(') ++depth;
        else if (c == ')') --depth;
        else if (depth == 0 && (c == '-' || c == '*' || c == ':')) return {};
        else if (depth == 0 && c == '+') { terms.push_back (t.substr (start, k - start)); start = k + 1; }
    }
    terms.push_back (t.substr (start));
    auto allDigits = [] (const std::string& x) {
        return ! x.empty() && std::all_of (x.begin(), x.end(), [] (char c) { return std::isdigit ((unsigned char) c) != 0; });
    };
    for (auto term : terms)
    {
        // (n/d) in brackets counts as n/d
        while (term.size() > 2 && term.front() == '(' && term.back() == ')' && term.find (')') == term.size() - 1)
            term = term.substr (1, term.size() - 2);
        const auto bar = term.rfind ('/');
        if (bar == std::string::npos) return {};
        const auto top = term.substr (0, bar), bottom = term.substr (bar + 1);
        if (! allDigits (bottom)) return {};
        const int d = std::atoi (bottom.c_str());
        if (allDigits (top)) { parts.push_back ({ std::atoi (top.c_str()), d }); continue; }
        if (top.size() < 3 || top.front() != '(' || top.back() != ')') return {};
        size_t a = 1;
        const auto inner = top.substr (1, top.size() - 2);
        for (size_t k = 0; k <= inner.size(); ++k)
            if (k == inner.size() || inner[k] == '+')
            {
                const auto n = inner.substr (a - 1, k - (a - 1));
                if (! allDigits (n)) return {};
                parts.push_back ({ std::atoi (n.c_str()), d });
                a = k + 2;
            }
    }
    if (parts.size() < 2) return {};
    for (const auto& pr : parts)
        if (pr.first <= 0 || pr.second <= 0 || pr.second > 64 || (pr.second & (pr.second - 1)) != 0) return {};
    return parts;
}
} // namespace

bool parseMeter (const std::string& typed, TimeSig& out, std::string& error)
{
    // the signs as they may be typed: × x X * for times, ÷ : for divided by, − for minus
    std::string t;
    for (size_t k = 0; k < typed.size(); ++k)
    {
        const unsigned char c = (unsigned char) typed[k];
        if (std::isspace (c)) continue;
        if (c == 0xC3 && k + 1 < typed.size() && (unsigned char) typed[k + 1] == 0x97) { t += '*'; ++k; continue; }
        if (c == 0xC3 && k + 1 < typed.size() && (unsigned char) typed[k + 1] == 0xB7) { t += ':'; ++k; continue; }
        if (c == 0xE2 && k + 2 < typed.size() && (unsigned char) typed[k + 1] == 0x88 && (unsigned char) typed[k + 2] == 0x92) { t += '-'; k += 2; continue; }
        if (c == 'x' || c == 'X') { t += '*'; continue; }
        if (c == '[' || c == '{') { t += '('; continue; }
        if (c == ']' || c == '}') { t += ')'; continue; }
        t += (char) c;
    }
    if (t.empty()) { error = "Type a time signature, like 7/8 or (2+3)/8"; return false; }
    MeterParser p { t, 0, {}, {} };
    Ratio r;
    if (! p.expr (r)) { error = p.error; return false; }
    if (p.i != t.size()) { error = p.peek() == ')' ? "There's a closing bracket too many" : std::string ("Unexpected \"") + p.peek() + "\""; return false; }
    if (p.bottoms.empty()) { error = "Add a bottom number, like 5/8"; return false; }
    if (r.p <= 0) { error = "The time signature must come out above zero"; return false; }
    long long den = *std::max_element (p.bottoms.begin(), p.bottoms.end());
    if (den > 64 || (den & (den - 1)) != 0) { error = "Bottom numbers can be 1, 2, 4, 8, 16, 32 or 64"; return false; }
    // over the largest bottom number typed, or a finer one if the total needs it (3/4*1/2 = 3/8)
    while ((r.p * den) % r.q != 0 && den < 64) den *= 2;
    if ((r.p * den) % r.q != 0) { error = "That doesn't come out in whole 64ths"; return false; }
    const long long num = r.p * den / r.q;
    if (num > 256) { error = "That measure would be too long"; return false; }
    out = TimeSig {};
    out.num = (int) num;
    out.den = (int) den;
    // a plain n/d is kept as numbers alone
    const auto bar = t.find ('/');
    const bool plain = bar != std::string::npos && t.find_first_not_of ("0123456789") == bar
                       && t.find_first_not_of ("0123456789", bar + 1) == std::string::npos;
    if (! plain || std::to_string (num) + "/" + std::to_string (den) != t) out.text = t;
    out.parts = additiveParts (t);
    return true;
}

std::string meterLabel (const TimeSig& ts)
{
    if (ts.text.empty()) return std::to_string (ts.num) + "/" + std::to_string (ts.den);
    std::string out;
    for (char c : ts.text)
    {
        if (c == '*') out += "\xc3\x97";
        else if (c == ':') out += "\xc3\xb7";
        else if (c == '-') out += "\xe2\x88\x92";
        else out += c;
    }
    return out;
}

} // namespace staffpaper
