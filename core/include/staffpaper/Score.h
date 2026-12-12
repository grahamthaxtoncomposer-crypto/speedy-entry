// Staff Paper — notation core: the score model.
// Pure C++17, no JUCE, so it can be unit-tested on its own.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace staffpaper
{

using Tick = int64_t;
constexpr Tick PPQ = 960; // ticks per quarter note

// ---------------------------------------------------------------- pitch

// A spelled pitch. `dia` is the diatonic step number counted from C0 (C0 = 0,
// D0 = 1, ... C4 = 28). `alter` is the chromatic alteration in half steps
// (-2 double flat ... +2 double sharp).
struct Pitch
{
    int dia = 28;
    int alter = 0;

    int step() const { return ((dia % 7) + 7) % 7; } // 0 = C ... 6 = B
    int octave() const { return (dia >= 0 ? dia / 7 : (dia - 6) / 7); }
    int midi() const;

    bool operator== (const Pitch& o) const { return dia == o.dia && alter == o.alter; }
    bool operator!= (const Pitch& o) const { return ! (*this == o); }
};

// Spell a MIDI note in a key: sharp keys spell black keys as sharps, flat keys as flats.
Pitch spellMidi (int midiNote, int keyFifths);

// ---------------------------------------------------------------- clefs, keys, meters

// How a loop bracket's passes, or a whole clip, play: forwards each time, backwards each time, or
// forwards and backwards in turn.
enum class PlayDirection
{
    Forward,
    Backwards,
    PingPong,
    Count
};
// the order a click on the play direction buttons goes through
inline PlayDirection nextDirection (PlayDirection d) { return (PlayDirection) (((int) d + 1) % (int) PlayDirection::Count); }

enum class Clef
{
    Treble,
    Bass,
    Alto,
    Tenor,
    Soprano,
    MezzoSoprano,
    Baritone,
    Treble8vb,
    Treble8va,
    Bass8vb,
    Bass8va,
    Percussion,
    Count
};

const char* clefName (Clef);
// Diatonic number of the pitch that sits on the middle staff line.
int clefMiddleLine (Clef);

// Alteration a key signature gives to a step. keyFifths: -7 (7 flats) ... +7 (7 sharps).
int keyAlterForStep (int keyFifths, int step);

// Keys by root and scale, like Bitwig 6's project key: 12 roots (pitch class, 0 = C) and these scales.
constexpr int kScaleCount = 23;
const char* scaleName (int scale);
// The key signature a root and scale is written with: modes take their parent major key's
// signature, minor-type scales the minor signature, the rest the root's major signature.
int keyFifthsFor (int root, int scale);
// A key as stored with the music: root * 32 + scale, or -1 = only the signature is known.
inline int keyCode (int root, int scale) { return root * 32 + scale; }
// "D Dorian", "E\u266d major"... (UTF-8); a bare signature reads as its major key.
std::string keyDisplayName (int fifths, int code);
// MusicXML mode for a scale ("major", "dorian"...), or nullptr when it has none.
const char* scaleXmlMode (int scale);

struct TimeSig
{
    int num = 4;
    int den = 4;
    // A typed meter, e.g. "(2+3)/8", "2/8+3/8" or "3/4*2" (ASCII: + - * for times, : for divided by, / for
    // the fraction bar). num/den above are its total. Empty for a plain num/den.
    std::string text;
    // Its additive parts (num, den) when it is a sum such as (2+3)/8 or 2/8+3/8: notes beam by these parts.
    std::vector<std::pair<int, int>> parts;

    Tick measureLength() const { return (Tick) num * (4 * PPQ / den); }
    bool isCompound() const { return parts.empty() && den >= 8 && num % 3 == 0 && num > 3; }
    bool operator== (const TimeSig& o) const { return num == o.num && den == o.den && text == o.text; }
    bool operator!= (const TimeSig& o) const { return ! (*this == o); }
};

// Reads a typed meter: whole numbers, + - * x × : ÷ /, and parentheses, e.g. "(2+3)/8", "2/8+3/8+3/8",
// "3/4*2", "(3/4)+(5/16)". The total must come out positive and over a bottom number up to 64.
// On success fills `out` (num/den, text, parts) and returns true; else returns false with `error` set.
bool parseMeter (const std::string& typed, TimeSig& out, std::string& error);
// The meter as it reads, e.g. "(2+3)/8", or "6/8" for a plain one (× and ÷ as typed signs).
std::string meterLabel (const TimeSig&);

enum class Barline
{
    Single,
    Double,
    Final,
    Dashed,
    Dotted,
    Thick,
    Invisible,
    Count
};
const char* barlineName (Barline);

// ---------------------------------------------------------------- entries

enum class StemDir
{
    Auto,
    Up,
    Down
};

enum class BeamMode
{
    Auto,        // follow the meter's beaming rules
    BreakBefore, // force a beam break before this entry
    JoinBefore   // force a beam join to the previous entry
};

enum class AccidentalMode
{
    Auto,  // shown when needed
    Force, // courtesy accidental
    Hide
};

struct Note
{
    Pitch pitch;
    bool tieToNext = false;
    AccidentalMode accidental = AccidentalMode::Auto;
    bool parentheses = false;
};

// Dynamics, softest to loudest. Each plays a fixed velocity (PlaybackSettings::dynamicVelocity).
enum class Dynamic
{
    pppp, ppp, pp, p, mp, mf, f, ff, fff, ffff,
    Count
};
const char* dynamicName (Dynamic);

struct Tuplet
{
    int actual = 0; // e.g. 3 in "3 in the time of 2"; 0 = no tuplet
    int normal = 0;
    bool active() const { return actual > 0 && normal > 0; }
};

// Duration value as typed on the number keys: 1 = 64th, 2 = 32nd, 3 = 16th,
// 4 = eighth, 5 = quarter, 6 = half, 7 = whole, 8 = double whole.
Tick baseTicksForValue (int value);

constexpr int kAutoOctaveLedgers = 3;

struct Entry
{
    int value = 5;   // 1..8, see baseTicksForValue
    int dots = 0;
    Tuplet tuplet;
    bool tupletStart = false; // first entry of a tuplet group (draws the bracket)
    bool rest = false;
    std::vector<Note> notes; // empty when rest

    bool hidden = false;
    bool grace = false;
    bool graceSlash = false; // slashed (acciaccatura) grace note
    StemDir stem = StemDir::Auto;
    BeamMode beam = BeamMode::Auto;
    bool flatBeam = false;

    // articulations / phrasing
    bool staccato = false;
    bool tenuto = false;
    bool accent = false;
    bool slurStart = false;
    bool slurEnd = false;

    // Octave line placed by hand: starts at this note (+1 8va, -1 8vb, +2 15ma,
    // -2 15mb) and runs to the next note with octaveEnd in this staff and layer.
    // Notes are always stored at the pitch they sound: an octave line only
    // changes where they are written. Lines come automatically past
    // kAutoOctaveLedgers ledger lines; noAutoOctave = the line was deleted here.
    int octaveStart = 0;
    bool octaveEnd = false;
    bool noAutoOctave = false;

    // A clef change drawn just before this entry (mid-measure clef change).
    std::optional<Clef> clefBefore;

    // A dynamic mark at this entry; it sets the velocity from here on in this staff.
    std::optional<Dynamic> dynamic;
    // Hand-set velocity from the velocity lane (1..127); 0 = worked out from the dynamics.
    int velocity = 0;

    Tick duration() const; // 0 for grace notes
    int findNote (int dia) const; // index of the note at this staff position, or -1
    void sortNotes();
};

// ---------------------------------------------------------------- measures, staves, score

struct MeasureInfo
{
    std::optional<TimeSig> timeSig; // meter change at this measure
    std::optional<int> keyFifths;   // key change at this measure
    int keyName = -1;               // its root and scale (keyCode), -1 = just the signature
    Barline barline = Barline::Single; // barline at the END of the measure
    bool repeatStart = false;
    bool repeatEnd = false;
    int repeatTimes = 2; // total passes for an end repeat
    unsigned endingMask = 0; // bit n set = this measure belongs to ending n+1; 0 = not an ending
    Tick pickupLength = 0; // >0 = this measure is shorter (pickup / anacrusis)
};

// Up to four independent layers (voices) per staff. Layer 1 is the main one;
// when another layer has music, layers 1 and 3 take stems up, 2 and 4 down.
constexpr int kLayers = 4;

struct StaffMeasure
{
    std::optional<Clef> clefChange;
    std::array<std::vector<Entry>, kLayers> layers;

    bool multiLayer() const; // more than one layer has entries
};

struct Staff
{
    Clef clef = Clef::Treble;
    int midiChannel = 1; // 1..16
    std::vector<StaffMeasure> measures;
};

// Defaults follow Classical-era performance practice: ordinary notes are
// slightly detached, staccato is light and short, notes under a slur connect
// (a small overlap), the first note of a slur leans a little and the last
// note of a slur is lifted (shortened and softer). All adjustable.
struct PlaybackSettings
{
    double normalLength = 0.88;   // fraction of written length for plain notes
    double staccatoLength = 0.40; // fraction of written length for staccato
    int staccatoVelocity = -8;    // staccato is lighter
    double tenutoLength = 1.00;
    double legatoOverlap = 0.04;  // slurred notes overlap the next by this fraction
    double slurEndLength = 0.70;  // the last note of a slur is lifted
    int slurStartVelocity = 8;    // the first note of a slur leans slightly
    int slurEndVelocity = -10;    // ...and the last note tapers
    int velocity = 80;            // before the first dynamic mark
    int accentBoost = 20;
    // Fixed velocity for each dynamic, pppp ... ffff.
    std::array<int, (size_t) Dynamic::Count> dynamicVelocity { 12, 22, 34, 46, 58, 70, 84, 98, 112, 124 };
};

// The custom loop mode of a loop bracket or a clip, set up in its right-click menu: `passes` times (0 = on and on;
// ping-pong counts each way as a pass), then where it goes each time it is done (1st time, 2nd time...; the last entry
// holds): a bracket's or clip's id, or one of the kGo values there. `direction` is only its memory while another mode
// is on: what plays is the bracket's or clip's own direction.
constexpr int kMaxPasses = 9999; // of a loop bracket or a clip's custom loop

struct CustomLoop
{
    int passes = 2;
    std::vector<uint32_t> goTo;
    PlayDirection direction = PlayDirection::Forward;
    bool operator== (const CustomLoop& o) const { return passes == o.passes && goTo == o.goTo && direction == o.direction; }
};

struct Score
{
    TimeSig timeSig;   // opening meter
    int keyFifths = 0; // opening key
    int keyName = -1;  // its root and scale (keyCode), -1 = just the signature
    // velocity lane: how far the nodes that share a position (chords, layers, staves, other tracks) are
    // spread apart, 0 = not at all ... kSpreadSteps = as far as they go without reaching the next note's
    static constexpr int kSpreadSteps = 1000;
    int velocitySpread = 0;
    // Loop brackets: each one, while on, makes playing this clip go round measures from..to (both included)
    // (or only part of the first and the last: fromTick is where it starts in measure `from`, toTick where it
    // ends in measure `to`, 0 = at the measure's end)
    // `passes` times in all (0 = until it is switched off), then play on past it; apart from repeat signs.
    // Brackets sit side by side (never overlapping), sorted by their first measure; one that is off keeps
    // its place. `direction` says how each pass goes: Forward repeats it, Backwards plays it back to front,
    // PingPong goes forwards, then backwards, and so on (each way is one pass).
    // The clip's own `direction` works the same way on the whole clip; inside a bracket that is on, the bracket's
    // direction counts instead.
    // `mode` is what happens after its passes, like a clip's play mode: Loop plays on past it, Once (one pass) stops,
    // Next goes to another bracket: `goTo` says where each time it is done (1st time, 2nd time...): a bracket's id,
    // kGoNext (the next bracket that is on), kGoOn (on past it) or kGoStop; past the last entry the last one holds.
    // Empty = the next bracket. With no passes given (0), Next plays it once.
    // Custom: the bracket's own `custom` loop: its passes, then where it goes (empty = on past it).
    enum class BracketMode { Loop, Once, Next, Custom, Count };
    struct LoopBracket
    {
        static constexpr uint32_t kGoStop = 0, kGoNext = 0xffffffffu, kGoOn = 0xfffffffeu;
        uint32_t id = 0; // lasting, in this clip (tidyLoops gives one)
        BracketMode mode = BracketMode::Loop;
        std::vector<uint32_t> goTo;
        bool on = true;
        int from = 0, to = 0;
        Tick fromTick = 0, toTick = 0;
        int passes = 0;
        PlayDirection direction = PlayDirection::Forward;
        CustomLoop custom;
        bool operator== (const LoopBracket& o) const
        {
            return on == o.on && from == o.from && to == o.to && fromTick == o.fromTick && toTick == o.toTick && passes == o.passes && direction == o.direction
                   && mode == o.mode && goTo == o.goTo && custom == o.custom;
        }
    };
    std::vector<LoopBracket> loops;
    bool loopsOn = true; // the loop button: while off the brackets are hidden and none of them plays (each keeps its own `on`)
    bool loopsShown() const { return loopsOn && ! loops.empty(); }
    PlayDirection direction = PlayDirection::Forward;
    // puts the brackets in order inside the clip, and shortens (or drops) one that would overlap the one before
    void tidyLoops();
    // changes how a bracket plays; a custom loop keeps its direction for the next time it is picked
    static void setLoopMode (LoopBracket& l, BracketMode m, PlayDirection d = PlayDirection::Forward);
    static void nextLoopMode (LoopBracket& l); // Loop, Loop backwards, Loop ping-pong, Once, Next, Custom, and round again
    // the bracket over measure m, else -1
    int loopAt (int m) const;
    // the bracket over a written position, else -1
    int loopAtTick (Tick t) const;
    // where a bracket starts and ends in written ticks, and putting it there (end > start)
    Tick loopStart (const LoopBracket& l) const;
    Tick loopEnd (const LoopBracket& l) const;
    void placeLoop (LoopBracket& l, Tick start, Tick end) const;
    std::vector<MeasureInfo> measures;
    std::vector<Staff> staves;
    PlaybackSettings playback;
    std::string title;
    // What the lower staff of a grand staff looked like when the grand staff was turned off, so turning
    // it on again puts each layer back on its staff with its clefs (kept while open, not saved).
    struct LowerStaffMemo
    {
        bool valid = false;
        Clef clef = Clef::Bass;
        int midiChannel = 1;
        std::vector<std::optional<Clef>> clefChanges;              // per measure
        std::array<std::vector<std::vector<std::optional<Clef>>>, kLayers> clefBefore; // [lower layer][measure][entry]
        std::array<int, kLayers> fromLower { -1, -1, -1, -1 };     // top layer -> the lower layer it came from
    } lowerMemo;

    static Score makeEmpty (int numMeasures = 4, bool grandStaff = false);

    int numMeasures() const { return (int) measures.size(); }
    void appendMeasure(); // adds a measure across all staves
    void insertMeasure (int index);
    void removeMeasure (int index);
    void setGrandStaff (bool on);
    bool isGrandStaff() const { return staves.size() >= 2; }

    TimeSig timeSigAt (int measure) const;
    int keyAt (int measure) const;
    int keyNameAt (int measure) const; // keyCode of the key in force, -1 if only the signature is known
    Clef clefAt (int staff, int measure) const; // clef in force at the START of a measure
    // Clef in force at an entry (includes mid-measure changes); entry == size() = end of measure.
    Clef clefAtEntry (int staff, int measure, int entry, int layer = 0) const;
    // Clef in force at a time inside a measure (mid-measure changes in any layer count).
    Clef clefAtTick (int staff, int measure, Tick tick) const;
    Tick measureCapacity (int measure) const; // nominal length (pickup aware)
    Tick measureStart (int measure) const;    // written (unrolled-repeat-free) position
    int measureAtTick (Tick t) const;          // measure containing a written position (last one if past the end)
    Tick contentLength (int staff, int measure, int layer = 0) const;
    Tick onsetOf (int staff, int measure, int layer, int entry) const; // relative to the measure start

    // The alteration a note at `dia` gets by default at entry `entryIndex` of a
    // measure: carried accidentals earlier in the measure, else the key signature.
    int contextAlter (int staff, int measure, int entryIndex, int dia, int layer = 0) const;
    // The accidental to draw for a note, or nullopt for none.
    std::optional<int> displayedAccidental (int staff, int measure, int entryIndex, int noteIndex, int layer = 0) const;
};

} // namespace staffpaper
