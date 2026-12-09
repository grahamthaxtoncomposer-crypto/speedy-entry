#include "staffpaper/Editor.h"
#include "staffpaper/MidiImport.h"

#include <limits>

#include "staffpaper/Layout.h"
#include "staffpaper/Playback.h"

#include <algorithm>
#include <map>
#include <cstdlib>

namespace staffpaper
{

std::vector<std::pair<int, int>> decomposeTicks (Tick length)
{
    std::vector<std::pair<int, int>> out;
    while (length >= baseTicksForValue (1))
    {
        bool took = false;
        for (int v = 8; v >= 1 && ! took; --v)
            for (int dots = 1; dots >= 0; --dots)
            {
                Entry probe;
                probe.value = v;
                probe.dots = dots;
                if (dots == 1 && v == 1) continue;
                if (probe.duration() <= length)
                {
                    out.push_back ({ v, dots });
                    length -= probe.duration();
                    took = true;
                    break;
                }
            }
        if (! took) break;
    }
    return out;
}

Editor::Editor (Score& s) : score (s)
{
    clampCursor();
}

void Editor::setCursor (Cursor c)
{
    cur = c;
    frame = true;
    clampCursor();
    navigated();
    cur.gap = c.gap;
    normaliseGap();
    fillLeftMeasure();
}

void Editor::setFrameActive (bool on)
{
    frame = on;
    message = on ? "" : "Entry frame closed (Esc opens it again)";
    fillLeftMeasure();
    if (onChange) onChange();
}

void Editor::fillLeftMeasure()
{
    // Like classic note entry: leave a measure you were writing in and the rest of it becomes rests.
    if (! fillOnLeave || ! lastEdited.valid || pendingOverflow.valid) return;
    if (frame && cur.staff == lastEdited.staff && cur.measure == lastEdited.measure && cur.layer == lastEdited.layer) return;
    const auto e = lastEdited;
    lastEdited.valid = false;
    if (e.staff >= (int) score.staves.size() || e.measure >= score.numMeasures()) return;
    auto& es = score.staves[(size_t) e.staff].measures[(size_t) e.measure].layers[(size_t) e.layer];
    if (es.empty()) return;
    const Tick have = score.contentLength (e.staff, e.measure, e.layer);
    const Tick cap = score.measureCapacity (e.measure);
    if (have <= 0 || have >= cap) return;
    for (const auto& [value, dots] : beatValues (have, cap - have, score.timeSigAt (e.measure)))
    {
        Entry r;
        r.rest = true;
        r.value = value;
        r.dots = dots;
        es.push_back (r);
    }
    filling = true;
    changed();
    filling = false;
}

Clipboard& Editor::clipboard()
{
    static Clipboard c;
    return c;
}

VelocityClip& Editor::velocityClipboard()
{
    static VelocityClip c;
    return c;
}

Tick Editor::cursorTick() const
{
    return score.measureStart (cur.measure) + score.onsetOf (cur.staff, cur.measure, cur.layer, cur.entry) + cur.gap;
}

void Editor::setCursorGrid (Tick step)
{
    cursorGrid = step;
    normaliseGap();
}

Tick Editor::cursorStep (int measure) const
{
    if (cursorGrid > 0) return cursorGrid;
    if (cursorGrid < 0) return score.measureCapacity (measure);
    return 0;
}

void Editor::normaliseGap()
{
    // the gap only exists in the empty slot at the end, with a grid, inside the measure, on a grid line
    if (cur.gap <= 0 || cur.staff >= (int) score.staves.size() || cur.measure >= score.numMeasures()
        || cur.entry < (int) entries().size())
    {
        cur.gap = 0;
        return;
    }
    const Tick step = cursorStep (cur.measure);
    const Tick have = score.contentLength (cur.staff, cur.measure, cur.layer);
    const Tick cap = score.measureCapacity (cur.measure);
    if (step <= 0 || have >= cap)
    {
        cur.gap = 0;
        return;
    }
    Tick at = std::min (have + cur.gap, cap - 1);
    at = (at / step) * step;           // down to its grid line
    cur.gap = std::max<Tick> (0, at - have);
}

bool Editor::fillGapWithRests()
{
    // Grid cursor: the room between the music and the insertion bar becomes rests (beamed to the beats)
    if (cur.gap <= 0 || cur.entry < (int) entries().size()) return false;
    const Tick have = score.contentLength (cur.staff, cur.measure, cur.layer);
    auto& es = entries();
    for (const auto& [value, dots] : beatValues (have, cur.gap, score.timeSigAt (cur.measure)))
    {
        Entry r;
        r.rest = true;
        r.value = value;
        r.dots = dots;
        es.push_back (r);
    }
    cur.entry = (int) es.size();
    cur.gap = 0;
    return true;
}

void Editor::audition (const Ref& r)
{
    if (! onAudition || ! r.valid) return;
    const auto& es = score.staves[r.staff].measures[r.measure].layers[r.layer];
    if (r.entry < 0 || r.entry >= (int) es.size() || es[r.entry].rest) return;
    std::vector<int> notes;
    for (const auto& n : es[r.entry].notes) notes.push_back (std::clamp (n.pitch.midi(), 0, 127));
    onAudition (notes, std::clamp (score.staves[r.staff].midiChannel, 1, 16));
}

void Editor::clampCursor()
{
    if (score.staves.empty()) score = Score::makeEmpty();
    cur.staff = std::clamp (cur.staff, 0, (int) score.staves.size() - 1);
    cur.layer = std::clamp (cur.layer, 0, kLayers - 1);
    cur.measure = std::clamp (cur.measure, 0, score.numMeasures() - 1);
    cur.entry = std::clamp (cur.entry, 0, (int) entries().size());
    cur.dia = std::clamp (cur.dia, 0, 74);
}

void Editor::checkpoint()
{
    undoStack.push_back (score);
    if (undoStack.size() > 300) undoStack.erase (undoStack.begin());
    redoStack.clear();
}

void Editor::clearHistory()
{
    undoStack.clear();
    redoStack.clear();
}

void Editor::changed()
{
    // Every dynamic belongs to a note: one left on a rest moves on to the next
    // note in that layer (or goes, if none follows).
    for (auto& st : score.staves)
        for (int l = 0; l < kLayers; ++l)
        {
            std::optional<Dynamic> carry;
            int carryOctave = 0;
            Entry* prevNote = nullptr;
            for (auto& sm : st.measures)
                for (auto& e : sm.layers[(size_t) l])
                {
                    // octave line ends belong to notes too
                    if (e.rest)
                    {
                        if (e.octaveStart != 0 && e.octaveEnd) e.octaveStart = 0, e.octaveEnd = false; // a one-note line
                        if (e.octaveStart != 0) carryOctave = e.octaveStart;
                        if (e.octaveEnd && prevNote) prevNote->octaveEnd = true;
                        e.octaveStart = 0;
                        e.octaveEnd = false;
                        e.noAutoOctave = false;
                    }
                    else
                    {
                        if (carryOctave != 0 && e.octaveStart == 0) e.octaveStart = carryOctave;
                        carryOctave = 0;
                        prevNote = &e;
                    }
                    if (e.rest && e.dynamic)
                    {
                        carry = e.dynamic;
                        e.dynamic.reset();
                    }
                    else if (! e.rest && carry)
                    {
                        if (! e.dynamic) e.dynamic = carry;
                        carry.reset();
                    }
                }
        }
    clampCursor();
    normaliseGap();
    if (onChange) onChange();
}

void Editor::ensureMeasure (int index)
{
    while (score.numMeasures() <= index)
        score.appendMeasure();
}

// ---------------------------------------------------------------- targets

bool Editor::targetRef (Ref& out) const
{
    if (last.valid && last.staff < (int) score.staves.size() && last.measure < score.numMeasures()
        && last.entry < (int) score.staves[last.staff].measures[last.measure].layers[last.layer].size())
    {
        out = last;
        return true;
    }
    const auto& es = score.staves[cur.staff].measures[cur.measure].layers[cur.layer];
    if (cur.entry < (int) es.size())
    {
        out = { true, cur.staff, cur.measure, cur.entry, cur.layer };
        return true;
    }
    if (! es.empty())
    {
        out = { true, cur.staff, cur.measure, (int) es.size() - 1, cur.layer };
        return true;
    }
    return false;
}

int Editor::targetEntry() const
{
    Ref r;
    if (! targetRef (r) || r.measure != cur.measure || r.staff != cur.staff || r.layer != cur.layer) return -1;
    return r.entry;
}

Entry* Editor::target()
{
    Ref r;
    if (! targetRef (r)) return nullptr;
    return &entriesAt (r)[r.entry];
}

Note* Editor::targetNote (Entry& e)
{
    if (e.rest || e.notes.empty()) return nullptr;
    const int i = e.findNote (cur.dia);
    if (i >= 0) return &e.notes[i];
    if (e.notes.size() == 1) return &e.notes[0];
    return nullptr;
}

Entry* Editor::previousEntry (const Ref& r, Ref* where)
{
    int m = r.measure, i = r.entry - 1;
    while (m >= 0)
    {
        auto& es = score.staves[r.staff].measures[m].layers[r.layer];
        if (i >= 0 && i < (int) es.size())
        {
            if (where) *where = { true, r.staff, m, i, r.layer };
            return &es[i];
        }
        --m;
        if (m >= 0) i = (int) score.staves[r.staff].measures[m].layers[r.layer].size() - 1;
    }
    return nullptr;
}

// ---------------------------------------------------------------- entering

Entry Editor::makeEntry (int value, bool asRest)
{
    Entry e;
    e.value = value;
    if (asRest)
    {
        e.rest = true;
    }
    else if (midiEntry && heldMidiNotes)
    {
        const auto held = heldMidiNotes();
        if (held.empty())
            e.rest = true;
        else
        {
            const int key = score.keyAt (cur.measure);
            for (int n : held)
                e.notes.push_back ({ spellMidi (n, key) });
            e.sortNotes();
            cur.dia = e.notes.front().pitch.dia;
        }
    }
    else
    {
        Note n;
        n.pitch.dia = cur.dia;
        n.pitch.alter = score.contextAlter (cur.staff, cur.measure, cur.entry, cur.dia, cur.layer);
        e.notes.push_back (n);
    }

    if (tupletPending.active() && tupletRemaining > 0)
    {
        e.tuplet = tupletPending;
        e.tupletStart = (tupletRemaining == tupletPending.actual);
        if (--tupletRemaining == 0) tupletPending = {};
    }
    return e;
}

bool Editor::enterValue (int value, bool forceInsert, bool asRest)
{
    checkpoint();
    // Writing on at the end of a full measure carries on in the next one (a new
    // measure at the end of the clip).
    if (cur.entry >= (int) entries().size() && ! entries().empty() && ! tupletPending.active()
        && score.contentLength (cur.staff, cur.measure, cur.layer) >= score.measureCapacity (cur.measure))
    {
        ensureMeasure (cur.measure + 1);
        cur.measure++;
        cur.entry = 0;
    }
    fillGapWithRests();
    auto& es = entries();
    const bool onEntry = cur.entry < (int) es.size();

    if (onEntry && ! insert && ! forceInsert)
    {
        // A number key on an existing entry changes its value.
        auto& e = es[cur.entry];
        e.value = value;
        e.dots = 0;
        if (asRest)
        {
            e.rest = true;
            e.notes.clear();
        }
        last = { true, cur.staff, cur.measure, cur.entry, cur.layer };
        cur.entry++;
    }
    else
    {
        Entry e = makeEntry (value, asRest);
        // a layer other than 1 may start part way into the measure: nothing to do, it starts where it is
        es.insert (es.begin() + cur.entry, e);
        last = { true, cur.staff, cur.measure, cur.entry, cur.layer };
        cur.entry++;
    }
    const Ref typed = last;
    afterEdit (cur.staff, cur.measure, cur.layer);
    message.clear();
    if (! asRest) audition (last.valid ? last : typed);
    changed();
    return true;
}

int Editor::fitMeasure (int staff, int measure, int layer, bool cascade)
{
    auto& es = score.staves[staff].measures[measure].layers[layer];
    const Tick cap = score.measureCapacity (measure);
    Tick total = 0;
    for (const auto& e : es) total += e.duration();
    if (total <= cap) return 0;

    // Move overflowing material from the end into the next measure, tied across the barline.
    std::vector<Entry> carry;
    while (total > cap && ! es.empty())
    {
        Entry e = es.back();
        es.pop_back();
        const Tick d = e.duration();
        const Tick start = total - d;
        total = start;
        if (start >= cap || e.tuplet.active() || e.grace)
        {
            carry.insert (carry.begin(), e); // moves whole
            continue;
        }
        // split: [start, cap) stays, the rest carries
        auto keep = decomposeTicks (cap - start);
        auto rest = decomposeTicks (d - (cap - start));
        std::vector<Entry> keepEntries, restEntries;
        auto makePiece = [&e] (std::pair<int, int> vd, bool tieOut) {
            Entry p = e;
            p.value = vd.first;
            p.dots = vd.second;
            p.slurEnd = false;
            for (auto& n : p.notes) n.tieToNext = tieOut ? true : n.tieToNext;
            return p;
        };
        for (size_t i = 0; i < keep.size(); ++i)
        {
            auto p = makePiece (keep[i], ! e.rest);
            keepEntries.push_back (p);
        }
        for (size_t i = 0; i < rest.size(); ++i)
        {
            const bool lastPiece = (i + 1 == rest.size());
            Entry p = makePiece (rest[i], ! e.rest && ! lastPiece);
            if (lastPiece)
            {
                for (size_t k = 0; k < p.notes.size(); ++k) p.notes[k].tieToNext = e.notes[k].tieToNext;
                p.slurEnd = e.slurEnd;
            }
            p.slurStart = false;
            p.staccato = p.tenuto = p.accent = false;
            p.dynamic.reset();
            p.clefBefore.reset();
            p.beam = BeamMode::Auto;
            restEntries.push_back (p);
        }
        // only the last kept piece and middle pieces lose articulations that belong to the attack
        for (size_t i = 1; i < keepEntries.size(); ++i)
        {
            keepEntries[i].slurStart = false;
            keepEntries[i].staccato = keepEntries[i].tenuto = keepEntries[i].accent = false;
        }
        es.insert (es.end(), keepEntries.begin(), keepEntries.end());
        carry.insert (carry.begin(), restEntries.begin(), restEntries.end());
        total = cap;
    }
    ensureMeasure (measure + 1);
    auto& next = score.staves[staff].measures[measure + 1].layers[layer];
    next.insert (next.begin(), carry.begin(), carry.end());
    if (cascade) fitMeasure (staff, measure + 1, layer, true); // everything after moves along
    return (int) carry.size();
}

void Editor::afterEdit (int staff, int measure, int layer)
{
    if (! filling) lastEdited = { true, staff, measure, layer };
    const int before = (int) score.staves[staff].measures[measure].layers[layer].size();
    int carried = 0;
    if (score.contentLength (staff, measure, layer) > score.measureCapacity (measure))
    {
        auto policy = forcedOverflow ? *forcedOverflow : overflowPolicy;
        if (policy == Overflow::Ask && ! onOverflow) policy = Overflow::Push;
        switch (policy)
        {
            case Overflow::Ask:
                pendingOverflow = { true, staff, measure, 0, layer };
                onOverflow();
                return; // the cursor waits until the choice is made
            case Overflow::Tie:
            {
                // into the next measure only; if that one is now too full, ask again about it
                carried = fitMeasure (staff, measure, layer, false);
                const bool asking = overflowPolicy == Overflow::Ask && onOverflow;
                if (measure + 1 < score.numMeasures() && score.contentLength (staff, measure + 1, layer) > score.measureCapacity (measure + 1))
                {
                    if (asking) chainedOverflow = { true, staff, measure + 1, 0, layer };
                    else fitMeasure (staff, measure + 1, layer, true); // nobody to ask: carry on to the end

                }
                break;
            }
            case Overflow::Push: carried = fitMeasure (staff, measure, layer); break;
            case Overflow::Meter:
            {
                const Ref saved = pendingOverflow;
                pendingOverflow = { true, staff, measure, 0, layer };
                if (auto ts = chosenMeter ? chosenMeter : fittingMeter())
                {
                    const TimeSig old = score.timeSigAt (measure);
                    if (measure + 1 < score.numMeasures() && ! score.measures[(size_t) measure + 1].timeSig)
                        score.measures[(size_t) measure + 1].timeSig = old;
                    score.measures[(size_t) measure].timeSig = *ts;
                }
                else
                    carried = fitMeasure (staff, measure, layer);
                pendingOverflow = saved;
                break;
            }
            case Overflow::Leave: break;
        }
    }
    const int after = (int) score.staves[staff].measures[measure].layers[layer].size();

    if (cur.staff == staff && cur.layer == layer && cur.measure == measure + 1)
        cur.entry += carried;

    if (last.valid && last.staff == staff && last.layer == layer && last.measure == measure && last.entry >= after)
    {
        // the entry we just typed moved (partly) into the next measure
        last.measure = measure + 1;
        last.entry = last.entry - after;
        if (last.entry >= carried) last.entry = carried - 1;
        if (last.entry < 0) last.valid = false;
    }

    if (cur.staff == staff && cur.layer == layer && cur.measure == measure)
    {
        const bool atEnd = cur.entry >= after;
        const bool full = score.contentLength (staff, measure, layer) >= score.measureCapacity (measure);
        if (atEnd && full)
        {
            // jump to the next measure, past anything that was carried over
            ensureMeasure (measure + 1);
            const int overflowIntoCursor = std::max (0, cur.entry - after);
            cur.measure = measure + 1;
            cur.entry = std::max (carried, overflowIntoCursor);
        }
    }
    (void) before;
}

// ---------------------------------------------------------------- pitch edits

bool Editor::alterTarget (int delta, bool wholeMeasure)
{
    Ref r;
    if (! targetRef (r)) return false;
    auto& es = entriesAt (r);
    Note* n = targetNote (es[r.entry]);
    if (! n) return false;
    checkpoint();
    const int dia = n->pitch.dia;
    const int newAlter = std::clamp (n->pitch.alter + delta, -2, 2);
    n->pitch.alter = newAlter;
    if (wholeMeasure)
        for (size_t i = (size_t) r.entry + 1; i < es.size(); ++i)
            for (auto& other : es[i].notes)
                if (other.pitch.dia == dia) other.pitch.alter = newAlter;
    audition (r);
    changed();
    return true;
}

static bool respell (Pitch& p)
{
    const int midi = p.midi();
    std::vector<Pitch> options;
    for (int d = p.dia - 2; d <= p.dia + 2; ++d)
    {
        Pitch q { d, 0 };
        q.alter = midi - q.midi();
        if (std::abs (q.alter) <= 2) options.push_back (q);
    }
    if (options.size() < 2) return false;
    std::stable_sort (options.begin(), options.end(), [] (const Pitch& a, const Pitch& b) {
        return std::abs (a.alter) < std::abs (b.alter);
    });
    for (size_t i = 0; i < options.size(); ++i)
        if (options[i] == p)
        {
            p = options[(i + 1) % options.size()];
            return true;
        }
    p = options.front();
    return true;
}

bool Editor::enharmonic (bool wholeMeasure)
{
    Ref r;
    if (! targetRef (r)) return false;
    auto& es = entriesAt (r);
    auto& e = es[r.entry];
    if (e.rest) return false;
    checkpoint();
    Note* n = targetNote (e);
    if (n)
    {
        const Pitch old = n->pitch;
        respell (n->pitch);
        if (wholeMeasure)
            for (size_t i = (size_t) r.entry + 1; i < es.size(); ++i)
                for (auto& other : es[i].notes)
                    if (other.pitch == old) other.pitch = n->pitch;
        if (cur.dia == old.dia) cur.dia = n->pitch.dia;
    }
    else
    {
        for (auto& note : e.notes) respell (note.pitch);
    }
    e.sortNotes();
    changed();
    return true;
}

// ---------------------------------------------------------------- navigation

bool Editor::moveEntry (int delta)
{
    const Tick gap0 = cur.gap;
    navigated();
    const auto atEnd = [this] { return cur.entry >= (int) entries().size(); };
    if (delta < 0)
    {
        const Tick step = cursorStep (cur.measure);
        if (gap0 > 0 && step > 0)
        {
            // back one grid line; the last one before the music's end is the slot right after it
            const Tick have = score.contentLength (cur.staff, cur.measure, cur.layer);
            const Tick prev = ((have + gap0 - 1) / step) * step;
            cur.gap = prev > have ? prev - have : 0;
        }
        else if (cur.entry > 0) cur.entry--;
        else if (cur.measure > 0)
        {
            cur.measure--;
            const Tick have = score.contentLength (cur.staff, cur.measure, cur.layer);
            const Tick cap = score.measureCapacity (cur.measure);
            const Tick stepThere = cursorStep (cur.measure);
            if (stepThere > 0 && have < cap)
            {
                // grid cursor: onto the last grid line of the measure's empty part
                cur.entry = (int) entries().size();
                cur.gap = std::max<Tick> (0, ((cap - 1) / stepThere) * stepThere - have);
            }
            else cur.entry = std::max (0, (int) entries().size() - 1);
        }
        else return false;
    }
    else
    {
        if (! atEnd()) cur.entry++;
        else
        {
            // grid cursor: on through the empty part of the measure, one grid line at a time
            const Tick step = cursorStep (cur.measure);
            const Tick have = score.contentLength (cur.staff, cur.measure, cur.layer);
            const Tick cap = score.measureCapacity (cur.measure);
            const Tick next = step > 0 ? ((have + gap0) / step + 1) * step : cap;
            if (step > 0 && have < cap && next < cap)
                cur.gap = next - have;
            else
            {
                ensureMeasure (cur.measure + 1);
                cur.measure++;
                cur.entry = 0;
            }
        }
    }
    changed();
    return true;
}

void Editor::startTuplet (int actual, int normal)
{
    actual = std::clamp (actual, 2, 64);
    normal = std::clamp (normal, 1, 64);
    tupletPending = { actual, normal };
    tupletRemaining = actual;
    message = "Tuplet " + std::to_string (actual) + ":" + std::to_string (normal);
    changed();
}

// ---------------------------------------------------------------- commands

bool Editor::perform (Command cmd, int arg)
{
    if (cmd == Command::Undo || cmd == Command::Redo) lastEdited.valid = false;
    const bool ok = performInner (cmd, arg);
    if (cmd == Command::Undo || cmd == Command::Redo) lastEdited.valid = false;
    else fillLeftMeasure();
    return ok;
}

bool Editor::performInner (Command cmd, int arg)
{
    message.clear();
    // a too-full measure waits for its answer (undo also cancels it)
    if (pendingOverflow.valid)
    {
        if (cmd != Command::Undo) return false;
        pendingOverflow.valid = false;
    }

    // In a selection (frame closed) the arrows step from note to note, as in other notation programs
    if (! frame && sel.active && (cmd == Command::PrevEntry || cmd == Command::NextEntry))
        return stepSelection (cmd == Command::NextEntry ? 1 : -1);

    // With the entry frame closed only some commands work; the rest wait for Esc or a click.
    const auto& tr = traitsOf (cmd);
    if (! frame && (tr.when == Availability::Frame || (tr.when == Availability::FrameOrSelection && ! sel.active))) return false;
    // Moving or typing ends a selection; the selection commands keep it.
    if (! tr.keepsSelection)
    {
        sel.active = false;
        selAnchor = -1;
    }

    if (sel.active && applyToSelection (cmd)) return true;

    if (traitsOf (cmd).byWindow) return false; // the window's menus and dialogs
    switch (traitsOf (cmd).group)
    {
        case CommandGroup::Entering: return performEntering (cmd, arg);
        case CommandGroup::Pitch: return performPitch (cmd, arg);
        case CommandGroup::Notation: return performNotation (cmd, arg);
        case CommandGroup::Moving: return performMoving (cmd, arg);
        case CommandGroup::Selecting: return performSelecting (cmd, arg);
        case CommandGroup::Staff: return performStaff (cmd, arg);
        case CommandGroup::History: return performHistory (cmd, arg);
        case CommandGroup::Window: return false;
    }
    return false;
    return false;
}

// entering notes and rests at the insertion bar, and deleting
bool Editor::performEntering (Command cmd, int arg)
{
    switch (cmd)
    {
        case Command::DeleteMusic:
            if (! hasMusicToDelete()) return false;
            if (deletePolicy == DeleteMode::Ask && onDeleteAsk) { onDeleteAsk(); return true; }
            return deleteMusic (deletePolicy == DeleteMode::Ask ? DeleteMode::Rests : deletePolicy);
        case Command::MoveNoteLater: return reshapeSelection (true, 1);
        case Command::MoveNoteEarlier: return reshapeSelection (true, -1);
        case Command::DoubleDurations: return scaleDurations (true);
        case Command::HalveDurations: return scaleDurations (false);
        case Command::EnterValue: return enterValue (std::clamp (arg, 1, 8), false, false);
        case Command::InsertValue: return enterValue (std::clamp (arg, 1, 8), true, false);
        case Command::EnterRestValue: return enterValue (std::clamp (arg, 1, 8), false, true);
        case Command::Dot:
        {
            Ref r;
            if (! targetRef (r)) return false;
            checkpoint();
            auto& e = entriesAt (r)[r.entry];
            e.dots = (e.dots + 1) % 4; // up to three dots, then back to none
            last = r;
            afterEdit (r.staff, r.measure, r.layer);
            changed();
            return true;
        }
        case Command::StartTuplet:
        {
            const int n = std::clamp (arg, 2, 9);
            int normal = 1;
            while (normal * 2 < n) normal *= 2;
            if (n == 2) normal = 3; // duplet: 2 in the time of 3
            startTuplet (n, normal);
            return true;
        }
        case Command::AddChordNote:
        {
            Entry* e = target();
            if (! e) return false;
            checkpoint();
            Note n;
            n.pitch.dia = cur.dia;
            n.pitch.alter = score.contextAlter (cur.staff, cur.measure, cur.entry, cur.dia, cur.layer);
            if (e->rest)
            {
                e->rest = false;
                e->notes = { n };
            }
            else if (e->findNote (cur.dia) < 0)
            {
                e->notes.push_back (n);
                e->sortNotes();
            }
            Ref r;
            if (targetRef (r)) audition (r);
            changed();
            return true;
        }
        case Command::RemoveChordNote:
        {
            Entry* e = target();
            if (! e || e->rest) return false;
            const int i = e->findNote (cur.dia);
            if (i < 0) return false;
            checkpoint();
            if (e->notes.size() > 1)
                e->notes.erase (e->notes.begin() + i);
            else
            {
                e->notes.clear();
                e->rest = true;
            }
            changed();
            return true;
        }
        case Command::ToggleRest:
        {
            Entry* e = target();
            if (! e) return false;
            checkpoint();
            if (e->rest)
            {
                Note n;
                n.pitch.dia = cur.dia;
                n.pitch.alter = score.contextAlter (cur.staff, cur.measure, cur.entry, cur.dia, cur.layer);
                e->rest = false;
                e->notes = { n };
            }
            else
            {
                e->rest = true;
                e->notes.clear();
                e->staccato = e->tenuto = e->accent = false;
            }
            changed();
            return true;
        }
        case Command::ClearToRest:
        {
            if (sel.active) return clearSelectionMusic();
            if (! frame) return false;
            Entry* e = target();
            if (! e || e->rest) return false;
            checkpoint();
            const auto dyn = e->dynamic;
            makeRest (*e);
            e->dynamic = dyn;
            for (auto& n : e->notes) n.tieToNext = false;
            changed();
            return true;
        }
        case Command::DeleteEntry:
        {
            if (sel.active) return deleteMusic (DeleteMode::CloseMeasure);
            if (! frame) return false;
            Ref r;
            if (! targetRef (r)) return false;
            checkpoint();
            auto& es = entriesAt (r);
            const auto dyn = es[(size_t) r.entry].dynamic;
            const Entry gone = es[(size_t) r.entry];
            es.erase (es.begin() + r.entry);
            // its dynamic moves on to the next note
            if (dyn && r.entry < (int) es.size() && ! es[(size_t) r.entry].dynamic) es[(size_t) r.entry].dynamic = dyn;
            // and an octave line's ends move to the neighbours
            if (r.entry < (int) es.size() && gone.octaveStart != 0 && ! gone.octaveEnd && es[(size_t) r.entry].octaveStart == 0)
                es[(size_t) r.entry].octaveStart = gone.octaveStart;
            if (r.entry > 0 && gone.octaveEnd && gone.octaveStart == 0) es[(size_t) r.entry - 1].octaveEnd = true;
            if (r.staff == cur.staff && r.measure == cur.measure && r.entry < cur.entry) cur.entry--;
            last.valid = false;
            changed();
            return true;
        }
        case Command::SlashGraceNote:
        {
            Ref r;
            if (! targetRef (r)) return false;
            checkpoint();
            auto& e = entriesAt (r)[r.entry];
            if (e.grace && e.graceSlash) e.grace = e.graceSlash = false;
            else e.grace = e.graceSlash = true;
            if (e.grace && e.value > 4) e.value = 4; // slashed grace notes are flagged
            afterEdit (r.staff, r.measure, r.layer);
            changed();
            return true;
        }
        case Command::GraceNote:
        {
            Ref r;
            if (! targetRef (r)) return false;
            checkpoint();
            auto& e = entriesAt (r)[r.entry];
            e.grace = ! e.grace;
            e.graceSlash = false;
            afterEdit (r.staff, r.measure, r.layer);
            changed();
            return true;
        }
        case Command::ToggleInsertMode:
            insert = ! insert;
            message = insert ? "Insert mode" : "Overwrite mode";
            changed();
            return true;
        case Command::SetLayer:
        case Command::ToggleVoice:
        {
            const int l = (cmd == Command::ToggleVoice) ? (cur.layer == 1 ? 0 : 1) : std::clamp (arg - 1, 0, kLayers - 1);
            navigated();
            const Tick t = score.onsetOf (cur.staff, cur.measure, cur.layer, cur.entry);
            cur.layer = l;
            // land on the entry at (or after) the same time in the new layer
            const auto& es = entries();
            Tick pos = 0;
            int i = 0;
            while (i < (int) es.size() && pos < t) pos += es[(size_t) i++].duration();
            cur.entry = i;
            message = "Layer " + std::to_string (l + 1);
            changed();
            return true;
        }
        case Command::SetDynamic: return setDynamic (std::clamp (arg - 1, 0, (int) Dynamic::Count - 1));
        default: return false;
    }
}

// pitches and accidentals
bool Editor::performPitch (Command cmd, int arg)
{
    switch (cmd)
    {
        case Command::Transpose: return transpose (arg);
        case Command::RaiseHalfStep: return alterTarget (+1, false);
        case Command::LowerHalfStep: return alterTarget (-1, false);
        case Command::RaiseHalfStepMeasure: return alterTarget (+1, true);
        case Command::LowerHalfStepMeasure: return alterTarget (-1, true);
        case Command::SetAccidental: return setAccidental (std::clamp (arg, 1, 5) - 3);
        case Command::Enharmonic: return enharmonic (false);
        case Command::EnharmonicMeasure: return enharmonic (true);
        case Command::ToggleAccidental:
        {
            Ref r;
            if (! targetRef (r)) return false;
            auto& e = entriesAt (r)[r.entry];
            Note* n = targetNote (e);
            if (! n) return false;
            checkpoint();
            if (n->accidental != AccidentalMode::Auto)
                n->accidental = AccidentalMode::Auto;
            else
            {
                const auto shown = score.displayedAccidental (r.staff, r.measure, r.entry, (int) (n - e.notes.data()));
                n->accidental = shown ? AccidentalMode::Hide : AccidentalMode::Force;
            }
            changed();
            return true;
        }
        case Command::AccidentalParens:
        {
            Entry* e = target();
            Note* n = e ? targetNote (*e) : nullptr;
            if (! n) return false;
            checkpoint();
            n->parentheses = ! n->parentheses;
            if (n->parentheses && n->accidental == AccidentalMode::Auto) n->accidental = AccidentalMode::Force;
            changed();
            return true;
        }
        case Command::FreezeAccidental:
        {
            Ref r;
            if (! targetRef (r)) return false;
            auto& e = entriesAt (r)[r.entry];
            Note* n = targetNote (e);
            if (! n) return false;
            checkpoint();
            n->accidental = (n->accidental == AccidentalMode::Force) ? AccidentalMode::Auto : AccidentalMode::Force;
            changed();
            return true;
        }
        default: return false;
    }
}

// ties, beams, stems and marks
bool Editor::performNotation (Command cmd, int)
{
    switch (cmd)
    {
        case Command::TieNext:
        {
            Entry* e = target();
            if (! e || e->rest) return false;
            checkpoint();
            if (Note* n = (e->findNote (cur.dia) >= 0 ? &e->notes[e->findNote (cur.dia)] : nullptr))
                n->tieToNext = ! n->tieToNext;
            else
            {
                const bool any = std::any_of (e->notes.begin(), e->notes.end(), [] (const Note& n) { return n.tieToNext; });
                for (auto& n : e->notes) n.tieToNext = ! any;
            }
            changed();
            return true;
        }
        case Command::TiePrevious:
        {
            Ref r, pr;
            if (! targetRef (r)) return false;
            Entry* p = previousEntry (r, &pr);
            if (! p || p->rest) return false;
            checkpoint();
            const auto& e = entriesAt (r)[r.entry];
            bool any = false;
            for (auto& pn : p->notes)
                for (const auto& n : e.notes)
                    if (n.pitch.midi() == pn.pitch.midi()) { pn.tieToNext = ! pn.tieToNext; any = true; }
            if (! any) for (auto& pn : p->notes) pn.tieToNext = ! pn.tieToNext;
            changed();
            return true;
        }
        case Command::BreakJoinBeam:
        {
            Ref r;
            if (! targetRef (r)) return false;
            checkpoint();
            const auto joined = beamedToPrevious (score, r.staff, r.measure, r.layer);
            auto& e = entriesAt (r)[r.entry];
            e.beam = joined[r.entry] ? BeamMode::BreakBefore : BeamMode::JoinBefore;
            changed();
            return true;
        }
        case Command::ResetBeams:
        {
            checkpoint();
            for (auto& e : entries()) { e.beam = BeamMode::Auto; e.flatBeam = false; }
            changed();
            return true;
        }
        case Command::FlatBeam:
        {
            Entry* e = target();
            if (! e) return false;
            checkpoint();
            e->flatBeam = ! e->flatBeam;
            changed();
            return true;
        }
        case Command::FreezeStem:
            return flipStems();
        case Command::AutoStem:
        {
            Ref r;
            if (! targetRef (r)) return false;
            checkpoint();
            for (int i : stemUnit (r.staff, r.measure, r.layer, r.entry))
                score.staves[(size_t) r.staff].measures[(size_t) r.measure].layers[(size_t) r.layer][(size_t) i].stem = StemDir::Auto;
            changed();
            return true;
        }
        case Command::HideEntry:
        case Command::Staccato:
        case Command::Tenuto:
        case Command::Accent:
        case Command::SlurStart:
        case Command::SlurEnd:
        {
            Ref r;
            if (! targetRef (r)) return false;
            checkpoint();
            auto& e = entriesAt (r)[r.entry];
            switch (cmd)
            {
                case Command::HideEntry: e.hidden = ! e.hidden; break;
                case Command::Staccato: e.staccato = ! e.staccato; if (e.staccato) e.tenuto = false; break;
                case Command::Tenuto: e.tenuto = ! e.tenuto; if (e.tenuto) e.staccato = false; break;
                case Command::Accent: e.accent = ! e.accent; break;
                case Command::SlurStart: e.slurStart = ! e.slurStart; break;
                case Command::SlurEnd: e.slurEnd = ! e.slurEnd; break;
                default: break;
            }
            changed();
            return true;
        }
        default: return false;
    }
}

// moving the insertion bar
bool Editor::performMoving (Command cmd, int)
{
    switch (cmd)
    {
        case Command::CursorUp:
        case Command::CursorDown:
        case Command::OctaveUp:
        case Command::OctaveDown:
        {
            const int step = cmd == Command::CursorUp ? 1 : cmd == Command::CursorDown ? -1 : cmd == Command::OctaveUp ? 7 : -7;
            cur.dia = std::clamp (cur.dia + step, 0, 74);
            changed();
            if (onCursorPitch && frame)
            {
                Pitch p;
                p.dia = cur.dia;
                p.alter = score.contextAlter (cur.staff, cur.measure, cur.entry, cur.dia, cur.layer);
                onCursorPitch (std::clamp (p.midi(), 0, 127), std::clamp (score.staves[(size_t) cur.staff].midiChannel, 1, 16));
            }
            return true;
        }
        case Command::PrevEntry: return moveEntry (-1);
        case Command::NextEntry: return moveEntry (+1);
        case Command::PrevMeasure:
            if (cur.measure == 0) return false;
            navigated();
            cur.measure--;
            cur.entry = 0;
            changed();
            return true;
        case Command::NextMeasure:
            navigated();
            ensureMeasure (cur.measure + 1);
            cur.measure++;
            cur.entry = 0;
            changed();
            return true;
        case Command::StaffUp:
        case Command::StaffDown:
        {
            const int s = cur.staff + (cmd == Command::StaffUp ? -1 : +1);
            if (s < 0 || s >= (int) score.staves.size()) return false;
            navigated();
            const Clef from = score.clefAtEntry (cur.staff, cur.measure, cur.entry, cur.layer);
            cur.staff = s;
            cur.entry = std::min (cur.entry, (int) entries().size());
            // keep the crossbar at the same place on the staff
            cur.dia = cur.dia - clefMiddleLine (from) + clefMiddleLine (score.clefAtEntry (cur.staff, cur.measure, cur.entry, cur.layer));
            cur.entry = std::min (cur.entry, (int) entries().size());
            changed();
            return true;
        }
        case Command::ToggleFrame:
            setFrameActive (! frame);
            return true;
        default: return false;
    }
}

// selecting, copy and paste
bool Editor::performSelecting (Command cmd, int)
{
    switch (cmd)
    {
        case Command::SelectNext: extendSelection (+1); return true;
        case Command::SelectPrev: extendSelection (-1); return true;
        case Command::SelectMeasure:
            sel = { true, cur.staff, cur.staff, score.measureStart (cur.measure), score.measureStart (cur.measure) + score.measureCapacity (cur.measure) };
            changed();
            return true;
        case Command::SelectAll:
            sel = { true, 0, (int) score.staves.size() - 1, 0, score.measureStart (score.numMeasures()) };
            message = "Selected everything";
            changed();
            return true;
        case Command::Copy:
            if (! sel.active) return false;
            copySelection();
            message = "Copied";
            changed();
            return true;
        case Command::Cut:
            if (! sel.active) return false;
            copySelection();
            clearSelectionMusic();
            message = "Cut";
            return true;
        case Command::ClearSelection: return clearSelectionMusic();
        case Command::Paste: return pasteAtCursor();
        case Command::CopyVelocities: return copyVelocities();
        case Command::PasteVelocities: return pasteVelocities();
        case Command::MoveLayers: return false; // the window asks which layers go where
        case Command::MeterDialog: return false; // the window takes the typed time signature (setMeterText)
        case Command::DeleteMeasures: return deleteMeasures();
        case Command::SplitClip:
        case Command::SplitClipAtMeasure:
        case Command::SplitClipAtMeasureEnd: return false; // the plugin makes the new clip (splitScore)
        default: return false;
    }
}

// staves, clefs, keys, time signatures and octave lines
bool Editor::performStaff (Command cmd, int arg)
{
    switch (cmd)
    {
        case Command::SetKey:
        {
            const int f = std::clamp (arg - 8, -7, 7);
            return setKeyAt (targetMeasure(), f, keyCode (((f * 7) % 12 + 12) % 12, 0));
        }
        case Command::SetMeter:
        {
            const int num = arg / 100, den = arg % 100;
            if (num < 1 || den < 1) return false;
            return setTimeSigAt (targetMeasure(), TimeSig { num, den });
        }
        case Command::MoveToStaffAbove: return moveToStaff (-1);
        case Command::MoveToStaffBelow: return moveToStaff (+1);
        case Command::GrandStaff: return setGrandStaff (! score.isGrandStaff());
        case Command::SetClef:
        {
            static const Clef clefs[] = { Clef::Treble, Clef::Bass, Clef::Alto, Clef::Tenor,
                                          Clef::Treble8vb, Clef::Treble8va, Clef::Bass8vb, Clef::Bass8va };
            return setClefAtCursor (clefs[std::clamp (arg, 1, 8) - 1]);
        }
        case Command::OctaveLine: return setOctaveLine (arg);
        default: return false;
    }
}

// undo and redo
bool Editor::performHistory (Command cmd, int)
{
    switch (cmd)
    {
        case Command::Undo:
            if (undoStack.empty()) return false;
            redoStack.push_back (score);
            score = undoStack.back();
            undoStack.pop_back();
            last.valid = false;
            changed();
            return true;
        case Command::Redo:
            if (redoStack.empty()) return false;
            undoStack.push_back (score);
            score = redoStack.back();
            redoStack.pop_back();
            last.valid = false;
            changed();
            return true;
        default: return false;
    }
}


// ---------------------------------------------------------------- selection, copy and paste

void Editor::extendSelection (int delta)
{
    // With a grid, the moving edge steps grid line by grid line (the measure grid: measure by measure), the way a
    // drag snaps; the free grid steps note by note.
    if (cursorGrid != 0)
    {
        auto snapDown = [&] (Tick t) {
            const int m = score.measureAtTick (t);
            const Tick st = score.measureStart (m), g = std::max<Tick> (1, cursorStep (m));
            return st + std::min (score.measureCapacity (m), ((t - st) / g) * g);
        };
        Tick edge;
        if (! sel.active || selAnchor < 0)
        {
            selAnchor = snapDown (cursorTick());
            edge = selAnchor;
        }
        else
            edge = sel.start == selAnchor ? sel.end : sel.start;
        if (delta > 0)
        {
            int m = score.measureAtTick (edge);
            if (edge >= score.measureStart (m) + score.measureCapacity (m)) ++m; // at the very end: into a new measure
            ensureMeasure (m);
            const Tick st = score.measureStart (m), g = std::max<Tick> (1, cursorStep (m));
            edge = std::min (st + score.measureCapacity (m), st + ((std::max<Tick> (0, edge - st)) / g + 1) * g);
        }
        else if (edge > 0)
        {
            const int m = score.measureAtTick (edge - 1);
            const Tick st = score.measureStart (m), g = std::max<Tick> (1, cursorStep (m));
            edge = st + ((edge - 1 - st) / g) * g;
        }
        // the insertion bar follows the moving edge (to the note at or after it)
        cur.measure = std::min (score.measureAtTick (edge), score.numMeasures() - 1);
        const Tick inMeasure = edge - score.measureStart (cur.measure);
        cur.entry = 0;
        while (cur.entry < (int) entries().size() && score.onsetOf (cur.staff, cur.measure, cur.layer, cur.entry) < inMeasure) ++cur.entry;
        cur.gap = 0;
        sel.active = edge != selAnchor;
        sel.staffFrom = sel.staffTo = cur.staff;
        sel.start = std::min (edge, selAnchor);
        sel.end = std::max (edge, selAnchor);
        changed();
        return;
    }
    if (selAnchor < 0 || ! sel.active) selAnchor = cursorTick();
    if (delta > 0)
    {
        if (cur.entry < (int) entries().size()) cur.entry++;
        else
        {
            ensureMeasure (cur.measure + 1);
            cur.measure++;
            cur.entry = 0;
            if (! entries().empty()) cur.entry = 1;
        }
    }
    else
    {
        if (cur.entry > 0) cur.entry--;
        else if (cur.measure > 0)
        {
            cur.measure--;
            cur.entry = std::max (0, (int) entries().size() - 1);
        }
    }
    navigated();
    const Tick t = cursorTick();
    sel.active = t != selAnchor;
    sel.staffFrom = sel.staffTo = cur.staff;
    sel.start = std::min (t, selAnchor);
    sel.end = std::max (t, selAnchor);
    changed();
}

std::vector<Entry> Editor::extractRange (int st, int l, Tick from, Tick to) const
{
    // a layer's music from `from` to `to` as one run (rests fill any gaps before entries)
    std::vector<Entry> out;
    Tick pos = from;
    for (int m = score.measureAtTick (from); m < score.numMeasures() && score.measureStart (m) < to; ++m)
    {
        Tick t = score.measureStart (m);
        for (const auto& e : score.staves[(size_t) st].measures[(size_t) m].layers[(size_t) l])
        {
            if (t >= from && t < to)
            {
                if (t > pos)
                    for (auto [v, d] : decomposeTicks (t - pos))
                    {
                        Entry r;
                        r.value = v;
                        r.dots = d;
                        r.rest = true;
                        out.push_back (r);
                    }
                out.push_back (e);
                pos = std::max (pos, t + e.duration());
            }
            t += e.duration();
        }
    }
    return out;
}

void Editor::copySelection()
{
    if (! sel.active) return;
    Clipboard cb;
    cb.length = sel.end - sel.start;
    for (int st = sel.staffFrom; st <= sel.staffTo && st < (int) score.staves.size(); ++st)
    {
        std::array<std::vector<Entry>, kLayers> layers;
        for (int l = 0; l < kLayers; ++l)
        {
            layers[(size_t) l] = extractRange (st, l, sel.start, sel.end);
            // a layer with only filler rests copies as nothing
            bool any = false;
            for (const auto& e : layers[(size_t) l]) any = any || ! e.rest;
            if (l > 0 && ! any) layers[(size_t) l].clear();
        }
        cb.staves.push_back (std::move (layers));
    }
    clipboard() = std::move (cb);
}

std::vector<int> Editor::stemUnit (int st, int m, int l, int i) const
{
    // the stems that turn together: the entry's beamed group, or just the entry
    for (const auto& g : beamGroups (score, st, m, l))
        if (std::find (g.begin(), g.end(), i) != g.end()) return g;
    return { i };
}

bool Editor::stemShowsUp (int st, int m, int l, const std::vector<int>& unit) const
{
    const auto& es = score.staves[(size_t) st].measures[(size_t) m].layers[(size_t) l];
    const auto clef = score.clefAtEntry (st, m, unit.front(), l);
    const int rule = layerStemRule (score.staves[(size_t) st].measures[(size_t) m], l);
    return unit.size() > 1 ? groupStemUp (es, unit, clef, rule) : autoStemUp (es[(size_t) unit.front()], clef, rule);
}

bool Editor::setAccidental (int alter)
{
    struct Hit { Note* n; int keyAlter; };
    std::vector<Hit> hits;
    std::optional<Ref> single;
    if (sel.active)
        forSelected ([&] (Entry& e, int, int m, int, int) {
            if (e.rest) return;
            for (auto& n : e.notes) hits.push_back ({ &n, keyAlterForStep (score.keyAt (m), n.pitch.step()) });
        });
    else
    {
        Ref r;
        if (! targetRef (r)) return false;
        Note* n = targetNote (entriesAt (r)[(size_t) r.entry]);
        if (! n) return false;
        hits.push_back ({ n, keyAlterForStep (score.keyAt (r.measure), n->pitch.step()) });
        single = r;
    }
    if (hits.empty()) { message = "No notes in the selection"; if (onChange) onChange(); return false; }
    const bool all = std::all_of (hits.begin(), hits.end(), [&] (const Hit& h) { return h.n->pitch.alter == alter; });
    checkpoint();
    for (auto& h : hits) h.n->pitch.alter = all ? h.keyAlter : alter;
    if (single) audition (*single);
    changed();
    return true;
}

bool Editor::flipStems()
{
    // every unit (beamed group or single note) to turn, with the way it shows now
    struct Unit { int st, m, l; std::vector<int> idx; bool up; };
    std::vector<Unit> units;
    auto add = [&] (int st, int m, int l, int i) {
        auto u = stemUnit (st, m, l, i);
        for (const auto& k : units)
            if (k.st == st && k.m == m && k.l == l && k.idx == u) return;
        units.push_back ({ st, m, l, u, stemShowsUp (st, m, l, u) });
    };
    if (sel.active)
        forSelected ([&] (Entry& e, int st, int m, int l, int i) { if (! e.rest) add (st, m, l, i); });
    else
    {
        Ref r;
        if (! targetRef (r)) return false;
        if (entriesAt (r)[(size_t) r.entry].rest) return false;
        add (r.staff, r.measure, r.layer, r.entry);
    }
    if (units.empty()) { message = "No notes to flip"; if (onChange) onChange(); return false; }
    checkpoint();
    for (const auto& u : units)
        for (int i : u.idx)
            score.staves[(size_t) u.st].measures[(size_t) u.m].layers[(size_t) u.l][(size_t) i].stem = u.up ? StemDir::Down : StemDir::Up;
    message = "Stems flipped";
    changed();
    return true;
}

bool Editor::moveLayers (const std::array<int, kLayers>& to, bool copy)
{
    if (! sel.active) return false;
    std::array<bool, kLayers> taken {};
    bool any = false;
    for (int l = 0; l < kLayers; ++l)
    {
        const int d = to[(size_t) l];
        if (d < 0 || d >= kLayers) continue;
        if (taken[(size_t) d]) { message = "Each layer can be the destination only once"; if (onChange) onChange(); return false; }
        taken[(size_t) d] = true;
        any = any || d != l;
    }
    if (! any) return false;
    checkpoint();
    const Tick from = sel.start, until = sel.end;
    for (int st = sel.staffFrom; st <= sel.staffTo && st < (int) score.staves.size(); ++st)
    {
        // measures with no notes at all are left exactly as they were (no rests appear in them)
        const auto before = score.staves[(size_t) st].measures;
        // read every source first, so nothing is overwritten before it has moved
        std::array<std::vector<Entry>, kLayers> src;
        for (int l = 0; l < kLayers; ++l) src[(size_t) l] = extractRange (st, l, from, until);
        std::array<std::optional<std::vector<Entry>>, kLayers> write;
        for (int l = 0; l < kLayers; ++l)
        {
            const int d = to[(size_t) l];
            if (d < 0 || d == l) continue;
            if (! copy && ! write[(size_t) l]) write[(size_t) l] = std::vector<Entry> {}; // left behind: emptied
        }
        for (int l = 0; l < kLayers; ++l)
        {
            const int d = to[(size_t) l];
            if (d < 0 || d == l) continue;
            auto music = src[(size_t) l];
            for (auto& e : music) e.stem = StemDir::Auto; // stems follow the new layer
            write[(size_t) d] = std::move (music);
        }
        for (int l = 0; l < kLayers; ++l)
        {
            if (! write[(size_t) l]) continue;
            auto add = std::move (*write[(size_t) l]);
            const Tick removedEnd = removeRange (st, l, from, until);
            Tick len = 0;
            for (const auto& e : add) len += e.duration();
            for (auto [v, d] : decomposeTicks (std::max<Tick> (0, std::max (until, removedEnd) - (from + len))))
            {
                Entry r;
                r.value = v;
                r.dots = d;
                r.rest = true;
                add.push_back (r);
            }
            insertAt (st, l, from, std::move (add));
        }
        // layers 2-4 that hold only rests in a measure are empty there
        for (int m = score.measureAtTick (from); m < score.numMeasures() && score.measureStart (m) < until; ++m)
            for (int l = 1; l < kLayers; ++l)
            {
                auto& es = score.staves[(size_t) st].measures[(size_t) m].layers[(size_t) l];
                if (std::all_of (es.begin(), es.end(), [] (const Entry& e) { return e.rest; })) es.clear();
            }
        for (int m = score.measureAtTick (from); m < score.numMeasures() && score.measureStart (m) < until && m < (int) before.size(); ++m)
        {
            bool notes = false;
            for (const auto& lay : before[(size_t) m].layers)
                for (const auto& e : lay) notes = notes || ! e.rest;
            if (! notes) score.staves[(size_t) st].measures[(size_t) m].layers = before[(size_t) m].layers;
        }
    }
    last.valid = false;
    clampCursor();
    message = copy ? "Layers copied" : "Layers moved";
    changed();
    return true;
}

bool Editor::clearSelectionMusic()
{
    if (! sel.active) return false;
    checkpoint();
    for (int st = sel.staffFrom; st <= sel.staffTo && st < (int) score.staves.size(); ++st)
        for (int l = 0; l < kLayers; ++l)
            for (int m = score.measureAtTick (sel.start); m < score.numMeasures() && score.measureStart (m) < sel.end; ++m)
            {
                auto& es = score.staves[st].measures[m].layers[l];
                Tick t = score.measureStart (m);
                std::vector<Entry> kept;
                for (auto e : es)
                {
                    if (t >= sel.start && t < sel.end && e.grace) continue; // grace notes go
                    if (t >= sel.start && t < sel.end)
                    {
                        // keep the rhythm: the music becomes rests
                        Entry r;
                        r.value = e.value;
                        r.dots = e.dots;
                        r.tuplet = e.tuplet;
                        r.tupletStart = e.tupletStart;
                        r.rest = true;
                        e = r;
                    }
                    t += e.duration();
                    kept.push_back (e);
                }
                es = std::move (kept);
                if (l > 0 && std::all_of (es.begin(), es.end(), [] (const Entry& e) { return e.rest; })) es.clear();
            }
    last.valid = false;
    clampCursor();
    changed();
    return true;
}

Tick Editor::removeRange (int staff, int layer, Tick from, Tick to)
{
    Tick removedEnd = from;
    for (int m = score.measureAtTick (from); m < score.numMeasures() && score.measureStart (m) < to; ++m)
    {
        auto& es = score.staves[staff].measures[m].layers[layer];
        Tick t = score.measureStart (m);
        std::vector<Entry> keep;
        for (const auto& e : es)
        {
            if (t >= from && t < to) removedEnd = std::max (removedEnd, t + e.duration());
            else keep.push_back (e);
            t += e.duration();
        }
        es = std::move (keep);
    }
    return removedEnd;
}

void Editor::insertAt (int staff, int layer, Tick at, std::vector<Entry> add)
{
    ensureMeasure (score.measureAtTick (at));
    const int m = score.measureAtTick (at);
    const Tick off = at - score.measureStart (m);
    auto& es = score.staves[staff].measures[m].layers[layer];
    Tick pos = 0;
    size_t idx = 0;
    while (idx < es.size() && pos < off) pos += es[idx++].duration();
    std::vector<Entry> pad;
    if (pos < off)
        for (auto [v, d] : decomposeTicks (off - pos))
        {
            Entry r;
            r.value = v;
            r.dots = d;
            r.rest = true;
            pad.push_back (r);
        }
    add.insert (add.begin(), pad.begin(), pad.end());
    es.insert (es.begin() + (long) idx, add.begin(), add.end());
    fitMeasure (staff, m, layer);
}

bool Editor::pasteAtCursor()
{
    auto& cb = clipboard();
    if (cb.empty()) return false;
    checkpoint();
    const Tick at = cursorTick();
    const Tick to = at + cb.length;
    while (score.measureStart (score.numMeasures()) < to) score.appendMeasure();
    for (size_t k = 0; k < cb.staves.size(); ++k)
    {
        const int st = cur.staff + (int) k;
        if (st >= (int) score.staves.size()) break;
        for (int l = 0; l < kLayers; ++l)
        {
            const bool hasMusic = ! cb.staves[k][(size_t) l].empty();
            if (! hasMusic && l > 0) continue;
            const Tick removedEnd = removeRange (st, l, at, to);
            std::vector<Entry> add = cb.staves[k][(size_t) l];
            // fill out to the copied length, and to anything longer we replaced
            Tick len = 0;
            for (const auto& e : add) len += e.duration();
            const Tick fillTo = std::max (to, removedEnd);
            if (l == 0 || hasMusic)
                for (auto [v, d] : decomposeTicks (std::max<Tick> (0, fillTo - (at + len))))
                {
                    Entry r;
                    r.value = v;
                    r.dots = d;
                    r.rest = true;
                    add.push_back (r);
                }
            insertAt (st, l, at, std::move (add));
        }
    }
    // the cursor goes to the end of the pasted music
    const int m = score.measureAtTick (std::min (to, score.measureStart (score.numMeasures()) - 1));
    cur.measure = m;
    cur.entry = 0;
    const auto& es = entries();
    Tick pos = score.measureStart (m);
    while (cur.entry < (int) es.size() && pos < to) pos += es[(size_t) cur.entry++].duration();
    sel = { true, cur.staff, std::min ((int) score.staves.size() - 1, cur.staff + (int) cb.staves.size() - 1), at, to };
    last.valid = false;
    message = "Pasted";
    changed();
    return true;
}

bool Editor::setDynamic (int d)
{
    const auto dyn = (Dynamic) std::clamp (d, 0, (int) Dynamic::Count - 1);
    if (sel.active)
    {
        // on the first note of each selected staff
        checkpoint();
        for (int st = sel.staffFrom; st <= sel.staffTo; ++st)
        {
            const int m = score.measureAtTick (sel.start);
            auto& es = score.staves[st].measures[m].layers[0];
            Tick t = score.measureStart (m);
            for (auto& e : es)
            {
                if (t >= sel.start && ! e.rest) { e.dynamic = dyn; resetVelocitiesFrom (st, t); break; }
                t += e.duration();
            }
        }
        changed();
        return true;
    }
    Ref r;
    if (! targetRef (r)) return false;
    checkpoint();
    auto& e = entriesAt (r)[r.entry];
    if (e.rest)
    {
        undoStack.pop_back();
        message = "A dynamic goes on a note, not a rest";
        if (onChange) onChange();
        return false;
    }
    if (e.dynamic && *e.dynamic == dyn) e.dynamic.reset();
    else e.dynamic = dyn;
    resetVelocitiesFrom (r.staff, score.measureStart (r.measure) + score.onsetOf (r.staff, r.measure, r.layer, r.entry));
    message = std::string ("Dynamic ") + dynamicName (dyn);
    changed();
    return true;
}

} // namespace staffpaper


namespace staffpaper
{

void Editor::resetVelocitiesFrom (int staff, Tick from)
{
    // A new dynamic sets the starting velocity of the notes it governs: hand-set
    // velocities up to the next dynamic go back to following it (they can be
    // changed again afterwards in the velocity lane).
    Tick until = std::numeric_limits<Tick>::max();
    const auto& st = score.staves[(size_t) staff];
    for (int m = 0; m < score.numMeasures(); ++m)
        for (int l = 0; l < kLayers; ++l)
        {
            Tick t = score.measureStart (m);
            for (const auto& e : st.measures[(size_t) m].layers[(size_t) l])
            {
                if (e.dynamic && t > from) until = std::min (until, t);
                t += e.duration();
            }
        }
    auto& stw = score.staves[(size_t) staff];
    for (int m = 0; m < score.numMeasures(); ++m)
        for (int l = 0; l < kLayers; ++l)
        {
            Tick t = score.measureStart (m);
            for (auto& e : stw.measures[(size_t) m].layers[(size_t) l])
            {
                if (t >= from && t < until) e.velocity = 0;
                t += e.duration();
            }
        }
}

void Editor::makeRest (Entry& e)
{
    e.rest = true;
    e.notes.clear();
    e.staccato = e.tenuto = e.accent = false;
    e.slurStart = e.slurEnd = false;
    e.stem = StemDir::Auto;
    e.velocity = 0;
}

void Editor::placeNotes (int staff, int preferredLayer, Tick at, const Entry& rhythm, const std::vector<Note>& notes)
{
    if (notes.empty()) return;
    const int m = score.measureAtTick (at);
    const Tick ms = score.measureStart (m);
    const Tick d = rhythm.duration();
    const Tick cap = score.measureCapacity (m);
    auto restsFor = [] (Tick len) {
        std::vector<Entry> out;
        for (auto [v, dots] : decomposeTicks (std::max<Tick> (0, len)))
        {
            Entry r;
            r.value = v;
            r.dots = dots;
            r.rest = true;
            out.push_back (r);
        }
        return out;
    };
    Entry add = rhythm;
    add.rest = false;
    add.grace = false;
    add.notes = notes;
    add.clefBefore.reset();
    add.dynamic.reset();
    add.velocity = 0;
    add.sortNotes();

    // try the preferred layer, then the others
    std::vector<int> order { preferredLayer };
    for (int l = 0; l < kLayers; ++l)
        if (l != preferredLayer) order.push_back (l);

    for (int l : order)
    {
        auto& es = score.staves[staff].measures[m].layers[l];
        if (es.empty())
        {
            std::vector<Entry> v = restsFor (at - ms);
            const bool lone = ! add.tuplet.active();
            Entry e = add;
            if (! lone) { e.tuplet = {}; e.tupletStart = false; }
            if (! lone && l > 0) continue; // a lone tuplet note can't stand alone; try elsewhere
            v.push_back (lone ? add : e);
            if (l == 0)
            {
                auto tail = restsFor (cap - (at - ms) - v.back().duration());
                v.insert (v.end(), tail.begin(), tail.end());
            }
            es = std::move (v);
            return;
        }
        // exact rhythm match: join the chord
        Tick t = ms;
        int first = -1, last = -1;
        bool fits = true, chord = false;
        for (int i = 0; i < (int) es.size(); ++i)
        {
            auto& e = es[(size_t) i];
            const Tick ed = e.duration();
            if (e.grace) continue;
            if (t == at && ed == d)
            {
                if (e.rest)
                {
                    e.rest = false;
                    e.notes.clear();
                }
                for (const auto& n : notes)
                    if (e.findNote (n.pitch.dia) < 0) e.notes.push_back (n);
                e.sortNotes();
                chord = true;
                break;
            }
            if (t < at + d && t + ed > at) // overlaps the new note
            {
                if (! e.rest || e.tuplet.active()) fits = false;
                if (first < 0) first = i;
                last = i;
            }
            t += ed;
        }
        if (chord) return;
        if (! fits) continue;
        if (first < 0)
        {
            // the layer ends before the note: pad with rests
            Tick len = 0;
            for (const auto& e : es) len += e.duration();
            if (len > at - ms) continue;
            auto v = restsFor (at - ms - len);
            es.insert (es.end(), v.begin(), v.end());
            es.push_back (add);
            return;
        }
        Tick firstStart = ms, lastEnd = ms;
        {
            Tick tt = ms;
            for (int i = 0; i < (int) es.size(); ++i)
            {
                if (i == first) firstStart = tt;
                tt += es[(size_t) i].duration();
                if (i == last) lastEnd = tt;
            }
        }
        if (add.tuplet.active()) continue; // a tuplet note needs its matching rhythm
        std::vector<Entry> v = restsFor (at - firstStart);
        v.push_back (add);
        auto tail = restsFor (lastEnd - (at + d));
        v.insert (v.end(), tail.begin(), tail.end());
        es.erase (es.begin() + first, es.begin() + last + 1);
        es.insert (es.begin() + first, v.begin(), v.end());
        return;
    }
    // no room anywhere: overwrite in the preferred layer
    const Tick removedEnd = removeRange (staff, preferredLayer, at, at + d);
    std::vector<Entry> v { add };
    auto tail = restsFor (removedEnd - (at + d));
    v.insert (v.end(), tail.begin(), tail.end());
    insertAt (staff, preferredLayer, at, std::move (v));
}

std::vector<Editor::Lifted> Editor::liftNotes()
{
    std::vector<Lifted> out;
    auto lift = [&] (int st, int m, int l, Tick at, Entry& e, std::vector<Note> notes, bool whole) {
        Lifted x;
        x.staff = st;
        x.layer = l;
        x.measure = m;
        x.offset = at - score.measureStart (m);
        x.rhythm = e;
        x.notes = std::move (notes);
        out.push_back (std::move (x));
        if (whole)
        {
            const auto dyn = e.dynamic;
            makeRest (e);
            e.dynamic = dyn;
        }
    };
    if (sel.active)
    {
        bool any = false;
        forSelected ([&] (Entry& e, int, int, int, int) { any = any || (! e.rest && ! e.grace); });
        if (! any) return out;
        checkpoint();
        for (int st = sel.staffFrom; st <= sel.staffTo && st < (int) score.staves.size(); ++st)
            for (int m = score.measureAtTick (sel.start); m < score.numMeasures() && score.measureStart (m) < sel.end; ++m)
                for (int l = 0; l < kLayers; ++l)
                {
                    Tick t = score.measureStart (m);
                    for (auto& e : score.staves[(size_t) st].measures[(size_t) m].layers[(size_t) l])
                    {
                        if (! e.grace && ! e.rest && t >= sel.start && t < sel.end) lift (st, m, l, t, e, e.notes, true);
                        t += e.duration();
                    }
                }
    }
    else
    {
        Ref r;
        if (! targetRef (r)) return out;
        auto& e = entriesAt (r)[(size_t) r.entry];
        if (e.rest || e.grace) return out;
        checkpoint();
        const Tick at = score.measureStart (r.measure) + score.onsetOf (r.staff, r.measure, r.layer, r.entry);
        const int k = e.notes.size() > 1 ? e.findNote (cur.dia) : -1;
        if (k >= 0 && r.staff == cur.staff)
        {
            const Entry rhythm = e;
            lift (r.staff, r.measure, r.layer, at, e, { e.notes[(size_t) k] }, false);
            out.back().rhythm = rhythm;
            e.notes.erase (e.notes.begin() + k);
        }
        else
            lift (r.staff, r.measure, r.layer, at, e, e.notes, true);
    }
    for (const auto& x : out)
    {
        auto& es = score.staves[(size_t) x.staff].measures[(size_t) x.measure].layers[(size_t) x.layer];
        if (x.layer > 0 && std::all_of (es.begin(), es.end(), [] (const Entry& e) { return e.rest; })) es.clear();
    }
    last.valid = false;
    return out;
}

void Editor::dropNotes (int staff, const std::vector<Lifted>& music)
{
    if (staff < 0 || staff >= (int) score.staves.size()) return;
    for (const auto& x : music)
    {
        while (score.numMeasures() <= x.measure) score.appendMeasure();
        placeNotes (staff, x.layer, score.measureStart (x.measure) + x.offset, x.rhythm, x.notes);
    }
    last.valid = false;
    changed();
}

bool Editor::moveToStaff (int dir)
{
    const int nStaves = (int) score.staves.size();
    Ref r;
    const bool edge = sel.active ? (sel.staffFrom + dir < 0 || sel.staffTo + dir >= nStaves)
                                 : (targetRef (r) && (r.staff + dir < 0 || r.staff + dir >= nStaves));
    if (edge)
    {
        message = nStaves < 2 ? "Only one staff: turn on the grand staff first" : "There is no staff there";
        if (onChange) onChange();
        return false;
    }
    const auto moved = liftNotes();
    if (moved.empty()) return false;
    if (sel.active) { sel.staffFrom += dir; sel.staffTo += dir; }
    for (const auto& x : moved)
        placeNotes (x.staff + dir, x.layer, score.measureStart (x.measure) + x.offset, x.rhythm, x.notes);
    last.valid = false;
    message = dir < 0 ? "Moved to the staff above" : "Moved to the staff below";
    changed();
    return true;
}

bool Editor::setGrandStaff (bool on)
{
    if (on == score.isGrandStaff()) return false;
    checkpoint();
    constexpr int middleC = 28; // C4: it and everything above stay on the top staff
    if (on && restoreLowerStaff())
    {
        message = "Grand staff: each staff as it was";
    }
    else if (on)
    {
        score.setGrandStaff (true);
        if (score.staves[0].clef == Clef::Bass) score.staves[0].clef = Clef::Treble;
        auto& top = score.staves[0];
        auto& bottom = score.staves[1];
        for (int m = 0; m < score.numMeasures(); ++m)
        {
            auto& tm = top.measures[(size_t) m];
            auto& bm = bottom.measures[(size_t) m];
            bm.layers = tm.layers;
            bm.clefChange.reset();
            for (int l = 0; l < kLayers; ++l)
            {
                auto split = [&] (std::vector<Entry>& es, bool keepHigh) {
                    std::vector<Entry> out;
                    for (auto e : es)
                    {
                        if (! keepHigh) e.clefBefore.reset();
                        if (! e.rest)
                        {
                            std::vector<Note> kept;
                            for (const auto& n : e.notes)
                                if ((n.pitch.dia >= middleC) == keepHigh) kept.push_back (n);
                            e.notes = kept;
                            if (e.notes.empty())
                            {
                                if (e.grace) continue;
                                const auto dyn = e.dynamic;
                                makeRest (e);
                                e.dynamic = dyn;
                            }
                        }
                        out.push_back (e);
                    }
                    if (l > 0 && std::all_of (out.begin(), out.end(), [] (const Entry& e) { return e.rest; })) out.clear();
                    es = std::move (out);
                };
                split (tm.layers[(size_t) l], true);
                split (bm.layers[(size_t) l], false);
            }
        }
        if (cur.staff == 0 && cur.dia < middleC)
        {
            cur.staff = 1;
            cur.dia += clefMiddleLine (Clef::Bass) - clefMiddleLine (score.clefAtEntry (0, cur.measure, cur.entry, cur.layer));
            cur.dia = std::clamp (cur.dia, 0, 80);
        }
        message = "Grand staff: split at middle C";
    }
    else
    {
        // the lower staff's layers go into free layers of the top staff (so its notes don't merge into
        // the top staff's chords); only when no layer is free are they written into the top staff's layers
        auto& memo = score.lowerMemo;
        memo = {};
        const auto& low = score.staves[1];
        memo.valid = true;
        memo.clef = low.clef;
        memo.midiChannel = low.midiChannel;
        for (const auto& sm : low.measures) memo.clefChanges.push_back (sm.clefChange);
        auto layerUsed = [this] (int st, int l) {
            for (const auto& sm : score.staves[(size_t) st].measures)
                for (const auto& e : sm.layers[(size_t) l])
                    if (! e.rest) return true;
            return false;
        };
        std::array<bool, kLayers> taken {};
        for (int l = 0; l < kLayers; ++l) taken[(size_t) l] = layerUsed (0, l);
        for (int l = 0; l < kLayers; ++l)
        {
            if (! layerUsed (1, l)) continue;
            int t = -1;
            for (int k = 0; k < kLayers && t < 0; ++k)
                if (! taken[(size_t) k]) t = k;
            auto& keep = memo.clefBefore[(size_t) l];
            if (t >= 0)
            {
                taken[(size_t) t] = true;
                memo.fromLower[(size_t) t] = l;
                for (int m = 0; m < score.numMeasures(); ++m)
                {
                    auto es = score.staves[1].measures[(size_t) m].layers[(size_t) l];
                    keep.emplace_back();
                    for (auto& e : es) { keep.back().push_back (e.clefBefore); e.clefBefore.reset(); }
                    score.staves[0].measures[(size_t) m].layers[(size_t) t] = std::move (es);
                }
                continue;
            }
            Tick t0 = 0;
            for (int m = 0; m < score.numMeasures(); ++m)
            {
                t0 = score.measureStart (m);
                for (const auto& e : score.staves[1].measures[(size_t) m].layers[(size_t) l])
                {
                    if (! e.rest && ! e.grace) placeNotes (0, l, t0, e, e.notes);
                    t0 += e.duration();
                }
            }
        }
        score.setGrandStaff (false);
        cur.staff = 0;
        message = "Single staff";
    }
    sel.active = false;
    last.valid = false;
    changed();
    return true;
}

// Turning the grand staff on again: the layers that came from the lower staff go back down with
// its clefs. False when there is nothing to put back (then the music is split at middle C).
bool Editor::restoreLowerStaff()
{
    auto memo = score.lowerMemo;
    if (! memo.valid || std::all_of (memo.fromLower.begin(), memo.fromLower.end(), [] (int l) { return l < 0; })) return false;
    score.lowerMemo = {};
    score.setGrandStaff (true);
    auto& low = score.staves[1];
    low.clef = memo.clef;
    low.midiChannel = memo.midiChannel;
    for (int m = 0; m < score.numMeasures() && m < (int) memo.clefChanges.size(); ++m)
        low.measures[(size_t) m].clefChange = memo.clefChanges[(size_t) m];
    for (int t = 0; t < kLayers; ++t)
    {
        const int l = memo.fromLower[(size_t) t];
        if (l < 0) continue;
        const auto& keep = memo.clefBefore[(size_t) l];
        for (int m = 0; m < score.numMeasures(); ++m)
        {
            auto& from = score.staves[0].measures[(size_t) m].layers[(size_t) t];
            auto& to = low.measures[(size_t) m].layers[(size_t) l];
            to = std::move (from);
            from.clear();
            if (m < (int) keep.size())
                for (int i = 0; i < (int) to.size() && i < (int) keep[(size_t) m].size(); ++i)
                    if (keep[(size_t) m][(size_t) i]) to[(size_t) i].clefBefore = keep[(size_t) m][(size_t) i];
        }
    }
    // a staff whose first layer went down keeps a layer of rests
    for (int m = 0; m < score.numMeasures(); ++m)
        for (int st = 0; st < 2; ++st)
        {
            auto& sm = score.staves[(size_t) st].measures[(size_t) m];
            if (sm.layers[0].empty())
                for (int l = 1; l < kLayers; ++l)
                    if (! sm.layers[(size_t) l].empty()) { sm.layers[0] = sm.layers[(size_t) l]; for (auto& e : sm.layers[0]) { makeRest (e); e.dynamic.reset(); e.clefBefore.reset(); } break; }
        }
    return true;
}

bool Editor::setClefAtCursor (Clef c)
{
    if (sel.active)
    {
        // each selected staff gets the clef where the selection starts
        const int m = targetMeasure();
        const Tick from = std::max (sel.start, score.measureStart (m));
        bool done = false;
        for (int st = sel.staffFrom; st <= sel.staffTo && st < (int) score.staves.size(); ++st)
        {
            const auto& es = score.staves[(size_t) st].measures[(size_t) m].layers[(size_t) cur.layer];
            int i = -1;
            Tick t = score.measureStart (m);
            for (int k = 0; k < (int) es.size(); ++k)
            {
                if (t >= from) { i = k; break; }
                t += es[(size_t) k].duration();
            }
            if (i < 0 && from > score.measureStart (m)) continue; // past the music: nothing to put it before
            done = setClefAt (st, cur.layer, m, i <= 0 ? -1 : i, c) || done;
        }
        return done;
    }
    const auto& es = score.staves[(size_t) cur.staff].measures[(size_t) cur.measure].layers[(size_t) cur.layer];
    if (cur.entry == 0 || es.empty()) return setClefAt (cur.staff, cur.layer, cur.measure, -1, c);
    if (cur.entry < (int) es.size()) return setClefAt (cur.staff, cur.layer, cur.measure, cur.entry, c);
    ensureMeasure (cur.measure + 1);
    return setClefAt (cur.staff, cur.layer, cur.measure + 1, -1, c);
}

bool Editor::setClefAt (int staff, int layer, int m, int i, Clef c)
{
    if (staff < 0 || staff >= (int) score.staves.size() || m < 0 || m >= score.numMeasures()) return false;
    layer = std::clamp (layer, 0, kLayers - 1);
    auto& sm = score.staves[(size_t) staff].measures[(size_t) m];
    auto& es = sm.layers[(size_t) layer];
    if (i >= (int) es.size()) return false;
    checkpoint();
    if (i <= 0)
    {
        if (m == 0)
        {
            score.staves[(size_t) staff].clef = c;
            sm.clefChange.reset();
        }
        else
            sm.clefChange = c;
        if (! es.empty()) es[0].clefBefore.reset();
    }
    else
        es[(size_t) i].clefBefore = c;
    const bool grand = score.staves.size() >= 2;
    message = std::string ("Clef: ") + clefName (c) + (grand ? (staff == 0 ? " (upper staff)" : " (lower staff)") : "");
    changed();
    return true;
}

} // namespace staffpaper

namespace staffpaper
{

// ---------------------------------------------------------------- octave lines

namespace
{
struct FlatRef { int m, i; };
// The note entries of a staff's layer in written order.
std::vector<FlatRef> flatNotes (const Score& s, int staff, int layer)
{
    std::vector<FlatRef> out;
    for (int m = 0; m < s.numMeasures(); ++m)
    {
        const auto& es = s.staves[(size_t) staff].measures[(size_t) m].layers[(size_t) layer];
        for (int i = 0; i < (int) es.size(); ++i)
            if (! es[(size_t) i].rest && ! es[(size_t) i].notes.empty()) out.push_back ({ m, i });
    }
    return out;
}

bool refLess (int m0, int i0, int m1, int i1) { return m0 < m1 || (m0 == m1 && i0 < i1); }

// The octave shift that keeps a note within kAutoOctaveLedgers ledger lines, if any.
int autoShiftFor (const Score& s, int staff, int m, int layer, int i, const Entry& e)
{
    const Clef c = s.clefAtEntry (staff, m, i, layer);
    if (c == Clef::Percussion) return 0;
    const int hi = staffPosition (e.notes.back().pitch.dia, c);
    const int lo = staffPosition (e.notes.front().pitch.dia, c);
    const int limit = 4 + 2 * kAutoOctaveLedgers; // the last ledger line we allow
    int shift = 0;
    if (hi > limit + 1) shift = hi - 7 > limit + 1 ? 2 : 1;
    if (lo < -limit - 1) shift = shift != 0 ? 0 : (lo + 7 < -limit - 1 ? -2 : -1); // a chord that is both: leave it
    return shift;
}
} // namespace

std::vector<OctaveSpan> octaveSpans (const Score& s, int staff, int layer)
{
    std::vector<OctaveSpan> spans;
    const auto notes = flatNotes (s, staff, layer);
    auto at = [&] (const FlatRef& r) -> const Entry& { return s.staves[(size_t) staff].measures[(size_t) r.m].layers[(size_t) layer][(size_t) r.i]; };

    // lines placed by hand
    std::vector<bool> manual (notes.size(), false);
    for (size_t k = 0; k < notes.size(); ++k)
    {
        const auto& e = at (notes[k]);
        if (e.octaveStart == 0) continue;
        size_t end = k;
        while (end + 1 < notes.size() && ! at (notes[end]).octaveEnd && at (notes[end + 1]).octaveStart == 0) ++end;
        spans.push_back ({ e.octaveStart, notes[k].m, notes[k].i, notes[end].m, notes[end].i, true });
        for (size_t j = k; j <= end; ++j) manual[j] = true;
        k = end;
    }
    // automatic ones: runs of notes far off the staff (unless a line was deleted there)
    for (size_t k = 0; k < notes.size(); ++k)
    {
        if (manual[k] || at (notes[k]).noAutoOctave) continue;
        const int shift = autoShiftFor (s, staff, notes[k].m, layer, notes[k].i, at (notes[k]));
        if (shift == 0) continue;
        size_t end = k;
        while (end + 1 < notes.size() && ! manual[end + 1] && ! at (notes[end + 1]).noAutoOctave
               && autoShiftFor (s, staff, notes[end + 1].m, layer, notes[end + 1].i, at (notes[end + 1])) == shift)
            ++end;
        spans.push_back ({ shift, notes[k].m, notes[k].i, notes[end].m, notes[end].i, false });
        k = end;
    }
    std::sort (spans.begin(), spans.end(), [] (const OctaveSpan& a, const OctaveSpan& b) { return refLess (a.m0, a.i0, b.m0, b.i0); });
    return spans;
}

std::vector<std::vector<int>> octaveShifts (const Score& s, int staff, int layer)
{
    std::vector<std::vector<int>> out ((size_t) s.numMeasures());
    for (int m = 0; m < s.numMeasures(); ++m)
        out[(size_t) m].assign (s.staves[(size_t) staff].measures[(size_t) m].layers[(size_t) layer].size(), 0);
    for (const auto& sp : octaveSpans (s, staff, layer))
        for (int m = sp.m0; m <= sp.m1; ++m)
        {
            auto& row = out[(size_t) m];
            for (int i = (m == sp.m0 ? sp.i0 : 0); i < (int) row.size() && (m < sp.m1 || i <= sp.i1); ++i) row[(size_t) i] = sp.shift;
        }
    return out;
}

bool Editor::setOctaveLine (int kind)
{
    // kind: 0 remove (concert pitch), 1 8va, 2 8vb, 3 15ma, 4 15mb, 5 automatic
    static const int shifts[] = { 0, 1, -1, 2, -2, 0 };
    kind = std::clamp (kind, 0, 5);
    std::vector<OctaveTarget> spans;
    if (sel.active)
    {
        for (int st = sel.staffFrom; st <= sel.staffTo && st < (int) score.staves.size(); ++st)
            for (int l = 0; l < kLayers; ++l)
            {
                OctaveTarget sp { st, l, -1, -1, -1, -1 };
                for (const auto& r : flatNotes (score, st, l))
                {
                    const Tick t = score.measureStart (r.m) + score.onsetOf (st, r.m, l, r.i);
                    if (t < sel.start || t >= sel.end) continue;
                    if (sp.m0 < 0) { sp.m0 = r.m; sp.i0 = r.i; }
                    sp.m1 = r.m;
                    sp.i1 = r.i;
                }
                if (sp.m0 >= 0) spans.push_back (sp);
            }
        if (spans.empty())
        {
            message = "No notes in the selection";
            return false;
        }
        return setOctaveLineOn (spans, kind);
    }
    Ref r;
    if (! targetRef (r)) return false;
    const auto& e = entriesAt (r)[(size_t) r.entry];
    if (e.rest || e.notes.empty())
    {
        message = "An octave line goes on notes, not rests";
        return false;
    }
    // on a note under a line: that whole line
    for (const auto& os : octaveSpans (score, r.staff, r.layer))
        if (! refLess (r.measure, r.entry, os.m0, os.i0) && ! refLess (os.m1, os.i1, r.measure, r.entry))
        {
            spans.push_back ({ r.staff, r.layer, os.m0, os.i0, os.m1, os.i1 });
            if (os.manual && os.shift == shifts[kind] && kind >= 1 && kind <= 4) kind = 0; // the same button again takes it off
            return setOctaveLineOn (spans, kind);
        }
    spans.push_back ({ r.staff, r.layer, r.measure, r.entry, r.measure, r.entry });
    return setOctaveLineOn (spans, kind);
}

bool Editor::removeMark (int kind, int staff, int layer, int m0, int i0, int m1, int i1)
{
    auto valid = [&] (int m, int i) {
        return staff >= 0 && staff < (int) score.staves.size() && layer >= 0 && layer < kLayers && m >= 0 && m < score.numMeasures()
               && i >= 0 && i < (int) score.staves[(size_t) staff].measures[(size_t) m].layers[(size_t) layer].size();
    };
    if (kind == 6 || kind == 7 || kind == 8)
    {
        // a clef, time signature or key change: what came before it carries on
        if (staff < 0 || staff >= (int) score.staves.size() || m0 < 0 || m0 >= score.numMeasures()) return false;
        auto& sm = score.staves[(size_t) staff].measures[(size_t) m0];
        auto& info = score.measures[(size_t) m0];
        if (kind == 6 && i0 >= 0 && ! valid (m0, i0)) return false;
        auto* entryClef = kind == 6 && i0 >= 0 ? &sm.layers[(size_t) layer][(size_t) i0].clefBefore : nullptr;
        const bool has = kind == 6 ? (entryClef ? entryClef->has_value() : sm.clefChange.has_value())
                                   : (kind == 7 ? info.timeSig.has_value() : info.keyFifths.has_value());
        if (kind == 8 && m0 == 0)
        {
            // the opening key: with no key signature left the key is C major
            if (score.keyFifths == 0 && score.keyName <= 0) return false;
            checkpoint();
            score.keyFifths = 0;
            score.keyName = -1;
            message = "Key signature deleted: C major";
            changed();
            return true;
        }
        if (! has || (m0 == 0 && kind != 6) || (m0 == 0 && kind == 6 && i0 < 0)) return false;
        checkpoint();
        if (kind == 6) { if (entryClef) entryClef->reset(); else sm.clefChange.reset(); message = "Clef change deleted"; }
        if (kind == 7) { info.timeSig.reset(); message = "Time signature change deleted"; }
        if (kind == 8) { info.keyFifths.reset(); info.keyName = -1; message = "Key signature change deleted"; }
        changed();
        return true;
    }
    if (! valid (m0, i0)) return false;
    auto& e = score.staves[(size_t) staff].measures[(size_t) m0].layers[(size_t) layer][(size_t) i0];
    if (kind == 9 && (i1 < 0 || i1 >= (int) e.notes.size())) return false;
    checkpoint();
    switch (kind)
    {
        case 9: e.notes[(size_t) i1].tieToNext = false; message = "Tie deleted"; break;
        case 1:
            e.slurStart = false;
            if (valid (m1, i1)) score.staves[(size_t) staff].measures[(size_t) m1].layers[(size_t) layer][(size_t) i1].slurEnd = false;
            message = "Slur deleted";
            break;
        case 2:
            e.dynamic.reset();
            resetVelocitiesFrom (staff, score.measureStart (m0) + score.onsetOf (staff, m0, layer, i0));
            message = "Dynamic deleted";
            break;
        case 3: e.staccato = false; message = "Staccato deleted"; break;
        case 4: e.tenuto = false; message = "Tenuto deleted"; break;
        case 5: e.accent = false; message = "Accent deleted"; break;
        default: undoStack.pop_back(); return false;
    }
    changed();
    return true;
}

bool Editor::moveMark (int kind, int staff, int layer, int m0, int i0, int m1, int i1, int end, int toM, int toI)
{
    auto valid = [&] (int m, int i) {
        return staff >= 0 && staff < (int) score.staves.size() && layer >= 0 && layer < kLayers && m >= 0 && m < score.numMeasures()
               && i >= 0 && i < (int) score.staves[(size_t) staff].measures[(size_t) m].layers[(size_t) layer].size();
    };
    if (! valid (m0, i0) || ! valid (toM, toI)) return false;
    auto at = [&] (int m, int i) -> Entry& { return score.staves[(size_t) staff].measures[(size_t) m].layers[(size_t) layer][(size_t) i]; };
    auto& to = at (toM, toI);
    if (to.rest || to.notes.empty())
    {
        message = "Marks attach to notes";
        return false;
    }
    checkpoint();
    if (kind == 1)
    {
        if (! valid (m1, i1)) { undoStack.pop_back(); return false; }
        int am = m0, ai = i0, bm = m1, bi = i1;
        if (end == 0) { am = toM; ai = toI; } else { bm = toM; bi = toI; }
        if (refLess (bm, bi, am, ai)) { std::swap (am, bm); std::swap (ai, bi); }
        if (am == bm && ai == bi) { undoStack.pop_back(); message = "A slur needs two notes"; return false; }
        at (m0, i0).slurStart = false;
        at (m1, i1).slurEnd = false;
        at (am, ai).slurStart = true;
        at (bm, bi).slurEnd = true;
        message = "Slur moved";
    }
    else
    {
        auto& from = at (m0, i0);
        switch (kind)
        {
            case 2:
            {
                const auto d = from.dynamic;
                from.dynamic.reset();
                to.dynamic = d;
                const Tick a = score.measureStart (m0) + score.onsetOf (staff, m0, layer, i0);
                const Tick b = score.measureStart (toM) + score.onsetOf (staff, toM, layer, toI);
                resetVelocitiesFrom (staff, std::min (a, b));
                message = "Dynamic moved";
                break;
            }
            case 3: from.staccato = false; to.staccato = true; to.tenuto = false; message = "Staccato moved"; break;
            case 4: from.tenuto = false; to.tenuto = true; to.staccato = false; message = "Tenuto moved"; break;
            case 5: from.accent = false; to.accent = true; message = "Accent moved"; break;
            default: undoStack.pop_back(); return false;
        }
    }
    changed();
    return true;
}

bool Editor::removeOctaveLine (int staff, int layer, const OctaveSpan& line)
{
    if (staff < 0 || staff >= (int) score.staves.size() || layer < 0 || layer >= kLayers) return false;
    return setOctaveLineOn ({ { staff, layer, line.m0, line.i0, line.m1, line.i1 } }, 0);
}

bool Editor::reshapeOctaveLine (int staff, int layer, const OctaveSpan& line, int m0, int i0, int m1, int i1)
{
    if (staff < 0 || staff >= (int) score.staves.size() || layer < 0 || layer >= kLayers) return false;
    if (refLess (m1, i1, m0, i0)) { std::swap (m0, m1); std::swap (i0, i1); }
    static const std::map<int, int> kinds { { 1, 1 }, { -1, 2 }, { 2, 3 }, { -2, 4 } };
    const auto k = kinds.find (line.shift);
    if (k == kinds.end()) return false;
    // notes the line no longer covers are written at concert pitch (and stay so)
    if (! setOctaveLineOn ({ { staff, layer, line.m0, line.i0, line.m1, line.i1 } }, 0)) return false;
    undoStack.pop_back(); // one step for the whole change
    return setOctaveLineOn ({ { staff, layer, m0, i0, m1, i1 } }, k->second);
}

bool Editor::setOctaveLineOn (const std::vector<OctaveTarget>& spans, int kind)
{
    static const int shifts[] = { 0, 1, -1, 2, -2, 0 };
    const int shift = shifts[std::clamp (kind, 0, 5)];
    checkpoint();
    for (const auto& sp : spans)
    {
        const auto notes = flatNotes (score, sp.staff, sp.layer);
        auto ent = [&] (const FlatRef& r) -> Entry& { return score.staves[(size_t) sp.staff].measures[(size_t) r.m].layers[(size_t) sp.layer][(size_t) r.i]; };
        auto inside = [&] (const FlatRef& r, int m0, int i0, int m1, int i1) { return ! refLess (r.m, r.i, m0, i0) && ! refLess (m1, i1, r.m, r.i); };
        // hand-placed lines that overlap give way (all of them, so no half line is left)
        for (const auto& os : octaveSpans (score, sp.staff, sp.layer))
        {
            if (! os.manual || refLess (os.m1, os.i1, sp.m0, sp.i0) || refLess (sp.m1, sp.i1, os.m0, os.i0)) continue;
            for (const auto& r : notes)
                if (inside (r, os.m0, os.i0, os.m1, os.i1)) { ent (r).octaveStart = 0; ent (r).octaveEnd = false; }
        }
        bool first = true;
        FlatRef lastRef { -1, -1 };
        for (const auto& r : notes)
        {
            if (! inside (r, sp.m0, sp.i0, sp.m1, sp.i1)) continue;
            auto& e = ent (r);
            e.noAutoOctave = kind == 0; // deleted: written at concert pitch from now on
            e.octaveStart = (shift != 0 && first) ? shift : 0;
            e.octaveEnd = false;
            first = false;
            lastRef = r;
        }
        if (shift != 0 && lastRef.m >= 0) ent (lastRef).octaveEnd = true;
    }
    static const char* names[] = { "Octave line removed: concert pitch", "8va", "8vb", "15ma", "15mb", "Automatic octave lines" };
    message = names[std::clamp (kind, 0, 5)];
    changed();
    return true;
}

std::optional<TimeSig> Editor::fittingMeter() const
{
    if (! pendingOverflow.valid) return {};
    const int m = pendingOverflow.measure;
    Tick len = 0;
    for (int l = 0; l < kLayers; ++l)
        for (size_t st = 0; st < score.staves.size(); ++st)
            len = std::max (len, score.contentLength ((int) st, m, l));
    const TimeSig cur = score.timeSigAt (m);
    for (int den = cur.den; den <= 32; den *= 2)
    {
        const Tick unit = 4 * PPQ / den;
        if (len % unit == 0 && len / unit <= 32) return TimeSig { (int) (len / unit), den };
    }
    return {};
}

void Editor::resolveOverflowWithMeter (TimeSig ts)
{
    if (! pendingOverflow.valid || ts.num < 1 || ts.den < 1) return;
    chosenMeter = ts;
    resolveOverflow (Overflow::Meter);
    chosenMeter.reset();
}

void Editor::resolveOverflow (Overflow choice)
{
    if (! pendingOverflow.valid) return;
    const Ref p = pendingOverflow;
    pendingOverflow.valid = false;
    if (choice == Overflow::Ask)
    {
        perform (Command::Undo);
        message = "Cancelled";
        changed();
        return;
    }
    if (p.staff >= (int) score.staves.size() || p.measure >= score.numMeasures()) return;
    forcedOverflow = choice;
    if (choice == Overflow::Meter) pendingOverflow = p;
    afterEdit (p.staff, p.measure, p.layer);
    pendingOverflow.valid = false;
    forcedOverflow.reset();
    // a meter that is still too small, or the next measure now too full: ask again
    Ref again = chainedOverflow;
    chainedOverflow.valid = false;
    if (! again.valid && choice == Overflow::Meter && p.measure < score.numMeasures()
        && score.contentLength (p.staff, p.measure, p.layer) > score.measureCapacity (p.measure))
        again = p;
    if (again.valid && onOverflow)
    {
        pendingOverflow = again;
        changed();
        onOverflow();
        return;
    }
    changed();
}


// ---------------------------------------------------------------- deleting, transposing and changing the selection

namespace
{
struct LayerPos { int m, i; Tick t; };
std::vector<LayerPos> layerPositions (const Score& s, int staff, int layer)
{
    std::vector<LayerPos> out;
    for (int m = 0; m < s.numMeasures(); ++m)
    {
        Tick t = s.measureStart (m);
        const auto& es = s.staves[(size_t) staff].measures[(size_t) m].layers[(size_t) layer];
        for (int i = 0; i < (int) es.size(); ++i)
        {
            out.push_back ({ m, i, t });
            t += es[(size_t) i].duration();
        }
    }
    return out;
}

Entry restLike (const Entry& e)
{
    Entry r;
    r.value = e.value;
    r.dots = e.dots;
    r.tuplet = e.tuplet;
    r.tupletStart = e.tupletStart;
    r.rest = true;
    return r;
}

bool allRests (const std::vector<Entry>& es)
{
    return std::all_of (es.begin(), es.end(), [] (const Entry& e) { return e.rest; });
}
} // namespace

void Editor::forSelected (const std::function<void (Entry&, int, int, int, int)>& f)
{
    if (! sel.active) return;
    for (int st = sel.staffFrom; st <= sel.staffTo && st < (int) score.staves.size(); ++st)
        for (int l = 0; l < kLayers; ++l)
            for (int m = score.measureAtTick (sel.start); m < score.numMeasures() && score.measureStart (m) < sel.end; ++m)
            {
                auto& es = score.staves[(size_t) st].measures[(size_t) m].layers[(size_t) l];
                Tick t = score.measureStart (m);
                for (int i = 0; i < (int) es.size(); ++i)
                {
                    if (t >= sel.start && t < sel.end) f (es[(size_t) i], st, m, l, i);
                    t += es[(size_t) i].duration();
                }
            }
}

bool Editor::applyToSelection (Command cmd)
{
    if (cmd == Command::FreezeStem) { flipStems(); return true; }
    if (cmd == Command::Enharmonic)
    {
        // respell every selected note
        bool anyNote = false;
        forSelected ([&] (Entry& e, int, int, int, int) { anyNote = anyNote || (! e.rest && ! e.notes.empty()); });
        if (! anyNote) { message = "No notes in the selection"; if (onChange) onChange(); return true; }
        checkpoint();
        forSelected ([&] (Entry& e, int, int, int, int) {
            if (e.rest) return;
            for (auto& n : e.notes) respell (n.pitch);
            e.sortNotes();
        });
        changed();
        return true;
    }
    switch (cmd)
    {
        case Command::Staccato: case Command::Tenuto: case Command::Accent: case Command::HideEntry:
        case Command::FlatBeam: case Command::FreezeStem: case Command::AutoStem: case Command::ResetBeams:
        case Command::BreakJoinBeam: case Command::SlurStart: case Command::SlurEnd:
            break;
        default:
            return false;
    }
    // does every selected note have it already? then the button takes it off
    int notes = 0, have = 0;
    forSelected ([&] (Entry& e, int, int, int, int) {
        if (e.rest && cmd != Command::HideEntry) return;
        ++notes;
        switch (cmd)
        {
            case Command::Staccato: have += e.staccato; break;
            case Command::Tenuto: have += e.tenuto; break;
            case Command::Accent: have += e.accent; break;
            case Command::HideEntry: have += e.hidden; break;
            case Command::FlatBeam: have += e.flatBeam; break;
            case Command::FreezeStem: have += e.stem == StemDir::Up; break;
            default: break;
        }
    });
    if (notes == 0)
    {
        message = "No notes in the selection";
        return true;
    }
    checkpoint();
    const bool on = have < notes;
    if (cmd == Command::SlurStart || cmd == Command::SlurEnd || cmd == Command::BreakJoinBeam)
    {
        // a slur from the first selected note to the last; beams joined right through
        for (int st = sel.staffFrom; st <= sel.staffTo && st < (int) score.staves.size(); ++st)
            for (int l = 0; l < kLayers; ++l)
            {
                std::vector<Entry*> in;
                for (const auto& p : layerPositions (score, st, l))
                {
                    auto& e = score.staves[(size_t) st].measures[(size_t) p.m].layers[(size_t) l][(size_t) p.i];
                    if (p.t >= sel.start && p.t < sel.end && ! e.rest && ! e.grace) in.push_back (&e);
                }
                if (in.size() < 2) continue;
                if (cmd == Command::BreakJoinBeam)
                {
                    bool joined = true;
                    for (size_t k = 1; k < in.size(); ++k) joined = joined && in[k]->beam == BeamMode::JoinBefore;
                    for (size_t k = 1; k < in.size(); ++k) in[k]->beam = joined ? BeamMode::Auto : BeamMode::JoinBefore;
                }
                else
                {
                    const bool has = in.front()->slurStart && in.back()->slurEnd;
                    for (auto* e : in) e->slurStart = e->slurEnd = false;
                    if (! has) { in.front()->slurStart = true; in.back()->slurEnd = true; }
                }
            }
    }
    else
        forSelected ([&] (Entry& e, int, int, int, int) {
            if (e.rest && cmd != Command::HideEntry) return;
            switch (cmd)
            {
                case Command::Staccato: e.staccato = on; if (on) e.tenuto = false; break;
                case Command::Tenuto: e.tenuto = on; if (on) e.staccato = false; break;
                case Command::Accent: e.accent = on; break;
                case Command::HideEntry: e.hidden = on; break;
                case Command::FlatBeam: e.flatBeam = on; break;
                case Command::FreezeStem: e.stem = on ? StemDir::Up : StemDir::Down; break;
                case Command::AutoStem: e.stem = StemDir::Auto; break;
                case Command::ResetBeams: e.beam = BeamMode::Auto; e.flatBeam = false; break;
                default: break;
            }
        });
    changed();
    return true;
}

bool Editor::hasMusicToDelete() const
{
    if (sel.active) return true;
    Ref r;
    return targetRef (r);
}

void Editor::padMeasure (int staff, int measure, int layer)
{
    auto& es = score.staves[(size_t) staff].measures[(size_t) measure].layers[(size_t) layer];
    const Tick have = score.contentLength (staff, measure, layer);
    const Tick cap = score.measureCapacity (measure);
    if (have >= cap) return;
    for (const auto& [value, dots] : beatValues (have, cap - have, score.timeSigAt (measure)))
    {
        Entry r;
        r.rest = true;
        r.value = value;
        r.dots = dots;
        es.push_back (r);
    }
}

void Editor::trimMeasuresTo (int count)
{
    // measures added only to hold rests go again
    while (score.numMeasures() > std::max (1, count))
    {
        const int m = score.numMeasures() - 1;
        bool empty = true;
        for (const auto& st : score.staves)
            for (const auto& es : st.measures[(size_t) m].layers) empty = empty && es.empty();
        if (! empty) break;
        score.removeMeasure (m);
    }
}

void Editor::rebarFrom (int staff, int layer, int m0, std::vector<Entry> run)
{
    auto& st = score.staves[(size_t) staff];
    for (int m = m0; m < score.numMeasures(); ++m) st.measures[(size_t) m].layers[(size_t) layer].clear();
    st.measures[(size_t) m0].layers[(size_t) layer] = std::move (run);
    fitMeasure (staff, m0, layer, true);
    // tidy up: no rests after the music ends, every measure up to it full
    auto& stf = score.staves[(size_t) staff];
    int lastMusic = -1;
    for (int m = 0; m < score.numMeasures(); ++m)
        if (! allRests (stf.measures[(size_t) m].layers[(size_t) layer])) lastMusic = m;
    for (int m = m0; m < score.numMeasures(); ++m)
    {
        auto& es = stf.measures[(size_t) m].layers[(size_t) layer];
        if (allRests (es) && (layer > 0 || m > lastMusic)) es.clear();
        else padMeasure (staff, m, layer);
    }
}

bool Editor::deleteRange (int staff, int layer, Tick from, Tick to, DeleteMode how, int onlyM, int onlyI)
{
    auto pos = layerPositions (score, staff, layer);
    auto at = [&] (size_t k) -> Entry& { return score.staves[(size_t) staff].measures[(size_t) pos[k].m].layers[(size_t) layer][(size_t) pos[k].i]; };
    std::vector<bool> gone (pos.size(), false);
    int first = -1, lastK = -1;
    for (size_t k = 0; k < pos.size(); ++k)
    {
        const bool in = onlyM >= 0 ? (pos[k].m == onlyM && pos[k].i == onlyI) : (pos[k].t >= from && pos[k].t < to);
        if (! in) continue;
        gone[k] = true;
        if (first < 0) first = (int) k;
        lastK = (int) k;
    }
    if (first < 0) return false;
    if (how == DeleteMode::Rests)
    {
        bool any = false;
        for (int k = first; k <= lastK; ++k) any = any || ! at ((size_t) k).rest || at ((size_t) k).grace;
        if (! any) return false; // only rests: nothing to do
    }

    // nothing stays tied into the deleted music
    if (first > 0)
        for (auto& n : at ((size_t) first - 1).notes) n.tieToNext = false;
    // slurs, dynamics and octave lines that begin or end in it move to the music either side
    const int before = first - 1;
    const size_t after = (size_t) lastK + 1;
    int open = 0, octOpen = 0;
    bool orphanSlurEnd = false, orphanOctEnd = false;
    int octShift = 0;
    std::optional<Dynamic> dyn;
    for (int k = first; k <= lastK; ++k)
    {
        const auto& e = at ((size_t) k);
        if (e.slurEnd) { if (open > 0) --open; else orphanSlurEnd = true; }
        if (e.slurStart) ++open;
        if (e.octaveStart != 0) { ++octOpen; octShift = e.octaveStart; }
        if (e.octaveEnd) { if (octOpen > 0) --octOpen; else orphanOctEnd = true; }
        if (e.dynamic && ! dyn) dyn = e.dynamic;
    }
    if (before >= 0)
    {
        if (orphanSlurEnd) at ((size_t) before).slurEnd = true;
        if (orphanOctEnd) at ((size_t) before).octaveEnd = true;
    }
    if (after < pos.size())
    {
        auto& n = at (after);
        if (open > 0) n.slurStart = true;
        if (octOpen > 0 && n.octaveStart == 0) n.octaveStart = octShift;
        if (dyn && ! n.dynamic) n.dynamic = dyn;
    }

    const int mFirst = pos[(size_t) first].m, mLast = pos[(size_t) lastK].m;
    auto& stf = score.staves[(size_t) staff];
    if (how == DeleteMode::Rests)
    {
        for (int m = mFirst; m <= mLast; ++m)
        {
            auto& es = stf.measures[(size_t) m].layers[(size_t) layer];
            std::vector<Entry> kept;
            for (size_t k = 0; k < pos.size(); ++k)
            {
                if (pos[k].m != m) continue;
                const auto& e = es[(size_t) pos[k].i];
                if (! gone[k]) kept.push_back (e);
                else if (! e.grace) kept.push_back (restLike (e)); // grace notes just go
            }
            es = std::move (kept);
            if (layer > 0 && allRests (es)) es.clear();
        }
        return true;
    }

    if (how == DeleteMode::CloseMeasure)
    {
        for (int m = mFirst; m <= mLast; ++m)
        {
            auto& es = stf.measures[(size_t) m].layers[(size_t) layer];
            std::vector<Entry> kept;
            bool tupletHead = false;
            for (size_t k = 0; k < pos.size(); ++k)
            {
                if (pos[k].m != m) continue;
                auto e = es[(size_t) pos[k].i];
                if (gone[k]) { tupletHead = tupletHead || e.tupletStart; continue; }
                if (tupletHead && e.tuplet.active()) e.tupletStart = true;
                tupletHead = false;
                kept.push_back (e);
            }
            es = std::move (kept);
            if (layer > 0 && allRests (es)) es.clear();
            else if (layer == 0 || ! es.empty()) padMeasure (staff, m, layer);
        }
        return true;
    }

    // close the gap in the whole clip: everything from the first measure on, as one run, barred again
    std::vector<Entry> run;
    bool tupletHead = false;
    for (int m = mFirst; m < score.numMeasures(); ++m)
    {
        Tick had = 0;
        for (size_t k = 0; k < pos.size(); ++k)
        {
            if (pos[k].m != m) continue;
            auto e = stf.measures[(size_t) m].layers[(size_t) layer][(size_t) pos[k].i];
            had += e.duration();
            if (gone[k]) { tupletHead = tupletHead || e.tupletStart; continue; }
            if (tupletHead && e.tuplet.active()) e.tupletStart = true;
            tupletHead = false;
            run.push_back (e);
        }
        // an empty or short measure keeps its place in time
        const Tick cap = score.measureCapacity (m);
        if (had < cap)
            for (const auto& [value, dots] : beatValues (had, cap - had, score.timeSigAt (m)))
            {
                Entry r;
                r.rest = true;
                r.value = value;
                r.dots = dots;
                run.push_back (r);
            }
    }
    rebarFrom (staff, layer, mFirst, std::move (run));
    return true;
}

bool Editor::deleteMusic (DeleteMode how)
{
    if (how == DeleteMode::Ask) how = DeleteMode::Rests;
    if (! hasMusicToDelete()) return false;
    checkpoint();
    const int measuresBefore = score.numMeasures();
    bool any = false;
    Tick from = 0;
    if (sel.active)
    {
        from = sel.start;
        for (int st = sel.staffFrom; st <= sel.staffTo && st < (int) score.staves.size(); ++st)
            for (int l = 0; l < kLayers; ++l)
                if (deleteRange (st, l, sel.start, sel.end, how)) any = true;
        if (any)
            for (int st = sel.staffFrom; st <= sel.staffTo && st < (int) score.staves.size(); ++st) resetVelocitiesFrom (st, from);
    }
    else
    {
        Ref r;
        targetRef (r);
        from = score.measureStart (r.measure) + score.onsetOf (r.staff, r.measure, r.layer, r.entry);
        any = deleteRange (r.staff, r.layer, from, from, how, r.measure, r.entry);
        if (any) resetVelocitiesFrom (r.staff, from);
        if (any && how != DeleteMode::Rests && r.staff == cur.staff && r.measure == cur.measure && r.layer == cur.layer
            && r.entry < cur.entry)
            cur.entry--;
    }
    if (! any)
    {
        undoStack.pop_back();
        message = "Nothing to delete";
        return false;
    }
    trimMeasuresTo (measuresBefore);
    switch (how)
    {
        case DeleteMode::Rests: message = "Turned into rests"; break;
        case DeleteMode::CloseMeasure: message = "Closed the gap in the measure"; break;
        default: message = "Closed the gap in the whole clip"; break;
    }
    if (how != DeleteMode::Rests) { sel.active = false; selAnchor = -1; }
    last.valid = false;
    lastEdited.valid = false;
    clampCursor();
    changed();
    return true;
}

bool Editor::transpose (int kind)
{
    kind = std::clamp (kind, 1, 6);
    std::vector<std::pair<Entry*, int>> targets; // entry, measure (for the key)
    if (sel.active)
        forSelected ([&] (Entry& e, int, int m, int, int) { if (! e.rest) targets.push_back ({ &e, m }); });
    else
    {
        Ref r;
        if (targetRef (r) && ! entriesAt (r)[(size_t) r.entry].rest) targets.push_back ({ &entriesAt (r)[(size_t) r.entry], r.measure });
    }
    if (targets.empty())
    {
        message = "No notes to transpose";
        return false;
    }
    checkpoint();
    for (auto [e, m] : targets)
    {
        const int key = score.keyAt (m);
        for (auto& n : e->notes)
        {
            auto& p = n.pitch;
            switch (kind)
            {
                case 1: case 2:
                    p.dia = std::clamp (p.dia + (kind == 1 ? 1 : -1), 0, 74);
                    p.alter = keyAlterForStep (key, p.step());
                    break;
                case 3: case 4:
                {
                    const int midi = std::clamp (p.midi() + (kind == 3 ? 1 : -1), 0, 127);
                    p = spellMidi (midi, key);
                    break;
                }
                default:
                    p.dia = std::clamp (p.dia + (kind == 5 ? 7 : -7), 0, 74);
                    break;
            }
            n.accidental = AccidentalMode::Auto;
        }
        e->sortNotes();
    }
    static const char* said[] = { "", "Up a step", "Down a step", "Up a half step", "Down a half step", "Up an octave", "Down an octave" };
    message = said[kind];
    changed();
    return true;
}

bool Editor::scaleDurations (bool longer) { return reshapeSelection (false, longer ? 1 : -1); }

namespace
{
// rests that fill `len`, largest first
std::vector<Entry> restsFor (Tick len)
{
    std::vector<Entry> out;
    for (const auto& [v, d] : decomposeTicks (len))
    {
        Entry r;
        r.rest = true;
        r.value = v;
        r.dots = d;
        out.push_back (r);
    }
    return out;
}

// `e` as tied values that make up `len` (attack marks on the first piece, the end's on the last)
std::vector<Entry> piecesOf (const Entry& first, const Entry& lastOf, Tick len)
{
    std::vector<Entry> out;
    const auto parts = decomposeTicks (len);
    for (size_t q = 0; q < parts.size(); ++q)
    {
        Entry piece = first;
        piece.value = parts[q].first;
        piece.dots = parts[q].second;
        const bool lastPiece = q + 1 == parts.size();
        if (q > 0)
        {
            piece.slurStart = false;
            piece.staccato = piece.tenuto = piece.accent = false;
            piece.dynamic.reset();
            piece.clefBefore.reset();
            piece.octaveStart = 0;
            piece.beam = BeamMode::Auto;
        }
        piece.slurEnd = lastPiece && lastOf.slurEnd;
        piece.octaveEnd = lastPiece && lastOf.octaveEnd;
        for (size_t n = 0; n < piece.notes.size(); ++n)
            piece.notes[n].tieToNext = lastPiece ? (n < lastOf.notes.size() && lastOf.notes[n].tieToNext) : ! piece.rest;
        out.push_back (piece);
    }
    return out;
}

// Take `len` off the front of `es` (what is written over): whole entries go, a partly covered one leaves a rest.
bool eatFront (std::vector<Entry>& es, Tick len)
{
    while (len > 0 && ! es.empty())
    {
        const Tick d = es.front().duration();
        if (es.front().tuplet.active() && d > len) return false;
        es.erase (es.begin());
        if (d <= len) { len -= d; continue; }
        const auto tail = restsFor (d - len);
        es.insert (es.begin(), tail.begin(), tail.end());
        len = 0;
    }
    return true; // past the end there is nothing to write over
}

// Take `len` off the back of `es`: whole entries go, a partly covered note keeps its start, shortened.
bool eatBack (std::vector<Entry>& es, Tick len)
{
    while (len > 0)
    {
        if (es.empty()) return false;
        const Entry e = es.back();
        const Tick d = e.duration();
        if (e.tuplet.active() && d > len) return false;
        es.pop_back();
        if (d <= len) { len -= d; continue; }
        auto keep = piecesOf (e, e, d - len);
        for (auto& n : keep.back().notes) n.tieToNext = false;
        es.insert (es.end(), keep.begin(), keep.end());
        len = 0;
    }
    if (! es.empty())
        for (auto& n : es.back().notes) n.tieToNext = false;
    return true;
}
} // namespace

void Editor::placeRun (int st, int l, int mFrom, int mTo, std::vector<Entry> run)
{
    // the run goes back into measures mFrom..mTo only; what doesn't fit is left in mTo, which then asks
    auto& staff = score.staves[(size_t) st];
    for (int m = mFrom; m <= mTo; ++m) staff.measures[(size_t) m].layers[(size_t) l].clear();
    staff.measures[(size_t) mFrom].layers[(size_t) l] = std::move (run);
    for (int m = mFrom; m < mTo; ++m)
    {
        if (score.contentLength (st, m, l) > score.measureCapacity (m)) fitMeasure (st, m, l, false);
        padMeasure (st, m, l);
    }
    if (score.contentLength (st, mTo, l) > score.measureCapacity (mTo)) afterEdit (st, mTo, l); // the too-full box
    else padMeasure (st, mTo, l);
}

bool Editor::reshapeSelection (bool move, int dir)
{
    if (! sel.active)
    {
        message = "Select the music first";
        return false;
    }
    auto stepAt = [this] (int m) { return lengthStep > 0 ? lengthStep : score.measureCapacity (m); };
    const Tick smallest = baseTicksForValue (1);
    const int mSel0 = score.measureAtTick (sel.start);
    const int mSel1 = std::max (mSel0, score.measureAtTick (std::max (sel.start, sel.end - 1)));
    const Tick step = stepAt (mSel0);
    if (step % smallest != 0) { message = "Set the grid to a 64th or longer"; return false; }
    const bool push = lengthMode == LengthMode::Push;
    auto samePitches = [] (const Entry& a, const Entry& b) {
        if (a.rest || b.rest || a.notes.size() != b.notes.size()) return false;
        for (size_t k = 0; k < a.notes.size(); ++k)
            if (! a.notes[k].tieToNext || a.notes[k].pitch.midi() != b.notes[k].pitch.midi()) return false;
        return true;
    };

    struct Plan { int staff, layer, mFrom, mTo; std::vector<Entry> run; bool local; };
    std::vector<Plan> plans;
    std::string error;
    Tick newStart = sel.start, newEnd = sel.start;
    bool any = false;
    for (int st = sel.staffFrom; st <= sel.staffTo && st < (int) score.staves.size() && error.empty(); ++st)
        for (int l = 0; l < kLayers && error.empty(); ++l)
        {
            const auto pos = layerPositions (score, st, l);
            auto entry = [&] (size_t k) -> const Entry& {
                return score.staves[(size_t) st].measures[(size_t) pos[k].m].layers[(size_t) l][(size_t) pos[k].i];
            };
            auto selected = [&] (size_t k) { return pos[k].t >= sel.start && pos[k].t < sel.end && ! entry (k).grace; };
            bool has = false;
            int mLast = mSel1; // a tied note may run on past the selection
            for (size_t k = 0; k < pos.size(); ++k)
                if (selected (k))
                {
                    has = true;
                    size_t j = k;
                    while (j + 1 < pos.size() && samePitches (entry (j), entry (j + 1))) ++j;
                    mLast = std::max (mLast, pos[j].m);
                }
            if (! has) continue;
            any = true;
            // the measures it works in: Overwrite and moving earlier reach into the measure before;
            // Overwrite runs to the end of the clip (the total length stays the same), Push stops at the selection's end
            // (with Push, a shorter or earlier note pulls everything after it back, to the end of the clip)
            const bool local = push && dir > 0;
            const int mFrom = (! push || (move && dir < 0)) ? std::max (0, mSel0 - 1) : mSel0;
            const int mTo = local ? mLast : score.numMeasures() - 1;
            // the layer from mFrom to mTo as one run (short measures filled with rests), split at the selection
            std::vector<Entry> before, block, after;
            Tick t = score.measureStart (mFrom);
            for (int m = mFrom; m <= mTo; ++m)
            {
                Tick had = 0;
                for (size_t k = 0; k < pos.size(); ++k)
                {
                    if (pos[k].m != m) continue;
                    const auto& e = entry (k);
                    had += e.duration();
                    (pos[k].t < sel.start ? before : selected (k) || (! block.empty() && after.empty() && pos[k].t < sel.end) ? block : after).push_back (e);
                }
                const Tick cap = score.measureCapacity (m);
                if (had < cap)
                {
                    auto r = restsFor (cap - had);
                    auto& into = score.measureStart (m) + had < sel.start ? before : after;
                    into.insert (into.end(), r.begin(), r.end());
                }
            }
            for (const auto& e : block)
                if (e.tuplet.active()) { error = move ? "Tuplets can't be moved by the grid" : "Tuplets can't be lengthened or shortened by the grid"; break; }
            if (! error.empty()) break;
            Tick blockLen = 0;
            for (const auto& e : block) blockLen += e.duration();
            const Tick blockStart = score.measureStart (mFrom) + [&] { Tick x = 0; for (const auto& e : before) x += e.duration(); return x; }();

            std::vector<Entry> mid;
            if (move)
            {
                mid = block;
                if (dir > 0)
                {
                    auto r = restsFor (step);
                    mid.insert (mid.begin(), r.begin(), r.end());
                    if (! push && ! eatFront (after, step)) { error = "Part of a tuplet would be written over"; break; }
                }
                else
                {
                    if (! eatBack (before, step)) { error = "There's no room to move it earlier"; break; }
                    if (! push) { auto r = restsFor (step); mid.insert (mid.end(), r.begin(), r.end()); }
                }
                newStart = std::max<Tick> (0, sel.start + (dir > 0 ? step : -step));
                newEnd = std::max (newEnd, blockStart + (dir > 0 ? step : -step) + blockLen);
            }
            else
            {
                // each selected note, with the notes tied on from it, is one length, one grid step longer or shorter
                Tick growth = 0;
                for (size_t k = 0; k < block.size();)
                {
                    const Entry first = block[k];
                    if (first.grace) { mid.push_back (first); ++k; continue; }
                    Tick len = first.duration();
                    Entry lastOf = first;
                    size_t j = k;
                    while (j + 1 < block.size() && samePitches (lastOf, block[j + 1])) { lastOf = block[++j]; len += lastOf.duration(); }
                    // a tie running on past the selection belongs to the note too
                    while (j + 1 >= block.size() && ! after.empty() && samePitches (lastOf, after.front()))
                    {
                        lastOf = after.front();
                        len += lastOf.duration();
                        after.erase (after.begin());
                    }
                    if (dir < 0 && len <= step) { error = "A note can't be shortened by its whole length"; break; }
                    auto pieces = piecesOf (first, lastOf, len + (dir > 0 ? step : -step));
                    mid.insert (mid.end(), pieces.begin(), pieces.end());
                    if (dir < 0 && ! push) { auto r = restsFor (step); mid.insert (mid.end(), r.begin(), r.end()); }
                    growth += dir > 0 ? step : 0;
                    k = j + 1;
                }
                if (! error.empty()) break;
                if (! push && growth > 0 && ! eatFront (after, growth)) { error = "Part of a tuplet would be written over"; break; }
                Tick midLen = 0;
                for (const auto& e : mid) midLen += e.duration();
                newEnd = std::max (newEnd, blockStart + midLen - ((dir < 0 && ! push) ? 0 : 0));
            }
            std::vector<Entry> run = before;
            run.insert (run.end(), mid.begin(), mid.end());
            run.insert (run.end(), after.begin(), after.end());
            plans.push_back ({ st, l, mFrom, mTo, std::move (run), local });
        }
    if (error.empty() && ! any) error = "Select the music first";
    if (! error.empty())
    {
        message = error;
        return false;
    }
    checkpoint();
    const int measuresBefore = score.numMeasures();
    for (auto& p : plans)
    {
        if (p.local) placeRun (p.staff, p.layer, p.mFrom, p.mTo, std::move (p.run));
        else rebarFrom (p.staff, p.layer, p.mFrom, std::move (p.run));
        if (pendingOverflow.valid) break; // the too-full box is up; the rest waits for nothing
    }
    if (! push || dir < 0) trimMeasuresTo (measuresBefore);
    if (move) { sel.end = newEnd; sel.start = newStart; }
    else sel.end = std::max (sel.start + 1, newEnd);
    message = move ? (dir > 0 ? "Moved later by one grid step" : "Moved earlier by one grid step")
                   : (dir > 0 ? "Lengthened by one grid step" : "Shortened by one grid step");
    last.valid = false;
    clampCursor();
    changed();
    return true;
}

bool Editor::stepSelection (int dir)
{
    // the next (or previous) note or rest after the selection, in the selection's top staff, cursor layer first
    const int st = sel.staffFrom;
    const auto pos = layerPositions (score, st, cur.layer);
    const auto& stf = score.staves[(size_t) st];
    long best = -1;
    for (size_t k = 0; k < pos.size(); ++k)
    {
        const auto& e = stf.measures[(size_t) pos[k].m].layers[(size_t) cur.layer][(size_t) pos[k].i];
        if (e.grace) continue;
        if (dir > 0 && pos[k].t >= sel.end) { best = (long) k; break; }
        if (dir < 0 && pos[k].t < sel.start) best = (long) k;
    }
    if (best < 0) { message = dir > 0 ? "That's the last note" : "That's the first note"; return false; }
    const auto& p = pos[(size_t) best];
    const auto& e = stf.measures[(size_t) p.m].layers[(size_t) cur.layer][(size_t) p.i];
    sel = { true, st, st, p.t, p.t + e.duration() };
    cur.staff = st;
    cur.measure = p.m;
    cur.entry = p.i;
    if (! e.rest && ! e.notes.empty()) cur.dia = e.notes.front().pitch.dia;
    message.clear();
    changed();
    return true;
}

bool Editor::copyVelocities()
{
    if (! sel.active) { message = "Select the notes whose velocities to copy"; return false; }
    // the velocities as they play (dynamics, accents, lane), note by note in time order
    const auto table = computeVelocities (score);
    std::vector<std::pair<std::array<Tick, 3>, int>> notes;
    forSelected ([&] (Entry& e, int st, int m, int l, int i) {
        if (e.rest) return;
        notes.push_back ({ { score.measureStart (m) + score.onsetOf (st, m, l, i) - sel.start, st, l },
                           table[(size_t) st][(size_t) m][(size_t) l][(size_t) i] });
    });
    if (notes.empty()) { message = "Select the notes whose velocities to copy"; return false; }
    std::stable_sort (notes.begin(), notes.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });
    VelocityClip vc;
    for (const auto& n : notes) vc.velocities.push_back (n.second);
    velocityClipboard() = std::move (vc);
    message = "Copied " + std::to_string (notes.size()) + (notes.size() == 1 ? " velocity" : " velocities");
    changed();
    return true;
}

bool Editor::pasteVelocities()
{
    const auto& vel = velocityClipboard().velocities;
    if (vel.empty()) { message = "Copy velocities first"; return false; }
    if (! sel.active) { message = "Select the notes to take the velocities"; return false; }
    std::vector<std::pair<std::array<Tick, 3>, std::array<int, 4>>> notes;
    forSelected ([&] (Entry& e, int st, int m, int l, int i) {
        if (e.rest) return;
        notes.push_back ({ { score.measureStart (m) + score.onsetOf (st, m, l, i) - sel.start, st, l }, { st, m, l, i } });
    });
    if (notes.empty()) { message = "Select the notes to take the velocities"; return false; }
    std::stable_sort (notes.begin(), notes.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });
    checkpoint();
    for (size_t k = 0; k < notes.size(); ++k)
    {
        const int v = vel[k % vel.size()];
        const auto& [st, m, l, i] = notes[k].second;
        score.staves[(size_t) st].measures[(size_t) m].layers[(size_t) l][(size_t) i].velocity = std::clamp (v, 1, 127);
    }
    message = "Pasted velocities";
    changed();
    return true;
}

bool Editor::setMeterText (const std::string& typed)
{
    TimeSig ts;
    std::string error;
    if (! parseMeter (typed, ts, error))
    {
        message = error;
        return false;
    }
    return setTimeSigAt (targetMeasure(), ts);
}

int Editor::targetMeasure() const
{
    if (sel.active) return std::clamp (score.measureAtTick (sel.start), 0, score.numMeasures() - 1);
    return cur.measure; // the cursor is always inside the score (clampCursor)
}

bool Editor::setKeyAt (int m, int fifths, int code)
{
    if (m < 0 || m >= score.numMeasures()) return false;
    fifths = std::clamp (fifths, -7, 7);
    checkpoint();
    if (m == 0)
    {
        score.keyFifths = fifths;
        score.keyName = code;
    }
    else
    {
        score.measures[(size_t) m].keyFifths = fifths;
        score.measures[(size_t) m].keyName = code;
    }
    message = "Key: " + keyDisplayName (fifths, code) + " from measure " + std::to_string (m + 1);
    changed();
    return true;
}

bool Editor::deleteMeasures()
{
    const int n = score.numMeasures();
    int m0 = cur.measure, m1 = cur.measure;
    if (sel.active)
    {
        m0 = score.measureAtTick (sel.start);
        m1 = score.measureAtTick (std::max (sel.start, sel.end - 1));
    }
    m0 = std::clamp (m0, 0, n - 1);
    m1 = std::clamp (m1, m0, n - 1);
    if (m1 - m0 + 1 >= n) { message = "The clip needs at least one measure"; return false; }
    checkpoint();

    // what is in force after the deleted measures stays in force there
    const int after = m1 + 1;
    const bool keep = after < n;
    TimeSig ts;
    int key = 0, keyName = -1;
    std::vector<Clef> clefs;
    if (keep)
    {
        ts = score.timeSigAt (after);
        key = score.keyAt (after);
        keyName = score.keyNameAt (after);
        for (int st = 0; st < (int) score.staves.size(); ++st) clefs.push_back (score.clefAt (st, after));
    }
    for (int m = m1; m >= m0; --m) score.removeMeasure (m);
    if (keep)
    {
        const int a = m0;
        auto& info = score.measures[(size_t) a];
        if (a == 0)
        {
            score.timeSig = ts;
            score.keyFifths = key;
            score.keyName = keyName;
            info.timeSig.reset();
            info.keyFifths.reset();
            info.keyName = -1;
            for (size_t st = 0; st < score.staves.size(); ++st)
            {
                score.staves[st].clef = clefs[st];
                score.staves[st].measures[0].clefChange.reset();
            }
        }
        else
        {
            if (score.timeSigAt (a) != ts) info.timeSig = ts;
            if (score.keyAt (a) != key || score.keyNameAt (a) != keyName) { info.keyFifths = key; info.keyName = keyName; }
            for (size_t st = 0; st < score.staves.size(); ++st)
                if (score.clefAt ((int) st, a) != clefs[st]) score.staves[st].measures[(size_t) a].clefChange = clefs[st];
        }
    }
    const int count = m1 - m0 + 1;
    sel.active = false;
    cur.measure = std::clamp (m0, 0, score.numMeasures() - 1);
    cur.entry = 0;
    message = count == 1 ? "Deleted measure " + std::to_string (m0 + 1) : "Deleted measures " + std::to_string (m0 + 1) + "-" + std::to_string (m1 + 1);
    changed();
    return true;
}

Tick Editor::splitPoint (int measureEdge) const
{
    Tick t = sel.active ? sel.start : cursorTick();
    const int m = score.measureAtTick (t);
    if (measureEdge < 0) t = score.measureStart (m);
    else if (measureEdge > 0) t = score.measureStart (m) + score.measureCapacity (m);
    return t;
}

namespace
{
TimeSig meterForLength (Tick len, int den)
{
    int d = std::max (1, den);
    while (d < 64 && len % (4 * PPQ / d) != 0) d *= 2;
    TimeSig t;
    t.den = d;
    t.num = std::max (1, (int) (len / (4 * PPQ / d)));
    return t;
}

// One layer of a measure cut at `rel`: what comes before into `a`, what comes after into `b`.
// A note across the cut becomes two (the head's half ends the clip, the tail's half starts the next).
bool cutRun (const std::vector<Entry>& es, Tick rel, const TimeSig& before, const TimeSig& after,
             std::vector<Entry>& a, std::vector<Entry>& b)
{
    Tick on = 0;
    for (const auto& e : es)
    {
        const Tick d = e.duration();
        if (e.grace) { (on < rel ? a : b).push_back (e); continue; }
        if (on + d <= rel) a.push_back (e);
        else if (on >= rel) b.push_back (e);
        else
        {
            if (e.tuplet.active()) return false;
            auto pieces = [&] (Tick from, Tick len, const TimeSig& ts, std::vector<Entry>& out, bool headSide) {
                const auto vs = beatValues (from, len, ts);
                for (size_t k = 0; k < vs.size(); ++k)
                {
                    Entry p = e;
                    p.value = vs[k].first;
                    p.dots = vs[k].second;
                    p.tuplet = {};
                    p.tupletStart = false;
                    const bool firstPiece = headSide && k == 0;
                    const bool lastPiece = ! headSide && k + 1 == vs.size();
                    if (! firstPiece)
                    {
                        p.slurStart = false;
                        p.dynamic.reset();
                        p.clefBefore.reset();
                        p.octaveStart = 0;
                        p.accent = false;
                    }
                    if (! lastPiece)
                    {
                        p.slurEnd = false;
                        p.octaveEnd = false;
                    }
                    for (auto& n : p.notes) n.tieToNext = lastPiece ? n.tieToNext : (! p.rest && k + 1 < vs.size());
                    out.push_back (p);
                }
            };
            pieces (on, rel - on, before, a, true);
            pieces (0, on + d - rel, after, b, false);
        }
        on += d;
    }
    return true;
}
} // namespace

bool splitScore (const Score& s, Tick at, Score& head, Score& tail, std::string& why)
{
    const int n = s.numMeasures();
    const Tick total = s.measureStart (n - 1) + s.measureCapacity (n - 1);
    if (at <= 0 || at >= total) { why = "Move the insertion bar inside the clip to split it"; return false; }
    int m = s.measureAtTick (at);
    Tick rel = at - s.measureStart (m);
    if (rel >= s.measureCapacity (m)) { ++m; rel = 0; }
    if (m >= n) { why = "Move the insertion bar inside the clip to split it"; return false; }

    head = s;
    tail = s;
    const int nStaves = (int) s.staves.size();
    const TimeSig meter = s.timeSigAt (m);

    // the tail's opening: meter, key, clefs and dynamics in force at the cut
    TimeSig tailMeter = rel > 0 ? meterForLength (s.measureCapacity (m) - rel, meter.den) : meter;
    tail.timeSig = tailMeter;
    tail.keyFifths = s.keyAt (m);
    tail.keyName = s.keyNameAt (m);
    std::vector<std::optional<Dynamic>> dyn ((size_t) nStaves);
    for (int st = 0; st < nStaves; ++st)
    {
        tail.staves[(size_t) st].clef = rel > 0 ? s.clefAtTick (st, m, rel) : s.clefAt (st, m);
        for (int mm = 0; mm <= m && mm < n; ++mm)
            for (int l = 0; l < kLayers; ++l)
            {
                Tick on = s.measureStart (mm);
                for (const auto& e : s.staves[(size_t) st].measures[(size_t) mm].layers[(size_t) l])
                {
                    if (on >= at) break;
                    if (e.dynamic) dyn[(size_t) st] = e.dynamic;
                    on += e.duration();
                }
            }
    }

    if (rel > 0)
    {
        const TimeSig headMeter = meterForLength (rel, meter.den);
        for (int st = 0; st < nStaves; ++st)
            for (int l = 0; l < kLayers; ++l)
            {
                const auto& es = s.staves[(size_t) st].measures[(size_t) m].layers[(size_t) l];
                std::vector<Entry> a, b;
                if (! cutRun (es, rel, meter, tailMeter, a, b)) { why = "Can't split inside a tuplet"; return false; }
                // an empty layer was a whole-measure rest: both halves stay empty
                head.staves[(size_t) st].measures[(size_t) m].layers[(size_t) l] = es.empty() ? std::vector<Entry> {} : a;
                tail.staves[(size_t) st].measures[(size_t) m].layers[(size_t) l] = es.empty() ? std::vector<Entry> {} : b;
            }
        if (m == 0) head.timeSig = headMeter;
        else head.measures[(size_t) m].timeSig = headMeter;
        head.measures[(size_t) m].pickupLength = 0;
        head.measures[(size_t) m].repeatEnd = false;
        head.measures[(size_t) m].barline = Barline::Single;
        // the measure after the cut goes back to the meter it had
        if (m + 1 < n && ! tail.measures[(size_t) m + 1].timeSig) tail.measures[(size_t) m + 1].timeSig = s.timeSigAt (m + 1);
        tail.measures[(size_t) m].repeatStart = false;
        tail.measures[(size_t) m].pickupLength = 0;
    }

    // head: up to the cut
    while (head.numMeasures() > m + (rel > 0 ? 1 : 0)) { head.measures.pop_back(); for (auto& st : head.staves) st.measures.pop_back(); }
    // nothing ties past the end of the head
    for (auto& st : head.staves)
        for (auto& es : st.measures.back().layers)
            for (auto it = es.rbegin(); it != es.rend(); ++it)
                if (! it->grace) { for (auto& nn : it->notes) nn.tieToNext = false; break; }

    // tail: from the cut
    tail.measures.erase (tail.measures.begin(), tail.measures.begin() + m);
    for (auto& st : tail.staves) st.measures.erase (st.measures.begin(), st.measures.begin() + m);
    tail.measures[0].timeSig.reset();
    tail.measures[0].keyFifths.reset();
    tail.measures[0].keyName = -1;
    for (auto& st : tail.staves)
    {
        st.measures[0].clefChange.reset();
        for (auto& es : st.measures[0].layers) // a clef change right at the cut is now the opening clef
            if (! es.empty() && es.front().clefBefore == st.clef) es.front().clefBefore.reset();
    }
    for (int st = 0; st < nStaves; ++st)
    {
        if (! dyn[(size_t) st]) continue;
        bool done = false;
        for (auto& sm : tail.staves[(size_t) st].measures)
        {
            for (auto& e : sm.layers[0])
                if (! e.grace) { if (! e.dynamic) e.dynamic = dyn[(size_t) st]; done = true; break; }
            if (done) break;
        }
    }
    return true;
}

bool Editor::setTimeSigAt (int m, TimeSig ts)
{
    if (m < 0 || m >= score.numMeasures() || ts.num < 1 || ts.den < 1) return false;
    checkpoint();
    if (m == 0) score.timeSig = ts;
    else score.measures[(size_t) m].timeSig = ts;
    message = "Time signature " + meterLabel (ts) + " from measure " + std::to_string (m + 1);
    changed();
    return true;
}

} // namespace staffpaper
