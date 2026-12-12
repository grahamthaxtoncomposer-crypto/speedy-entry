// Staff Paper — keyboard map: key strokes -> editor commands.
// The map is plain text so it can be corrected without rebuilding.
#pragma once

#include <map>
#include <string>
#include <vector>

namespace staffpaper
{

enum class Command
{
    None,
    // entry
    EnterValue,         // arg = 1..8; enter/replace with a note of that value at the cursor pitch
    InsertValue,        // arg = 1..8; insert a note before the insertion point
    EnterRestValue,     // arg = 1..8; enter a rest of that value
    Dot,
    StartTuplet,        // arg = 3..9 (n in the time of the next lower power of two)
    TupletDialog,       // custom ratio (handled by the UI, which calls Editor::startTuplet)
    AddChordNote,       // add the pitch at the crossbar to the entry (or turn a rest into a note)
    RemoveChordNote,
    ToggleRest,         // note <-> rest
    DeleteEntry,        // delete the note or rest and pull the rest of the measure left
    ClearToRest,        // turn the note into a rest of the same length
    // pitch
    RaiseHalfStep,
    LowerHalfStep,
    RaiseHalfStepMeasure,
    LowerHalfStepMeasure,
    Enharmonic,
    EnharmonicMeasure,
    ToggleAccidental,   // show/hide; forces a courtesy accidental when none would show
    AccidentalParens,
    SetAccidental,      // arg 1 double flat, 2 flat, 3 natural, 4 sharp, 5 double sharp (again = back to the key's)
    // ties, beams, stems
    TieNext,
    TiePrevious,
    BreakJoinBeam,
    ResetBeams,
    FlatBeam,
    FreezeStem,         // cycles up / down
    AutoStem,
    HideEntry,
    GraceNote,
    SlashGraceNote,
    FreezeAccidental,
    // articulations and phrasing (playback-aware)
    Staccato,
    Tenuto,
    Accent,
    SlurStart,
    SlurEnd,
    // navigation
    CursorUp,
    CursorDown,
    OctaveUp,
    OctaveDown,
    PrevEntry,
    NextEntry,
    PrevMeasure,
    NextMeasure,
    StaffUp,
    StaffDown,
    ToggleInsertMode,
    // layers (voices)
    SetLayer,           // arg = 1..4
    ToggleVoice,        // switch between layer 1 and 2
    // entry frame and selection
    ToggleFrame,        // leave the entry frame, or go back into the last measure
    SelectNext,         // extend the selection by one entry to the right
    SelectPrev,
    SelectMeasure,
    SelectAll,
    Copy,
    Cut,
    Paste,
    MoveNoteLater,      // the selection one grid step later (Overwrite or Push, see Editor::lengthMode)
    MoveNoteEarlier,
    CopyVelocities,     // keep the selected notes' velocities (as they play) for the two pastes below
    PasteVelocities,    // copied velocities onto the selected notes note by note, in order (the pattern repeats)
    MoveLayers,         // the Move layers box (handled by the UI, which calls Editor::moveLayers)
    ClearSelection,     // delete the selected music (rests remain in layer 1)
    // dynamics
    SetDynamic,         // arg = 1 (pppp) ... 10 (ffff)
    DynamicsMenu,       // handled by the UI
    ShowCommands,       // handled by the UI
    PrevClip,           // handled by the UI
    NextClip,
    // general
    Undo,
    Redo,
    MeasureMenu,
    // staves and clefs
    MoveToStaffAbove,   // move the note (or the selected notes) to the staff above
    MoveToStaffBelow,
    GrandStaff,         // single staff <-> grand staff (split at middle C, which goes up top)
    SetClef,            // arg = 1 treble, 2 bass, 3 alto, 4 tenor, 5 treble 8vb, 6 treble 8va, 7 bass 8vb, 8 bass 8va
    OctaveLine,         // arg = 1 8va, 2 8vb, 3 15ma, 4 15mb, 0 remove: over the selection, or on the note
    // selection editing
    DeleteMusic,        // delete the selection or note: asks how (turn into rests, close the gap in the measure or the clip)
    Transpose,          // arg = 1 up a step, 2 down a step, 3 up a half step, 4 down a half step, 5 up an octave, 6 down an octave
    DoubleDurations,
    HalveDurations,
    // staff settings
    SetKey,             // arg = fifths + 8 (1 = 7 flats ... 8 = C ... 15 = 7 sharps): that major key from the measure
    KeyMenu,            // handled by the UI: every root and scale
    SetMeter,           // arg = num * 100 + den: time signature from the measure
    MeterDialog,        // the window to type a time signature in, e.g. (2+3)/8 (handled by the UI)
    DeleteMeasures,     // delete the selected measures (or the insertion bar's) and pull the music after them together
    SplitClip,          // split the clip in two at the insertion bar (or the selection's start) (handled by the UI)
    SplitClipAtMeasure, // split the clip in two at the start of that measure (handled by the UI)
    SplitClipAtMeasureEnd, // split the clip in two at the end of that measure (handled by the UI)
    // loop brackets (handled by the UI): the bracket under the mouse, else the one at the insertion bar
    LoopBrackets,       // the loop button: show or hide them (a clip without any gets one)
    LoopNew,            // a new one, over the selection or from the insertion bar
    LoopSwitch,         // on / off, as a click on it
    LoopMode,           // its play mode button: the next way to play
    LoopPasses,         // the window for any number of passes
    LoopDelete,         // its x
    Count
};

const char* commandName (Command);

// What kind of command it is: when it can run, whether it keeps a selection, whether the measures need
// spacing again afterwards. One table answers these for every command, so the editor, the staff view
// and the buttons all agree.
enum class CommandGroup { Entering, Pitch, Notation, Moving, Selecting, Staff, History, Window };
enum class Availability { Frame, FrameOrSelection, Always }; // Frame: only with the entry frame open
struct CommandTraits
{
    CommandGroup group = CommandGroup::Entering;
    Availability when = Availability::Frame;
    bool keepsSelection = false; // otherwise running it ends the selection
    bool changesLayout = false;  // the measures need spacing again afterwards
    bool byWindow = false;       // the window shows a menu or dialog for it; the editor itself does nothing
};
const CommandTraits& traitsOf (Command);
Command commandFromName (const std::string&);

// Modifier bits. "ctrl" means Ctrl on Windows/Linux and Command on macOS.
enum Mods : unsigned
{
    ModShift = 1u,
    ModCtrl = 2u,
    ModAlt = 4u, // Alt / Option
};

// Named non-character keys live above the Unicode range we care about.
enum SpecialKey : int
{
    KeyUp = 0x110000,
    KeyDown,
    KeyLeft,
    KeyRight,
    KeyEnter,
    KeyBackspace,
    KeyDelete,
    KeyInsert,
    KeyTab,
    KeyEscape,
    KeyHome,
    KeyEnd,
    KeyPageUp,
    KeyPageDown,
    KeySpace,
};

struct KeyStroke
{
    int key = 0;       // lowercase character code, or a SpecialKey
    unsigned mods = 0; // Mods bits
    bool operator< (const KeyStroke& o) const { return key != o.key ? key < o.key : mods < o.mods; }
    bool operator== (const KeyStroke& o) const { return key == o.key && mods == o.mods; }
};

std::string describeKey (const KeyStroke&);
bool parseKey (const std::string& text, KeyStroke& out);

struct Binding
{
    Command command = Command::None;
    int arg = 0;
};

class KeyMap
{
public:
    static KeyMap defaults();
    static const char* defaultText();

    // Parse "key = Command [arg]" lines; '#' starts a comment. Returns problems found.
    std::vector<std::string> load (const std::string& text);
    std::string save() const;

    Binding lookup (const KeyStroke& k) const;
    void bind (const KeyStroke& k, Binding b) { map[k] = b; }
    void unbind (const KeyStroke& k) { map.erase (k); }
    void clear() { map.clear(); }
    // Every key bound to this command (and arg), in key order.
    std::vector<KeyStroke> keysFor (Command c, int arg) const;
    const std::map<KeyStroke, Binding>& bindings() const { return map; }
    // The whole map as a file that replaces the defaults (starts with "clear").
    std::string saveComplete() const { return "clear\n" + save(); }

private:
    std::map<KeyStroke, Binding> map;
};

} // namespace staffpaper
