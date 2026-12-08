// Staff Paper — the keyboard-driven note entry editor.
// Behaves like a classic entry frame: an insertion bar moves through
// the entries of a measure, a crossbar marks the pitch, and number keys enter
// notes of a given value at the crossbar.
#pragma once

#include "staffpaper/KeyMap.h"
#include "staffpaper/Score.h"

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace staffpaper
{

// An octave line as drawn: from note (m0, i0) to note (m1, i1) in one staff's layer.
struct OctaveSpan
{
    int shift; // +1 8va, -1 8vb, +2 15ma, -2 15mb
    int m0, i0, m1, i1;
    bool manual; // placed (or reshaped) by hand; else automatic
};
// Hand-placed and automatic octave lines of a staff's layer, in order.
std::vector<OctaveSpan> octaveSpans (const Score&, int staff, int layer);
// The octave each entry is written away from where it sounds: [measure][entry].
std::vector<std::vector<int>> octaveShifts (const Score&, int staff, int layer);

struct Cursor
{
    int staff = 0;
    int measure = 0;
    int entry = 0;   // index of the entry under the insertion bar; == size() means the empty slot at the end
    int dia = 34;    // crossbar pitch (diatonic number), defaults to B4
    int layer = 0;   // 0..kLayers-1
    // Grid cursor: how far past the music in the measure the insertion bar stands (only in the empty slot at the
    // end, on a grid line). Typing there fills the room before it with rests. Always 0 with the free grid.
    Tick gap = 0;
};

// A selected stretch of music: whole staves, from one written time to another.
struct Selection
{
    bool active = false;
    int staffFrom = 0, staffTo = 0; // inclusive
    Tick start = 0, end = 0;        // written ticks from the start of the score

    bool contains (int staff, Tick t) const { return active && staff >= staffFrom && staff <= staffTo && t >= start && t < end; }
};

// Copied music: for each staff, every layer as a run of entries starting at the copy start.
// Velocities copied on their own (Copy velocities): each note's velocity as it plays, in time order,
struct VelocityClip
{
    std::vector<int> velocities;
};

struct Clipboard
{
    Tick length = 0;
    std::vector<std::array<std::vector<Entry>, kLayers>> staves;
    bool empty() const { return staves.empty(); }
};

class Editor
{
public:
    explicit Editor (Score& score);

    // Run a command. Returns false when nothing changed (so the caller can let the key through).
    // Leaving a measure you were writing in fills the rest of it with rests (the plug-in turns this on).
    bool fillOnLeave = false;
    bool perform (Command cmd, int arg = 0);
    bool perform (const Binding& b) { return perform (b.command, b.arg); }

    // MIDI-keyboard entry: if this returns non-empty pitches, number keys enter a chord
    // of these MIDI notes (or a rest when nothing is held and midi entry is on).
    std::function<std::vector<int>()> heldMidiNotes;
    bool midiEntry = false;

    const Cursor& cursor() const { return cur; }
    // How the insertion bar moves through the empty part of a measure. 0 = free (the classic way: from entry
    // to entry, the empty part is one slot); a step in ticks = the grid (it stops on every grid line, as in
    // Dorico); -1 = the measure grid (only the start of the measure).
    void setCursorGrid (Tick step);
    Tick getCursorGrid() const { return cursorGrid; }
    // The grid step in this measure, 0 when free.
    Tick cursorStep (int measure) const;
    void setCursor (Cursor c); // also opens the entry frame there

    // The entry frame (the enlarged measure). When it is closed, entry keys do nothing.
    bool frameActive() const { return frame; }
    void setFrameActive (bool on);

    const Selection& selection() const { return sel; }
    void setSelection (const Selection& s) { sel = s; if (onChange) onChange(); }
    void clearSelection() { sel.active = false; }
    // Written position of the insertion bar.
    Tick cursorTick() const;

    // Shared by every editor, so music can be copied from one clip to another.
    static Clipboard& clipboard();
    static VelocityClip& velocityClipboard();

    // Play these MIDI notes once, short (on the given channel 1..16).
    std::function<void (const std::vector<int>& notes, int channel)> onAudition;
    // The insertion bar moved up or down (in the entry frame): the pitch a note would get there.
    std::function<void (int midi, int channel)> onCursorPitch;
    bool insertMode() const { return insert; }
    void setInsertMode (bool on) { insert = on; if (onChange) onChange(); }
    const Tuplet& pendingTuplet() const { return tupletPending; }
    const std::string& lastMessage() const { return message; }
    void setMessage (const std::string& m) { message = m; if (onChange) onChange(); }

    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }
    void checkpoint(); // push an undo snapshot (call before external edits, e.g. from menus)
    void edited() { changed(); }
    // Start a tuplet: the next `actual` entries play in the time of `normal`.
    void startTuplet (int actual, int normal); // call after editing the score directly (menus)
    void clearHistory();

    // Index of the entry that edit commands (dot, accidentals, ties...) act on:
    // the entry under the insertion bar, or the one just entered when the bar
    // sits in the empty slot at the end of the measure. -1 if none.
    int targetEntry() const;

    // Selection editing (also used by the mouse tools).
    void copySelection();
    bool clearSelectionMusic();
    bool pasteAtCursor();
    // Move (or copy) the selected music between layers: to[l] = the layer that layer l's
    // music goes to, -1 = it stays. Each destination is used once. Every source is read
    // before anything is written, so swaps and chains (1->2, 2->3) work. The destination's
    // music in the selection is replaced; a moved layer left behind is emptied.
    bool moveLayers (const std::array<int, kLayers>& to, bool copy);
    // Flip the stem of the entry at the insertion bar, or of every selected note, from the
    // way it shows now; notes beamed to it turn with it.
    bool flipStems();
    // Set the accidental (-2..2) on the note at the crossbar, or on every selected note;
    // when every one already has it, they go back to what the key gives.
    bool setAccidental (int alter);
    bool setDynamic (int dynamicIndex); // 0..9 = pppp..ffff on the target entry; toggles off when the same

    // Move the note at the crossbar (or the whole entry, or every selected note) to
    // the staff above (dir -1) or below (+1). It keeps its rhythm: it joins a chord
    // there when the rhythm matches, else it goes into the first layer with room.
    bool moveToStaff (int dir);
    // Moving notes into another track (past this score's top or bottom staff):
    // liftNotes takes what moveToStaff would move out of this score (leaving rests, one undo step);
    // dropNotes puts them on a staff of this score, each at its measure and offset there.
    struct Lifted
    {
        int staff = 0, layer = 0, measure = 0;
        Tick offset = 0; // from the start of its measure
        Entry rhythm;
        std::vector<Note> notes;
    };
    std::vector<Lifted> liftNotes();
    void dropNotes (int staff, const std::vector<Lifted>& music);
    // Single staff -> grand staff splits the music at middle C (C4 and up stay on
    // top). Grand staff -> single staff brings the lower staff's notes back up.
    bool setGrandStaff (bool on);
    // Put a clef at the insertion bar (the staff's opening clef at the very start).
    // With a selection: a clef for each selected staff where the selection starts.
    bool setClefAtCursor (Clef c);
    // Put a clef on one staff: at the start of measure m (entry -1; measure 0 = the opening clef),
    // or just before entry i of the layer. Each staff of a grand staff has its own clefs.
    bool setClefAt (int staff, int layer, int m, int i, Clef c);
    bool restoreLowerStaff();

    // Octave lines over the selection, or the line (or note) at the insertion bar:
    // kind 1 8va, 2 8vb, 3 15ma, 4 15mb, 0 remove (written at concert pitch), 5 automatic.
    bool setOctaveLine (int kind);
    // A line picked on the staff: delete it (the notes go back to concert pitch),
    // or move its ends to other notes (the change is kept, the automatic lines leave it alone).
    bool removeOctaveLine (int staff, int layer, const OctaveSpan& line);
    bool reshapeOctaveLine (int staff, int layer, const OctaveSpan& line, int m0, int i0, int m1, int i1);
    // Other marks picked on the staff (kind 1 slur, 2 dynamic, 3 staccato, 4 tenuto, 5 accent, 6 clef change
    // (i0 -1 = at the start of measure m0), 7 time signature, 8 key signature (of measure m0), 9 tie (of note i1)),
    // on note (m0, i0) (a slur runs to (m1, i1)): take it off, or move it (a slur's end) to another note.
    bool removeMark (int kind, int staff, int layer, int m0, int i0, int m1, int i1);
    bool moveMark (int kind, int staff, int layer, int m0, int i0, int m1, int i1, int end, int toM, int toI);

    // What happens when a note or rest doesn't fit in the rest of the measure.
    enum class Overflow
    {
        Ask,   // call onOverflow and wait for resolveOverflow (Push when nobody asks)
        Tie,   // split it with a tie over the barline into the next measure, whose music moves along inside it
               // (if that measure is then too full, ask again about it)
        Push,  // split it with a tie and push all the following music along to the end of the clip (rebar)
        Meter, // give the measure a time signature that fits
        Leave  // leave the measure too full
    };
    Overflow overflowPolicy = Overflow::Ask;
    std::function<void()> onOverflow;
    bool overflowPending() const { return pendingOverflow.valid; }
    // Settle the measure that was too full. Ask = cancel (undo the entry).
    void resolveOverflow (Overflow choice);
    // Settle it with this time signature for the measure (asks again if it still doesn't fit).
    void resolveOverflowWithMeter (TimeSig ts);
    // The measure waiting for a choice.
    int overflowMeasure() const { return pendingOverflow.valid ? pendingOverflow.measure : -1; }
    // A meter that fits the too-full measure (e.g. 5/4), if there is one.
    std::optional<TimeSig> fittingMeter() const;

    // Deleting music: the selection, or the note or rest at the insertion bar.
    enum class DeleteMode
    {
        Ask,          // call onDeleteAsk and wait for deleteMusic (Rests when nobody asks)
        Rests,        // turn it into rests of the same length; nothing moves
        CloseMeasure, // close the gap in the measure: the music after it moves left, rests fill the end of the measure
        CloseClip     // close the gap in the whole clip: all the music after it moves left and is barred again
    };
    DeleteMode deletePolicy = DeleteMode::Ask;
    std::function<void()> onDeleteAsk;
    bool deleteMusic (DeleteMode how);
    // Something that Command::DeleteMusic would delete.
    bool hasMusicToDelete() const;

    // Transpose the selection (or the note at the insertion bar): kind 1 up a step,
    // 2 down a step, 3 up a half step, 4 down a half step, 5 up an octave, 6 down an octave.
    bool transpose (int kind);
    // Lengthen or shorten every selected note and rest by one grid step (lengthStep,
    // 0 = one measure); lengths that need it are written as tied values, and the
    // music after the selection moves along or back.
    bool scaleDurations (bool longer);
    void setLengthStep (Tick step) { lengthStep = std::max<Tick> (0, step); }
    // What a longer (or moved) note does to the music after it: Push moves it along (a measure that gets
    // too full asks, like typing does); Overwrite writes over it (the total length stays the same).
    enum class LengthMode { Push, Overwrite };
    LengthMode lengthMode = LengthMode::Push;
    // Lengthen/shorten (move false) or move (move true) the selection by one grid step; dir +1 / -1.
    bool reshapeSelection (bool move, int dir);
    // The note after (or before) the selection becomes the selection.
    bool stepSelection (int dir);
    Tick getLengthStep() const { return lengthStep; }

    // Staff settings: the measure they go on (the selection's first measure, else the insertion bar's),
    // a key from there on (fifths + its root and scale as keyCode, -1 = just the signature), a time signature.
    int targetMeasure() const;
    bool setKeyAt (int measure, int fifths, int code);
    bool setTimeSigAt (int measure, TimeSig ts);
    // A typed time signature such as "(2+3)/8" or "2/8+3/8" from targetMeasure(); false (and why in the message) if it can't be read.
    bool setMeterText (const std::string& typed);
    // Velocities only (a velocity belongs to its note): copy the selection's, paste them note by note
    // in time order; a longer target repeats the pattern. Pasted velocities count as set by hand.
    bool copyVelocities();
    bool pasteVelocities();
    // Delete the measures the selection covers (else the insertion bar's) across all staves; the music after
    // them moves up. Meter, key and clef changes in force after them stay. The last measure can't go.
    bool deleteMeasures();
    // Where Split clip cuts: the selection's start, else the insertion bar; measureEdge -1 = the start of that
    // measure, +1 = its end (the start of the next one), 0 = right there.
    Tick splitPoint (int measureEdge) const;

    // Called after every change; the plugin rebuilds playback from it.
    std::function<void()> onChange;

private:
    Score& score;
    Cursor cur;
    bool insert = false;
    Tuplet tupletPending;
    int tupletRemaining = 0;
    std::string message;
    Tick lengthStep = PPQ / 4; // one grid step for Lengthen/Shorten, 0 = a measure
    Tick cursorGrid = 0;       // see setCursorGrid
    void normaliseGap();
    bool fillGapWithRests();
    bool frame = true;
    Selection sel;
    Tick selAnchor = -1;

    std::vector<Score> undoStack, redoStack;

    // The entry most recently entered; edit keys act on it until the cursor moves.
    struct Ref
    {
        bool valid = false;
        int staff = 0, measure = 0, entry = 0, layer = 0;
    } last;

    std::vector<Entry>& entries() { return score.staves[cur.staff].measures[cur.measure].layers[cur.layer]; }
    std::vector<Entry>& entriesAt (const Ref& r) { return score.staves[r.staff].measures[r.measure].layers[r.layer]; }
    bool targetRef (Ref& out) const;
    Entry* target();
    Note* targetNote (Entry& e);
    Entry* previousEntry (const Ref& r, Ref* where = nullptr);

    bool enterValue (int value, bool forceInsert, bool asRest);
    Entry makeEntry (int value, bool asRest);
    int fitMeasure (int staff, int measure, int layer, bool cascade = true); // returns entries carried into the next measure
    Ref pendingOverflow;
    std::optional<Overflow> forcedOverflow;
    std::optional<TimeSig> chosenMeter;
    struct OctaveTarget { int staff, layer, m0, i0, m1, i1; };
    bool setOctaveLineOn (const std::vector<OctaveTarget>& spans, int shift);
    Ref chainedOverflow;
    void afterEdit (int staff, int measure, int layer);
    void audition (const Ref& r);
    void extendSelection (int delta);
    Tick removeRange (int staff, int layer, Tick from, Tick to); // returns the end of what was removed
    std::vector<Entry> extractRange (int staff, int layer, Tick from, Tick to) const;
    std::vector<int> stemUnit (int staff, int measure, int layer, int index) const;
    bool stemShowsUp (int staff, int measure, int layer, const std::vector<int>& unit) const;
    void insertAt (int staff, int layer, Tick at, std::vector<Entry> entries);
    void ensureMeasure (int index);
    void placeNotes (int staff, int preferredLayer, Tick at, const Entry& rhythm, const std::vector<Note>& notes);
    static void makeRest (Entry& e);
    void resetVelocitiesFrom (int staff, Tick from);
    void clampCursor();
    void changed();
    void navigated() { last.valid = false; cur.gap = 0; }
    // The measure (staff, layer) last edited: once the cursor leaves it, what's left of it fills with rests.
    struct EditedMeasure { bool valid = false; int staff = 0, measure = 0, layer = 0; } lastEdited;
    bool filling = false;
    void fillLeftMeasure();
    bool performInner (Command cmd, int arg);
    // one handler per command group (see traitsOf)
    bool performEntering (Command, int arg);
    bool performPitch (Command, int arg);
    bool performNotation (Command, int arg);
    bool performMoving (Command, int arg);
    bool performSelecting (Command, int arg);
    bool performStaff (Command, int arg);
    bool performHistory (Command, int arg);
    bool moveEntry (int delta);
    bool alterTarget (int delta, bool wholeMeasure);
    bool enharmonic (bool wholeMeasure);
    // the commands that act on every selected entry when there is a selection
    bool applyToSelection (Command cmd);
    void forSelected (const std::function<void (Entry&, int staff, int measure, int layer, int index)>& f);
    // the run of entries of one staff's layer from measure m0 to the end, laid out into measures again from m0
    void rebarFrom (int staff, int layer, int m0, std::vector<Entry> run);
    void placeRun (int staff, int layer, int mFrom, int mTo, std::vector<Entry> run);
    void padMeasure (int staff, int measure, int layer);
    void trimMeasuresTo (int count);
    bool deleteRange (int staff, int layer, Tick from, Tick to, DeleteMode how, int onlyM = -1, int onlyI = -1);
};

// Split a score at a written tick into `head` (before) and `tail` (after). A cut inside a measure gives each
// half a time signature that fits it (4/4 cut after beat 2: 2/4 + 2/4) and the measures after it keep theirs.
// Notes across the cut are cut in two; the tail starts with the clefs, key and dynamic in force there.
// False (with `why`) when the cut is at the very start or end, or inside a tuplet.
bool splitScore (const Score& score, Tick at, Score& head, Score& tail, std::string& why);

// Split a length into tie-able note values (largest first, dotted where possible).
std::vector<std::pair<int, int>> decomposeTicks (Tick length); // {value, dots}

} // namespace staffpaper
