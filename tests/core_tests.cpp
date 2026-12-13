// Unit tests for the notation core. Plain asserts, no framework.
#include "staffpaper/Editor.h"
#include "staffpaper/KeyMap.h"
#include "staffpaper/Layout.h"
#include "staffpaper/MidiImport.h"
#include "staffpaper/MusicXml.h"
#include "staffpaper/MusicXmlImport.h"
#include "staffpaper/Playback.h"
#include "staffpaper/Project.h"

#include <sstream>
#include <set>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace staffpaper;

static int failures = 0;
#define CHECK(cond)                                                              \
    do                                                                           \
    {                                                                            \
        if (! (cond))                                                            \
        {                                                                        \
            std::printf ("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

static void testPitch()
{
    CHECK ((Pitch { 28, 0 }.midi()) == 60); // C4
    CHECK ((Pitch { 34, 0 }.midi()) == 71); // B4
    CHECK ((Pitch { 31, 1 }.midi()) == 66); // F#4
    CHECK (spellMidi (61, 0) == (Pitch { 28, 1 }));   // C#
    CHECK (spellMidi (61, -3) == (Pitch { 29, -1 })); // Db in Eb major
    CHECK (keyAlterForStep (2, 3) == 1);  // D major: F#
    CHECK (keyAlterForStep (2, 0) == 1);  // C#
    CHECK (keyAlterForStep (2, 4) == 0);  // G natural
    CHECK (keyAlterForStep (-1, 6) == -1); // F major: Bb
    CHECK (baseTicksForValue (5) == PPQ);
    CHECK (baseTicksForValue (1) == PPQ / 16);
    CHECK (baseTicksForValue (8) == 8 * PPQ);
}

static void testKeyMap()
{
    auto km = KeyMap::defaults();
    KeyStroke k;
    CHECK (parseKey ("5", k));
    CHECK (km.lookup (k).command == Command::EnterValue && km.lookup (k).arg == 5);
    CHECK (parseKey ("alt+3", k) && km.lookup (k).command == Command::StartTuplet);
    CHECK (parseKey ("plus", k) && km.lookup (k).command == Command::RaiseHalfStep);
    CHECK (parseKey ("equals", k) && km.lookup (k).command == Command::TieNext);
    CHECK (parseKey ("shift+up", k) && km.lookup (k).command == Command::StaffUp);
    CHECK (parseKey ("*", k) && km.lookup (k).command == Command::ToggleAccidental);
    CHECK (parseKey ("alt+s", k) && km.lookup (k).command == Command::Staccato);
    // round trip
    KeyMap again;
    CHECK (again.load (km.save()).empty());
    CHECK (again.lookup ({ '9', 0 }).command == Command::Enharmonic);
    CHECK (! km.load ("q = NoSuchCommand\n").empty());
}

static void testEntryAndFill()
{
    Score s = Score::makeEmpty (2);
    Editor ed (s);
    ed.setCursor ({ 0, 0, 0, 30 }); // E4
    for (int i = 0; i < 4; ++i) ed.perform (Command::EnterValue, 5);
    CHECK (s.staves[0].measures[0].layers[0].size() == 4);
    CHECK (ed.cursor().measure == 1); // jumped to the next measure
    CHECK (ed.cursor().entry == 0);
    CHECK (s.staves[0].measures[0].layers[0][0].notes[0].pitch.midi() == 64);

    // the dot applies to the note just entered
    ed.perform (Command::EnterValue, 5);
    ed.perform (Command::Dot);
    CHECK (s.staves[0].measures[1].layers[0][0].dots == 1);
    CHECK (s.contentLength (0, 1) == PPQ * 3 / 2);

    // a half note now overflows: 1.5 + 2 = 3.5, fits, then a half more overflows by a quarter
    ed.perform (Command::EnterValue, 6);
    ed.perform (Command::EnterValue, 6);
    CHECK (s.contentLength (0, 1) == 4 * PPQ);
    CHECK (s.numMeasures() >= 3);
    // the split half note becomes eighth tied over the bar? 4 - 3.5 = half a beat stays
    const auto& m1 = s.staves[0].measures[1].layers[0];
    CHECK (m1.back().notes[0].tieToNext);
    CHECK (s.contentLength (0, 2) == PPQ * 3 / 2);
    CHECK (ed.cursor().measure == 2);
    CHECK (ed.cursor().entry == (int) s.staves[0].measures[2].layers[0].size());

    // undo restores
    ed.perform (Command::Undo);
    CHECK (s.contentLength (0, 1) == PPQ * 7 / 2);
}

// several dots on one note, as in Finale: each press adds one (up to three), the next takes them off
static void testMultipleDots()
{
    Score s = Score::makeEmpty (2);
    Editor ed (s);
    ed.setCursor ({ 0, 0, 0, 30 });
    ed.perform (Command::EnterValue, 6); // a half
    ed.perform (Command::Dot);
    ed.perform (Command::Dot);
    CHECK (s.staves[0].measures[0].layers[0][0].dots == 2);
    CHECK (s.contentLength (0, 0) == PPQ * 2 + PPQ + PPQ / 2); // 2 + 1 + 1/2 beats
    ed.perform (Command::Dot);
    CHECK (s.staves[0].measures[0].layers[0][0].dots == 3);
    ed.perform (Command::Dot);
    CHECK (s.staves[0].measures[0].layers[0][0].dots == 0);
}

// Extend the selection with a grid: the edge steps by the grid, not note by note
static void testExtendSelectionByGrid()
{
    Score s = Score::makeEmpty (2);
    Editor ed (s);
    ed.setCursor ({ 0, 0, 0, 30 });
    ed.perform (Command::EnterValue, 6); // a half note, then the rest of the measure
    ed.setCursor ({ 0, 0, 0, 30 });
    ed.setCursorGrid (PPQ / 2);           // eighths
    ed.perform (Command::SelectNext);
    CHECK (ed.selection().active && ed.selection().start == 0 && ed.selection().end == PPQ / 2);
    ed.perform (Command::SelectNext);
    ed.perform (Command::SelectNext);
    CHECK (ed.selection().end == PPQ * 3 / 2);
    ed.perform (Command::SelectPrev);
    CHECK (ed.selection().end == PPQ);
    ed.setCursorGrid (-1);               // the measure grid: a whole measure per step
    ed.perform (Command::SelectNext);
    CHECK (ed.selection().end == 4 * PPQ);
    ed.perform (Command::SelectNext);
    CHECK (ed.selection().end == 8 * PPQ);
}

static void testAccidentals()
{
    Score s = Score::makeEmpty (1);
    Editor ed (s);
    ed.setCursor ({ 0, 0, 0, 31 }); // F4
    ed.perform (Command::EnterValue, 5);
    ed.perform (Command::RaiseHalfStep);
    CHECK (s.staves[0].measures[0].layers[0][0].notes[0].pitch.alter == 1);
    CHECK (s.displayedAccidental (0, 0, 0, 0).value_or (99) == 1);
    // next F carries the sharp and shows no accidental
    ed.perform (Command::EnterValue, 5);
    CHECK (s.staves[0].measures[0].layers[0][1].notes[0].pitch.alter == 1);
    CHECK (! s.displayedAccidental (0, 0, 1, 0).has_value());
    // enharmonic: F# -> Gb
    ed.perform (Command::Enharmonic);
    const auto p = s.staves[0].measures[0].layers[0][1].notes[0].pitch;
    CHECK (p.midi() == 66);
    CHECK (p.dia == 32 && p.alter == -1);
}

static void testChordsRestsTies()
{
    Score s = Score::makeEmpty (2);
    Editor ed (s);
    ed.setCursor ({ 0, 0, 0, 28 });
    ed.perform (Command::EnterValue, 6);
    ed.perform (Command::CursorUp);
    ed.perform (Command::CursorUp);
    ed.perform (Command::AddChordNote);
    CHECK (s.staves[0].measures[0].layers[0][0].notes.size() == 2);
    ed.perform (Command::TieNext);
    ed.perform (Command::CursorDown);
    ed.perform (Command::CursorDown);
    ed.perform (Command::EnterValue, 6);
    ed.perform (Command::CursorUp);
    ed.perform (Command::CursorUp);
    ed.perform (Command::AddChordNote);
    const auto seq = buildSequence (s);
    // the tie on the E only (crossbar on E): C plays twice, E once for a whole note
    int cCount = 0, eLen = 0;
    for (const auto& e : seq.events)
    {
        if (e.note == 60) ++cCount;
        if (e.note == 64) eLen = (int) e.length;
    }
    CHECK (cCount == 2);
    CHECK (eLen == (int) std::llround (4 * PPQ * s.playback.normalLength));

    ed.perform (Command::ToggleRest);
    CHECK (s.staves[0].measures[0].layers[0][1].rest);
}

static void testRepeats()
{
    Score s = Score::makeEmpty (5);
    s.measures[1].repeatStart = true;
    s.measures[2].repeatEnd = true;
    auto order = playbackOrder (s);
    CHECK ((order == std::vector<int> { 0, 1, 2, 1, 2, 3, 4 }));

    // first and second endings
    Score t = Score::makeEmpty (5);
    t.measures[2].endingMask = 1;
    t.measures[2].repeatEnd = true;
    t.measures[3].endingMask = 2;
    order = playbackOrder (t);
    CHECK ((order == std::vector<int> { 0, 1, 2, 0, 1, 3, 4 }));
}

static void testArticulations()
{
    Score s = Score::makeEmpty (1);
    Editor ed (s);
    ed.setCursor ({ 0, 0, 0, 28 });
    ed.perform (Command::EnterValue, 5);
    ed.perform (Command::Staccato);
    ed.perform (Command::EnterValue, 5);
    ed.perform (Command::SlurStart);
    ed.perform (Command::EnterValue, 5);
    ed.perform (Command::EnterValue, 5);
    ed.perform (Command::SlurEnd);
    const auto seq = buildSequence (s);
    CHECK (seq.events.size() == 4);
    const auto& pb = s.playback;
    CHECK (seq.events[0].length == (Tick) std::llround (PPQ * pb.staccatoLength));
    CHECK (seq.events[1].length > PPQ);                                   // legato overlap
    CHECK (seq.events[3].length == (Tick) std::llround (PPQ * pb.slurEndLength)); // lifted
    CHECK (seq.events[1].velocity > seq.events[2].velocity);
}

static void testScheduler()
{
    Score s = Score::makeEmpty (1);
    Editor ed (s);
    ed.setCursor ({ 0, 0, 0, 28 });
    for (int i = 0; i < 4; ++i) ed.perform (Command::EnterValue, 5);
    const auto seq = buildSequence (s);

    Scheduler sch;
    struct Ev { int sample; bool on; int note; };
    std::vector<Ev> evs;
    auto out = [&] (int smp, bool on, int, int note, int) { evs.push_back ({ smp, on, note }); };

    Scheduler::Block b;
    b.playing = true;
    b.beatsPerSample = 2.0 / 48000.0; // 120 bpm at 48k
    b.numSamples = 512;
    double beat = 0;
    int total = 0;
    for (int blk = 0; blk < 200; ++blk)
    {
        b.beat = beat;
        evs.clear();
        sch.process (&seq, b, out);
        for (auto& e : evs)
        {
            if (e.on)
            {
                const double at = beat + e.sample * b.beatsPerSample;
                CHECK (std::abs (at - std::round (at)) < b.beatsPerSample * 1.01);
                ++total;
            }
        }
        beat += b.numSamples * b.beatsPerSample;
    }
    CHECK (total == 4);

    // stopping sends note offs for anything sounding
    Scheduler s2;
    b.beat = 0;
    evs.clear();
    s2.process (&seq, b, out);
    b.playing = false;
    evs.clear();
    s2.process (&seq, b, out);
    CHECK (evs.size() == 1 && ! evs[0].on);
}

static void testSerialization()
{
    Project p = Project::makeDefault();
    Editor ed (p.clips[0].score);
    ed.setCursor ({ 0, 0, 0, 33 });
    ed.perform (Command::EnterValue, 4);
    ed.perform (Command::Accent);
    ed.perform (Command::RaiseHalfStep);
    p.clips[0].score.measures[0].repeatStart = true;
    p.clips[0].score.staves[0].measures[0].layers[0][0].clefBefore = Clef::Alto;
    p.clips[0].name = "Theme \"A\"";
    Clip c2;
    c2.name = "Clip 2";
    c2.score = Score::makeEmpty (2, true);
    p.clips.push_back (c2);
    p.fixIds(); // the plug-in gives every clip its id after each edit

    const auto text = p.toText();
    Project q;
    std::string err;
    CHECK (Project::fromText (text, q, &err));
    CHECK (q.clips.size() == 2);
    CHECK (q.clips[0].name == "Theme \"A\"");
    CHECK (q.clips[1].score.isGrandStaff());
    const auto& e = q.clips[0].score.staves[0].measures[0].layers[0][0];
    CHECK (e.accent && e.notes[0].pitch.alter == 1 && e.clefBefore == Clef::Alto);
    CHECK (q.toText() == text);
    CHECK (! Project::fromText ("garbage", q, &err));
}

static void testBeams()
{
    Score s = Score::makeEmpty (1);
    Editor ed (s);
    ed.setCursor ({ 0, 0, 0, 30 });
    for (int i = 0; i < 8; ++i) ed.perform (Command::EnterValue, 4);
    auto groups = beamGroups (s, 0, 0);
    CHECK (groups.size() == 4); // four pairs in 4/4
    ed.setCursor ({ 0, 0, 2, 30 });
    ed.perform (Command::BreakJoinBeam); // join entry 2 to entry 1
    groups = beamGroups (s, 0, 0);
    CHECK (groups.size() == 3);
    CHECK (groups[0].size() == 4);
}

static void testClassicMacKeys()
{
    const auto km = KeyMap::defaults();
    KeyStroke k;
    CHECK (parseKey ("alt+3", k) && km.lookup (k).command == Command::StartTuplet && km.lookup (k).arg == 3);
    CHECK (parseKey ("alt+1", k) && km.lookup (k).command == Command::TupletDialog);
    CHECK (parseKey ("alt+shift+5", k) && km.lookup (k).command == Command::EnterRestValue && km.lookup (k).arg == 5);
    CHECK (parseKey ("alt+shift+l", k) && km.lookup (k).command == Command::MoveLayers);
    CHECK (parseKey ("alt+l", k) && km.lookup (k).command == Command::AutoStem);
    {
        // the loop bracket commands: each has its key, and no key in the defaults is given twice
        for (auto [key, c] : { std::pair<const char*, Command> { "ctrl+shift+l", Command::LoopBrackets }, { "ctrl+alt+n", Command::LoopNew },
                               { "ctrl+alt+o", Command::LoopSwitch }, { "ctrl+alt+p", Command::LoopMode }, { "ctrl+alt+shift+p", Command::LoopPasses },
                               { "ctrl+alt+backspace", Command::LoopDelete } })
            CHECK (parseKey (key, k) && km.lookup (k).command == c && commandFromName (commandName (c)) == c && traitsOf (c).byWindow);
        std::istringstream lines (KeyMap::defaultText());
        std::string line;
        std::set<KeyStroke> keys;
        while (std::getline (lines, line))
            if (const auto eq = line.find (" = "); eq != std::string::npos && line[0] != '#')
                CHECK (parseKey (line.substr (0, eq), k) && keys.insert (k).second);
    }
    CHECK (parseKey ("alt+equals", k) && km.lookup (k).command == Command::TiePrevious);
    CHECK (parseKey ("'", k) && km.lookup (k).command == Command::ToggleVoice);
    CHECK (parseKey ("ctrl+alt+3", k) && km.lookup (k).command == Command::SetLayer && km.lookup (k).arg == 3);
    CHECK (parseKey ("(", k) && km.lookup (k).command == Command::SlurStart);
    CHECK (parseKey ("esc", k) && km.lookup (k).command == Command::ToggleFrame);
    CHECK (parseKey ("ctrl+v", k) && km.lookup (k).command == Command::Paste);
}

static void testLayers()
{
    Score s = Score::makeEmpty (2);
    Editor ed (s);
    ed.setCursor ({ 0, 0, 0, 35 });
    for (int i = 0; i < 4; ++i) ed.perform (Command::EnterValue, 5);
    CHECK (ed.cursor().measure == 1);
    ed.setCursor ({ 0, 0, 0, 30 });
    ed.perform (Command::ToggleVoice);
    CHECK (ed.cursor().layer == 1);
    ed.perform (Command::EnterValue, 6);
    ed.perform (Command::EnterValue, 6);
    CHECK (s.staves[0].measures[0].layers[1].size() == 2);
    CHECK (s.staves[0].measures[0].layers[0].size() == 4);
    CHECK (layerStemRule (s.staves[0].measures[0], 0) == 1);
    CHECK (layerStemRule (s.staves[0].measures[0], 1) == -1);
    // both layers play
    const auto seq = buildSequence (s);
    CHECK (seq.events.size() == 6);
    // the frame: closed, entry keys do nothing
    ed.perform (Command::ToggleFrame);
    CHECK (! ed.frameActive());
    CHECK (! ed.perform (Command::EnterValue, 5));
    ed.perform (Command::ToggleFrame);
    CHECK (ed.frameActive());
}

static void testCopyPaste()
{
    Score s = Score::makeEmpty (4);
    Editor ed (s);
    ed.setCursor ({ 0, 0, 0, 30 });
    for (int i = 0; i < 4; ++i)
    {
        ed.perform (Command::EnterValue, 5);
        ed.perform (Command::CursorUp);
    }
    ed.setCursor ({ 0, 0, 0, 30 });
    ed.perform (Command::SelectMeasure);
    CHECK (ed.selection().active);
    ed.perform (Command::Copy);
    CHECK (! Editor::clipboard().empty());
    ed.setCursor ({ 0, 2, 0, 30 });
    ed.perform (Command::Paste);
    CHECK (s.staves[0].measures[2].layers[0].size() == 4);
    CHECK (s.staves[0].measures[2].layers[0][3].notes[0].pitch.dia == 33);
    CHECK (s.contentLength (0, 3) == 0);
    // paste over existing music replaces it
    ed.setCursor ({ 0, 0, 2, 30 });
    ed.perform (Command::Paste);
    CHECK (s.contentLength (0, 0) == 4 * PPQ);
    CHECK (s.staves[0].measures[0].layers[0][2].notes[0].pitch.dia == 30);
    CHECK (s.staves[0].measures[1].layers[0].size() >= 2);
    // clear leaves rests
    ed.setCursor ({ 0, 2, 0, 30 });
    ed.perform (Command::SelectMeasure);
    ed.perform (Command::ClearToRest);
    CHECK (s.staves[0].measures[2].layers[0].size() == 4 && s.staves[0].measures[2].layers[0][0].rest);
    // back delete on a selection closes the gap in the measure (a whole rest fills it)
    ed.perform (Command::DeleteEntry);
    CHECK (s.staves[0].measures[2].layers[0].size() == 1 && s.staves[0].measures[2].layers[0][0].rest
           && s.staves[0].measures[2].layers[0][0].value == 7);
}

static void testDynamics()
{
    Score s = Score::makeEmpty (2);
    Editor ed (s);
    ed.setCursor ({ 0, 0, 0, 30 });
    ed.perform (Command::EnterValue, 5);
    ed.perform (Command::SetDynamic, 3); // pp
    ed.perform (Command::EnterValue, 5);
    ed.perform (Command::EnterValue, 5);
    ed.perform (Command::SetDynamic, 7); // f
    ed.perform (Command::EnterValue, 5);
    auto v = computeVelocities (s);
    CHECK (v[0][0][0][0] == s.playback.dynamicVelocity[2]);
    CHECK (v[0][0][0][1] == s.playback.dynamicVelocity[2]);
    CHECK (v[0][0][0][2] == s.playback.dynamicVelocity[6]);
    CHECK (v[0][0][0][3] == s.playback.dynamicVelocity[6]);
    s.staves[0].measures[0].layers[0][1].velocity = 101;
    v = computeVelocities (s);
    CHECK (v[0][0][0][1] == 101);
    const auto seq = buildSequence (s);
    CHECK (seq.events[1].velocity == 101);
}

static void testLayerSerializationAndXml()
{
    Project p = Project::makeDefault();
    auto& sc = p.clips[0].score;
    sc.setGrandStaff (true);
    Editor ed (sc);
    ed.setCursor ({ 0, 0, 0, 30 });
    ed.perform (Command::StartTuplet, 3);
    for (int i = 0; i < 3; ++i) ed.perform (Command::EnterValue, 4);
    ed.perform (Command::SetDynamic, 6);
    ed.perform (Command::EnterValue, 6);
    ed.perform (Command::SetLayer, 2);
    ed.perform (Command::EnterValue, 7);
    p.audition = false;
    p.colourNumber = 7;
    p.selectNumber = 19;
    p.playheadNumber = 4;
    p.loopNumber = 11;
    Project q;
    CHECK (Project::fromText (p.toText(), q));
    CHECK (! q.audition && q.colourNumber == 7 && q.selectNumber == 19);
    CHECK (q.playheadNumber == 4 && q.loopNumber == 11);
    {
        // a project saved before the playhead and loop bracket had colours of their own: both automatic
        auto old = p.toText();
        const std::string now = "staffpaper-project 10", then = "staffpaper-project 9", with = "colours 7 19 4 11", without = "colours 7 19";
        const auto a = old.find (now), b = old.find (with);
        CHECK (a != std::string::npos && b != std::string::npos);
        if (a != std::string::npos && b != std::string::npos)
        {
            old.replace (b, with.size(), without);
            old.replace (a, now.size(), then);
            for (size_t at = old.find ("clipplay"); at != std::string::npos; at = old.find ("clipplay", at + 1))
                old.erase (old.find ('\n', at) - 6, 6); // (and no custom loops: " 2 0 0")
            Project o;
            CHECK (Project::fromText (old, o));
            CHECK (o.colourNumber == 7 && o.selectNumber == 19 && o.playheadNumber == 0 && o.loopNumber == 0);
        }
    }
    CHECK (q.clips[0].score.staves[0].measures[0].layers[1].size() == 1);
    CHECK (q.clips[0].score.staves[0].measures[0].layers[0][2].dynamic == Dynamic::mf);
    const auto xml = toMusicXml (sc, "Test", "test");
    CHECK (xml.find ("<staves>2</staves>") != std::string::npos);
    CHECK (xml.find ("<actual-notes>3</actual-notes>") != std::string::npos);
    CHECK (xml.find ("<dynamics><mf/></dynamics>") != std::string::npos);
    CHECK (xml.find ("<voice>2</voice>") != std::string::npos);
    CHECK (xml.find ("<backup>") != std::string::npos);
    // tags balance (cheap well-formedness check)
    int open = 0;
    for (size_t i = 0; i + 1 < xml.size(); ++i)
        if (xml[i] == '<' && xml[i + 1] != '?' && xml[i + 1] != '!')
        {
            const auto close = xml.find ('>', i);
            const bool selfClosing = xml[close - 1] == '/';
            if (xml[i + 1] == '/') --open;
            else if (! selfClosing) ++open;
        }
    CHECK (open == 0);
}

static void testGrandStaffSplitAndMove()
{
    Score s = Score::makeEmpty (2);
    Editor ed (s);
    // C4 (dia 28), B3 (27), then a chord E3+G4, then A5
    ed.setCursor ({ 0, 0, 0, 28 });
    ed.perform (Command::EnterValue, 5);
    ed.setCursor ({ 0, 0, 1, 27 });
    ed.perform (Command::EnterValue, 5);
    ed.setCursor ({ 0, 0, 2, 23 });
    ed.perform (Command::EnterValue, 5);
    ed.setCursor ({ 0, 0, 2, 32 });
    ed.perform (Command::AddChordNote);
    ed.setCursor ({ 0, 0, 3, 40 });
    ed.perform (Command::EnterValue, 5);
    CHECK (s.staves[0].measures[0].layers[0].size() == 4);

    CHECK (ed.perform (Command::GrandStaff));
    CHECK (s.isGrandStaff());
    const auto& top = s.staves[0].measures[0].layers[0];
    const auto& bot = s.staves[1].measures[0].layers[0];
    CHECK (top.size() == 4 && bot.size() == 4);
    CHECK (! top[0].rest && top[0].notes[0].pitch.dia == 28); // middle C stays up top
    CHECK (top[1].rest && ! bot[1].rest && bot[1].notes[0].pitch.dia == 27);
    CHECK (top[2].notes.size() == 1 && top[2].notes[0].pitch.dia == 32);
    CHECK (bot[2].notes.size() == 1 && bot[2].notes[0].pitch.dia == 23);
    CHECK (bot[0].rest && bot[3].rest);
    CHECK (s.staves[1].clef == Clef::Bass);
    // playback is unchanged: 5 notes
    CHECK (buildSequence (s).events.size() == 5);

    // move the high A down to the lower staff, then back up
    ed.setCursor ({ 0, 0, 3, 40 });
    CHECK (ed.perform (Command::MoveToStaffBelow));
    CHECK (s.staves[0].measures[0].layers[0][3].rest);
    CHECK (! s.staves[1].measures[0].layers[0][3].rest);
    CHECK (s.staves[1].measures[0].layers[0][3].notes[0].pitch.dia == 40);
    CHECK (buildSequence (s).events.size() == 5);
    ed.setCursor ({ 1, 0, 3, 40 });
    CHECK (ed.perform (Command::MoveToStaffAbove));
    CHECK (! s.staves[0].measures[0].layers[0][3].rest);
    CHECK (! ed.perform (Command::MoveToStaffAbove)); // no staff above the top

    // a note whose rhythm doesn't match goes into another layer
    ed.setCursor ({ 0, 1, 0, 35 });
    ed.perform (Command::EnterValue, 4); // eighth
    ed.setCursor ({ 1, 1, 0, 20 });
    ed.perform (Command::EnterValue, 6); // half
    ed.setCursor ({ 0, 1, 0, 35 });
    CHECK (ed.perform (Command::MoveToStaffBelow));
    const auto& m1 = s.staves[1].measures[1];
    CHECK (m1.layers[0].size() >= 1 && m1.layers[0][0].value == 6);
    CHECK (! m1.layers[1].empty() && m1.layers[1][0].notes[0].pitch.dia == 35);

    // back to one staff: nothing is lost
    const auto before = buildSequence (s).events.size();
    CHECK (ed.perform (Command::GrandStaff));
    CHECK (! s.isGrandStaff());
    CHECK (buildSequence (s).events.size() == before);

    // clefs at the insertion bar
    ed.setCursor ({ 0, 0, 0, 30 });
    CHECK (ed.perform (Command::SetClef, 3));
    CHECK (s.staves[0].clef == Clef::Alto);
    ed.setCursor ({ 0, 0, 2, 30 });
    ed.perform (Command::SetClef, 2);
    CHECK (s.staves[0].measures[0].layers[0][2].clefBefore == Clef::Bass);
    ed.setCursor ({ 0, 1, 0, 30 });
    ed.perform (Command::SetClef, 1);
    CHECK (s.staves[0].measures[1].clefChange == Clef::Treble);
}

static void testGrandStaffClefs()
{
    Score s = Score::makeEmpty (3, true);
    Editor ed (s);
    // a note on the lower staff, then give that staff a treble clef: the note still sounds the same
    ed.setCursor ({ 1, 0, 0, 24 });
    ed.perform (Command::EnterValue, 5);
    const auto before = buildSequence (s).events;
    ed.setCursor ({ 1, 0, 0, 24 });
    CHECK (ed.perform (Command::SetClef, 1));
    CHECK (s.staves[1].clef == Clef::Treble && s.staves[0].clef == Clef::Treble);
    CHECK (buildSequence (s).events.size() == before.size());
    CHECK (s.staves[1].measures[0].layers[0][0].notes[0].pitch.dia == 24);
    // the upper staff can be a bass clef too, and each staff keeps its own changes
    ed.setCursor ({ 0, 0, 0, 30 });
    CHECK (ed.perform (Command::SetClef, 2));
    CHECK (s.staves[0].clef == Clef::Bass && s.staves[1].clef == Clef::Treble);
    ed.setCursor ({ 1, 1, 0, 24 });
    CHECK (ed.perform (Command::SetClef, 3));
    CHECK (s.staves[1].measures[1].clefChange == Clef::Alto && ! s.staves[0].measures[1].clefChange);
    // a clef picked on the staff is changed in place
    CHECK (ed.setClefAt (1, 0, 1, -1, Clef::Tenor));
    CHECK (s.staves[1].measures[1].clefChange == Clef::Tenor);
    CHECK (ed.setClefAt (1, 0, 0, -1, Clef::Bass));
    CHECK (s.staves[1].clef == Clef::Bass);
    // with a selection over both staves, both get the clef where it starts
    ed.setSelection ({ true, 0, 1, s.measureStart (2), s.measureStart (3) });
    CHECK (ed.perform (Command::SetClef, 1));
    CHECK (s.staves[0].measures[2].clefChange == Clef::Treble && s.staves[1].measures[2].clefChange == Clef::Treble);
    // with the lower staff selected only the lower staff changes
    ed.setSelection ({ true, 1, 1, s.measureStart (2), s.measureStart (3) });
    CHECK (ed.perform (Command::SetClef, 2));
    CHECK (s.staves[0].measures[2].clefChange == Clef::Treble && s.staves[1].measures[2].clefChange == Clef::Bass);
}

static void testGrandStaffOffAndOn()
{
    Score s = Score::makeEmpty (2, true);
    Editor ed (s);
    ed.setCursor ({ 0, 0, 0, 30 });
    for (int i = 0; i < 4; ++i) ed.perform (Command::EnterValue, 5);
    ed.setCursor ({ 1, 0, 0, 30 }); // the same pitch below: a unison, kept as its own part
    ed.perform (Command::EnterValue, 7);
    ed.setCursor ({ 1, 0, 0, 30 });
    ed.perform (Command::SetClef, 1);
    ed.setCursor ({ 1, 1, 0, 30 });
    ed.perform (Command::SetClef, 3);
    const auto played = buildSequence (s).events.size();
    CHECK (ed.perform (Command::GrandStaff));
    CHECK (! s.isGrandStaff());
    // the lower staff's whole note sits in its own layer, not merged into the quarter notes
    CHECK (s.staves[0].measures[0].layers[0].size() == 4 && s.staves[0].measures[0].layers[0][0].notes.size() == 1);
    CHECK (s.staves[0].measures[0].layers[1].size() == 1 && s.staves[0].measures[0].layers[1][0].value == 7);
    CHECK (buildSequence (s).events.size() == played);
    // and back: each staff as it was, clefs too
    CHECK (ed.perform (Command::GrandStaff));
    CHECK (s.isGrandStaff());
    CHECK (s.staves[0].measures[0].layers[0].size() == 4 && s.staves[0].measures[0].layers[1].empty());
    CHECK (s.staves[1].measures[0].layers[0].size() == 1 && s.staves[1].measures[0].layers[0][0].notes[0].pitch.dia == 30);
    CHECK (s.staves[1].clef == Clef::Treble && s.staves[1].measures[1].clefChange == Clef::Alto);
    CHECK (buildSequence (s).events.size() == played);
}

static void testChordAndDeleteKeys()
{
    Score s = Score::makeEmpty (2);
    Editor ed (s);
    auto km = KeyMap::defaults();
    ed.setCursor ({ 0, 0, 0, 30 });
    for (int i = 0; i < 4; ++i) ed.perform (Command::EnterValue, 5);
    // go back onto the second note and add a tone with Enter
    ed.setCursor ({ 0, 0, 1, 34 });
    CHECK (ed.perform (km.lookup ({ KeyEnter, 0 })));
    CHECK (s.staves[0].measures[0].layers[0][1].notes.size() == 2);
    // forward delete: the note becomes a rest, nothing moves
    ed.setCursor ({ 0, 0, 2, 30 });
    CHECK (km.lookup ({ KeyDelete, 0 }).command == Command::ClearToRest);
    CHECK (ed.perform (km.lookup ({ KeyDelete, 0 })));
    CHECK (s.staves[0].measures[0].layers[0].size() == 4);
    CHECK (s.staves[0].measures[0].layers[0][2].rest);
    // back delete: the note goes and the rest of the measure moves left
    ed.setCursor ({ 0, 0, 0, 30 });
    CHECK (km.lookup ({ KeyBackspace, 0 }).command == Command::DeleteEntry);
    CHECK (ed.perform (km.lookup ({ KeyBackspace, 0 })));
    CHECK (s.staves[0].measures[0].layers[0].size() == 3);
    CHECK (s.staves[0].measures[0].layers[0][0].notes.size() == 2);
}

static void testFillOnLeave()
{
    Score s = Score::makeEmpty (3);
    Editor ed (s);
    ed.fillOnLeave = true;
    ed.setCursor ({ 0, 0, 0, 30 });
    ed.perform (Command::EnterValue, 5);
    ed.perform (Command::EnterValue, 4); // a quarter and an eighth: 1.5 beats
    CHECK (s.staves[0].measures[0].layers[0].size() == 2); // still writing here: nothing added
    ed.perform (Command::NextMeasure);
    const auto& m0 = s.staves[0].measures[0].layers[0];
    CHECK (s.contentLength (0, 0) == s.measureCapacity (0));
    CHECK (m0.size() == 4 && m0[2].rest && m0[2].value == 4 && m0[3].rest && m0[3].value == 6); // eighth rest, half rest
    // an empty measure you only pass through stays empty
    ed.perform (Command::NextMeasure);
    CHECK (s.staves[0].measures[1].layers[0].empty());
    // closing the frame counts as leaving
    ed.setCursor ({ 0, 2, 0, 30 });
    ed.perform (Command::EnterValue, 6);
    ed.setFrameActive (false);
    CHECK (s.contentLength (0, 2) == s.measureCapacity (2));
    // undo takes the rests back with the note
    ed.perform (Command::Undo);
    CHECK (s.staves[0].measures[2].layers[0].empty());
}

static void testOverflowChoices()
{
    using O = Editor::Overflow;
    auto setup = [] (Score& s, Editor& ed, bool& asked) {
        ed.onOverflow = [&asked] { asked = true; };
        ed.setCursor ({ 0, 0, 0, 30 });
        for (int i = 0; i < 3; ++i) ed.perform (Command::EnterValue, 5);
        ed.setCursor ({ 0, 1, 0, 32 });
        ed.perform (Command::EnterValue, 6); // a half note in measure 2
        ed.setCursor ({ 0, 0, 3, 34 });
        ed.perform (Command::EnterValue, 6); // a half note on beat 4: one beat too many
        (void) s;
    };
    {
        Score s = Score::makeEmpty (3);
        Editor ed (s);
        bool asked = false;
        setup (s, ed, asked);
        CHECK (asked && ed.overflowPending());
        CHECK (! ed.perform (Command::EnterValue, 5)); // waits for the answer
        CHECK (ed.fittingMeter() && ed.fittingMeter()->num == 5 && ed.fittingMeter()->den == 4);
        asked = false;
        ed.resolveOverflow (O::Tie);
        CHECK (! ed.overflowPending() && ! asked);
        CHECK (s.contentLength (0, 0) == s.measureCapacity (0));
        const auto& m1 = s.staves[0].measures[1].layers[0];
        CHECK (m1[0].value == 5 && m1[0].notes[0].pitch.dia == 34); // the tied quarter starts the next measure
        CHECK (m1[1].notes[0].pitch.dia == 32);                    // and the half note moved along inside it
        CHECK (s.contentLength (0, 1) == 3 * PPQ);
        CHECK (s.staves[0].measures[2].layers[0].empty());          // nothing further on moved
        CHECK (ed.cursor().measure == 1);
    }
    {
        // the next measure is full already: it overflows in turn, and we are asked about that one
        Score s = Score::makeEmpty (3);
        Editor ed (s);
        bool asked = false;
        ed.onOverflow = [&asked] { asked = true; };
        ed.setCursor ({ 0, 1, 0, 32 });
        for (int i = 0; i < 4; ++i) ed.perform (Command::EnterValue, 5);
        ed.setCursor ({ 0, 0, 0, 30 });
        for (int i = 0; i < 3; ++i) ed.perform (Command::EnterValue, 5);
        ed.perform (Command::EnterValue, 6);
        CHECK (asked && ed.overflowMeasure() == 0);
        asked = false;
        ed.resolveOverflow (O::Tie);
        CHECK (asked && ed.overflowMeasure() == 1);
        ed.resolveOverflow (O::Leave);
        CHECK (! ed.overflowPending());
        CHECK (s.contentLength (0, 1) == 5 * PPQ);
    }
    {
        // a meter of your own: too small asks again, a big enough one settles it
        Score s = Score::makeEmpty (3);
        Editor ed (s);
        bool asked = false;
        setup (s, ed, asked);
        asked = false;
        ed.resolveOverflowWithMeter ({ 3, 4 });
        CHECK (asked && ed.overflowMeasure() == 0);
        ed.resolveOverflowWithMeter ({ 6, 4 });
        CHECK (! ed.overflowPending());
        CHECK (s.timeSigAt (0) == (TimeSig { 6, 4 }));
        CHECK (s.timeSigAt (1) == (TimeSig { 4, 4 }));
    }
    {
        // writing on past the end of a full last measure starts a new measure
        Score s = Score::makeEmpty (1);
        Editor ed (s);
        bool asked = false;
        ed.onOverflow = [&asked] { asked = true; };
        ed.setCursor ({ 0, 0, 0, 30 });
        for (int i = 0; i < 6; ++i) ed.perform (Command::EnterValue, 5);
        CHECK (! asked);
        CHECK (s.numMeasures() == 2);
        CHECK (s.staves[0].measures[1].layers[0].size() == 2);
        for (int i = 0; i < 4; ++i) ed.perform (Command::NextEntry);
        CHECK (s.numMeasures() >= 3); // Right past the end adds measures too
    }
    {
        Score s = Score::makeEmpty (3);
        Editor ed (s);
        bool asked = false;
        setup (s, ed, asked);
        ed.resolveOverflow (O::Push);
        CHECK (s.staves[0].measures[1].layers[0][0].notes[0].pitch.dia == 34);
        CHECK (s.staves[0].measures[1].layers[0][1].notes[0].pitch.dia == 32); // pushed along
    }
    {
        Score s = Score::makeEmpty (3);
        Editor ed (s);
        bool asked = false;
        setup (s, ed, asked);
        ed.resolveOverflow (O::Meter);
        CHECK (s.timeSigAt (0) == (TimeSig { 5, 4 }));
        CHECK (s.timeSigAt (1) == (TimeSig { 4, 4 }));
        CHECK (s.staves[0].measures[0].layers[0].size() == 4);
    }
    {
        Score s = Score::makeEmpty (3);
        Editor ed (s);
        bool asked = false;
        setup (s, ed, asked);
        ed.resolveOverflow (O::Ask); // cancel
        CHECK (s.staves[0].measures[0].layers[0].size() == 3);
        CHECK (! ed.overflowPending());
    }
    {
        Score s = Score::makeEmpty (3);
        Editor ed (s);
        bool asked = false;
        ed.overflowPolicy = O::Leave;
        setup (s, ed, asked);
        CHECK (! asked);
        CHECK (s.contentLength (0, 0) > s.measureCapacity (0));
    }
}

static void testOctaveLines()
{
    Score s = Score::makeEmpty (2);
    Editor ed (s);
    ed.setCursor ({ 0, 0, 0, 30 });
    ed.perform (Command::EnterValue, 5); // E4: on the staff
    ed.setCursor ({ 0, 0, 1, 50 });       // G7: far above
    ed.perform (Command::EnterValue, 5);
    ed.setCursor ({ 0, 0, 2, 49 });
    ed.perform (Command::EnterValue, 5);
    ed.setCursor ({ 0, 0, 3, 31 });
    ed.perform (Command::EnterValue, 5);
    auto spans = octaveSpans (s, 0, 0);
    CHECK (spans.size() == 1 && spans[0].shift == 1 && ! spans[0].manual);
    CHECK (spans[0].i0 == 1 && spans[0].i1 == 2);
    CHECK (octaveShifts (s, 0, 0)[0][1] == 1 && octaveShifts (s, 0, 0)[0][0] == 0);
    // the notes still sound where they are
    CHECK (s.staves[0].measures[0].layers[0][1].notes[0].pitch.dia == 50);

    // delete it: concert pitch, and it doesn't come back
    CHECK (ed.removeOctaveLine (0, 0, spans[0]));
    CHECK (octaveSpans (s, 0, 0).empty());
    CHECK (s.staves[0].measures[0].layers[0][1].noAutoOctave);

    // put one by hand over all four, then reshape it to the last two
    ed.perform (Command::SelectAll);
    CHECK (ed.perform (Command::OctaveLine, 1));
    spans = octaveSpans (s, 0, 0);
    CHECK (spans.size() == 1 && spans[0].manual && spans[0].i0 == 0 && spans[0].i1 == 3);
    CHECK (ed.reshapeOctaveLine (0, 0, spans[0], 0, 2, 0, 3));
    spans = octaveSpans (s, 0, 0);
    CHECK (spans.size() == 1 && spans[0].manual && spans[0].i0 == 2 && spans[0].i1 == 3);

    // kept in the saved clip
    Score back;
    CHECK (scoreFromText (scoreToText (s), back));
    const auto again = octaveSpans (back, 0, 0);
    CHECK (again.size() == 1 && again[0].manual && again[0].i0 == 2 && again[0].i1 == 3);
    CHECK (back.staves[0].measures[0].layers[0][1].noAutoOctave);

    // the velocity lane's spread is kept with the clip too
    s.velocitySpread = 437;
    CHECK (scoreFromText (scoreToText (s), back));
    CHECK (back.velocitySpread == 437);
}

static void testDynamicsSetStartingVelocity()
{
    Score s = Score::makeEmpty (2);
    Editor ed (s);
    ed.setCursor ({ 0, 0, 0, 30 });
    for (int i = 0; i < 4; ++i) ed.perform (Command::EnterValue, 5);
    auto& es = s.staves[0].measures[0].layers[0];
    es[2].velocity = 101; // hand-set in the lane
    ed.setCursor ({ 0, 0, 1, 30 });
    ed.perform (Command::SetDynamic, 4); // p from the second note
    CHECK (es[2].velocity == 0);         // follows the new dynamic again
    auto v = computeVelocities (s);
    CHECK (v[0][0][0][2] == s.playback.dynamicVelocity[3]);
    es[3].velocity = 33; // and can still be changed afterwards
    v = computeVelocities (s);
    CHECK (v[0][0][0][3] == 33);
    CHECK (v[0][0][0][0] == s.playback.velocity); // before the mark: unchanged

    // dynamics belong to notes: not on a rest, and they move on when their note becomes a rest
    ed.setCursor ({ 0, 0, 1, 30 });
    ed.perform (Command::ClearToRest);
    CHECK (! es[1].dynamic && es[2].dynamic && *es[2].dynamic == Dynamic::p);
    ed.setCursor ({ 0, 0, 1, 30 });
    CHECK (! ed.perform (Command::SetDynamic, 8));
    CHECK (! es[1].dynamic);
}


static void testMidiImport()
{
    // a played melody: slightly early and late notes snap to 16ths, bar lines get ties
    std::vector<ImportNote> in {
        { 0, 950, 60, 90 },              // C4 quarter
        { PPQ + 10, PPQ / 2 - 20, 62, 70 }, // D4 eighth, a little late
        { PPQ * 3 / 2 - 15, PPQ / 2, 64, 70 },
        { PPQ * 3, PPQ * 2, 67, 100 },   // G4 over the bar line: tied
    };
    Score s = scoreFromMidiNotes (in);
    CHECK (s.staves.size() == 1);
    CHECK (s.numMeasures() == 2);
    const auto& m0 = s.staves[0].measures[0].layers[0];
    CHECK (m0.size() == 5); // C, D, E, rest, G (tied)
    CHECK (m0[0].value == 5 && m0[0].notes[0].pitch.midi() == 60 && m0[0].velocity == 90);
    CHECK (m0[1].value == 4 && m0[1].notes[0].pitch.midi() == 62);
    CHECK (m0[3].rest && m0[3].value == 5);
    CHECK (m0[4].notes[0].pitch.midi() == 67 && m0[4].notes[0].tieToNext);
    const auto& m1 = s.staves[0].measures[1].layers[0];
    CHECK (! m1.empty() && m1[0].value == 5 && ! m1[0].notes[0].tieToNext);
    CHECK (s.contentLength (0, 0, 0) == s.measureCapacity (0));
    CHECK (s.contentLength (0, 1, 0) == s.measureCapacity (1));

    // and it plays back as it was played (quantized)
    const auto seq = buildSequence (s);
    int gNotes = 0;
    for (const auto& e : seq.events) if (e.note == 67) ++gNotes;
    CHECK (gNotes == 1); // the tie joins the two halves

    // chords, a second voice, a grand staff, a meter from the file
    std::vector<ImportNote> piano {
        { 0, PPQ * 3, 48, 60 }, { 0, PPQ * 3, 55, 60 },              // left hand: dotted half
        { 0, PPQ, 72, 80 }, { 0, PPQ, 76, 80 },                       // right hand chord
        { PPQ, PPQ, 74, 80 }, { PPQ * 2, PPQ, 72, 80 },
        { PPQ * 3 / 2, PPQ / 2, 60, 50 },                             // a short note under the held bass
    };
    ImportOptions o;
    o.meters = { { 0, { 3, 4 } } };
    Score p = scoreFromMidiNotes (piano, o);
    CHECK (p.isGrandStaff());
    CHECK (p.timeSig == (TimeSig { 3, 4 }));
    CHECK (p.numMeasures() == 1);
    const auto& rh = p.staves[0].measures[0].layers[0];
    CHECK (rh.size() == 3 && rh[0].notes.size() == 2);
    const auto& lh0 = p.staves[1].measures[0].layers[0];
    CHECK (lh0.size() == 1 && lh0[0].value == 6 && lh0[0].dots == 1 && lh0[0].notes.size() == 2);
    // middle C goes to the upper staff (split at middle C), so the right hand gets a second layer
    CHECK (! p.staves[0].measures[0].layers[1].empty());

    // detached playing reads as full values; a real gap stays a rest
    Score d = scoreFromMidiNotes ({ { 0, PPQ * 6 / 10, 60, 80 }, { PPQ, PPQ * 7 / 10, 62, 80 }, { PPQ * 2, PPQ / 4, 64, 80 } });
    const auto& de = d.staves[0].measures[0].layers[0];
    CHECK (de.size() >= 3 && de[0].value == 5 && de[1].value == 5 && de[2].value == 3 && de[3].rest);

    // a held bass let go early, with other notes moving above it
    Score hb = scoreFromMidiNotes ({ { 0, PPQ * 24 / 10, 48, 70 }, { PPQ, PPQ, 64, 60 }, { PPQ * 2, PPQ, 64, 60 }, { PPQ * 3, PPQ, 48, 70 } },
                                   [] { ImportOptions o; o.meters = { { 0, { 3, 4 } } }; return o; }());
    CHECK (hb.staves[0].measures[0].layers[0].size() >= 1);
    {
        bool dottedHalf = false;
        for (int l = 0; l < kLayers; ++l)
            for (const auto& e : hb.staves[0].measures[0].layers[(size_t) l])
                if (! e.rest && e.notes[0].pitch.midi() == 48 && e.value == 6 && e.dots == 1 && ! e.notes[0].tieToNext) dottedHalf = true;
        CHECK (dottedHalf);
    }

    // very high notes: octave lines come by themselves
    std::vector<ImportNote> high;
    for (int i = 0; i < 4; ++i) high.push_back ({ i * PPQ, PPQ, 96 + i, 80 });
    Score h = scoreFromMidiNotes (high);
    CHECK (! octaveSpans (h, 0, 0).empty() && octaveSpans (h, 0, 0)[0].shift >= 1);

    // octave lines go into MusicXML; the notes keep their sounding pitch
    {
        const auto xml = toMusicXml (h, "t", "x");
        CHECK (xml.find ("<octave-shift type=\"down\" size=\"") != std::string::npos);
        CHECK (xml.find ("<octave-shift type=\"stop\"") != std::string::npos);
        CHECK (xml.find ("<octave>7</octave>") != std::string::npos); // C7 stays C7
    }

    // triplet eighths, played a little loosely, become a 3:2 group; the next beat stays straight
    {
        const Tick third = PPQ / 3;
        Score tr = scoreFromMidiNotes ({ { 0, third, 60, 80 }, { third + 12, third, 62, 80 }, { 2 * third - 9, third, 64, 80 },
                                         { PPQ, PPQ / 2, 65, 80 }, { PPQ * 3 / 2, PPQ / 2, 67, 80 }, { PPQ * 2, PPQ * 2, 69, 80 } });
        const auto& te = tr.staves[0].measures[0].layers[0];
        CHECK (te.size() == 6);
        CHECK (te[0].tuplet.active() && te[0].tupletStart && te[0].value == 4 && te[0].duration() == third);
        CHECK (te[1].tuplet.active() && ! te[1].tupletStart && te[2].tuplet.active());
        CHECK (! te[3].tuplet.active() && te[3].value == 4);
        CHECK (tr.contentLength (0, 0, 0) == tr.measureCapacity (0));
    }
    // swing: long-short eighths read as triplet quarter + triplet eighth
    {
        std::vector<ImportNote> sw;
        for (int b = 0; b < 4; ++b)
        {
            sw.push_back ({ b * PPQ, PPQ * 2 / 3 - 30, 72, 80 });
            sw.push_back ({ b * PPQ + PPQ * 2 / 3 + 10, PPQ / 3 - 40, 74, 80 });
        }
        Score sc = scoreFromMidiNotes (sw);
        const auto& se = sc.staves[0].measures[0].layers[0];
        CHECK (se.size() == 8);
        CHECK (se[0].tuplet.active() && se[0].tupletStart && se[0].value == 5 && se[1].value == 4 && ! se[1].tupletStart);
        CHECK (sc.contentLength (0, 0, 0) == sc.measureCapacity (0));
    }
    // straight 16ths stay straight
    {
        std::vector<ImportNote> st16;
        for (int i = 0; i < 8; ++i) st16.push_back ({ i * PPQ / 4 + (i % 2 ? 15 : -10), PPQ / 4, 60 + i, 80 });
        Score s16 = scoreFromMidiNotes (st16);
        for (const auto& e : s16.staves[0].measures[0].layers[0]) CHECK (! e.tuplet.active());
    }

    // 6/8 groups in dotted quarters
    ImportOptions six;
    six.meters = { { 0, { 6, 8 } } };
    Score c = scoreFromMidiNotes ({ { 0, PPQ * 3 / 2, 67, 80 }, { PPQ * 3 / 2, PPQ / 2, 69, 80 }, { PPQ * 2, PPQ, 71, 80 } }, six);
    const auto& ce = c.staves[0].measures[0].layers[0];
    CHECK (ce.size() == 3 && ce[0].value == 5 && ce[0].dots == 1 && ce[2].value == 5 && ce[2].dots == 0);
}


static void testDeleteMusic()
{
    using D = Editor::DeleteMode;
    // two measures of quarters: C D E F | G A B C
    auto setup = [] (Score& s, Editor& ed) {
        s = Score::makeEmpty (3);
        ed.setCursor ({ 0, 0, 0, 28 });
        for (int d : { 28, 29, 30, 31, 32, 33, 34, 35 })
        {
            auto c = ed.cursor();
            c.dia = d;
            ed.setCursor (c);
            ed.perform (Command::EnterValue, 5);
        }
    };
    auto dia = [] (const Score& s, int m, int i) { const auto& e = s.staves[0].measures[(size_t) m].layers[0][(size_t) i]; return e.rest ? -1 : e.notes[0].pitch.dia; };
    {
        Score s;
        Editor ed (s);
        setup (s, ed);
        ed.setCursor ({ 0, 0, 1, 30 });
        CHECK (ed.deleteMusic (D::Rests));
        CHECK (s.staves[0].measures[0].layers[0].size() == 4 && dia (s, 0, 1) == -1 && dia (s, 0, 2) == 30);
    }
    {
        Score s;
        Editor ed (s);
        setup (s, ed);
        ed.setCursor ({ 0, 0, 1, 30 });
        CHECK (ed.deleteMusic (D::CloseMeasure));
        // C E F and a quarter rest at the end; the next measure is untouched
        CHECK (dia (s, 0, 0) == 28 && dia (s, 0, 1) == 30 && dia (s, 0, 2) == 31 && dia (s, 0, 3) == -1);
        CHECK (s.contentLength (0, 0) == 4 * PPQ && dia (s, 1, 0) == 32);
    }
    {
        Score s;
        Editor ed (s);
        setup (s, ed);
        ed.setCursor ({ 0, 0, 0, 30 });
        CHECK (ed.deleteMusic (D::CloseClip));
        // D E F G | A B C and a quarter rest; the measure after stays empty
        CHECK (dia (s, 0, 0) == 29 && dia (s, 0, 3) == 32 && dia (s, 1, 0) == 33 && dia (s, 1, 2) == 35 && dia (s, 1, 3) == -1);
        CHECK (s.staves[0].measures[2].layers[0].empty());
        ed.perform (Command::Undo);
        CHECK (dia (s, 0, 0) == 28);
    }
    {
        // an eighth taken out of a whole clip: the music after moves half a beat, tied over the barline
        Score s;
        Editor ed (s);
        setup (s, ed);
        ed.setSelection ({ true, 0, 0, PPQ, 2 * PPQ });
        CHECK (ed.deleteMusic (D::CloseClip));
        CHECK (dia (s, 0, 1) == 30 && dia (s, 0, 3) == 32 && dia (s, 1, 0) == 33);
        CHECK (s.contentLength (0, 0) == 4 * PPQ && s.contentLength (0, 1) == 4 * PPQ);
        CHECK (! ed.selection().active);
    }
    {
        // the box: Ask calls back; the key commands don't ask
        Score s;
        Editor ed (s);
        setup (s, ed);
        bool asked = false;
        ed.onDeleteAsk = [&] { asked = true; };
        ed.setCursor ({ 0, 0, 1, 30 });
        CHECK (ed.perform (Command::DeleteMusic) && asked && dia (s, 0, 1) == 29);
        ed.deletePolicy = D::CloseMeasure;
        asked = false;
        CHECK (ed.perform (Command::DeleteMusic) && ! asked && dia (s, 0, 1) == 30);
    }
    {
        // a tie into deleted music goes; a slur starting in it moves to the next note
        Score s;
        Editor ed (s);
        setup (s, ed);
        auto& m0 = s.staves[0].measures[0].layers[0];
        m0[0].notes[0].tieToNext = true;
        m0[1].slurStart = true;
        m0[3].slurEnd = true;
        ed.setCursor ({ 0, 0, 1, 30 });
        CHECK (ed.deleteMusic (D::CloseMeasure));
        CHECK (! m0[0].notes[0].tieToNext && m0[1].slurStart && m0[2].slurEnd);
    }
    {
        // Overwrite: a longer note writes over the next; moving later leaves a rest and writes over what follows
        Score s;
        Editor ed (s);
        setup (s, ed);
        ed.lengthMode = Editor::LengthMode::Overwrite;
        ed.setLengthStep (PPQ);
        ed.setSelection ({ true, 0, 0, 0, PPQ });
        CHECK (ed.perform (Command::DoubleDurations));
        CHECK (s.staves[0].measures[0].layers[0][0].value == 6 && dia (s, 0, 1) == 30 && dia (s, 1, 0) == 32);
        CHECK (ed.perform (Command::Undo));
        ed.setSelection ({ true, 0, 0, 0, PPQ });
        CHECK (ed.perform (Command::MoveNoteLater));
        CHECK (dia (s, 0, 0) == -1 && dia (s, 0, 1) == 28 && dia (s, 0, 2) == 30 && dia (s, 1, 0) == 32);
        CHECK (ed.selection().start == PPQ && ed.selection().end == 2 * PPQ);
        CHECK (ed.perform (Command::MoveNoteEarlier));
        CHECK (dia (s, 0, 0) == 28 && dia (s, 0, 1) == -1 && dia (s, 0, 2) == 30);
        // stepping through the notes with the arrows (frame closed)
        if (ed.frameActive()) ed.perform (Command::ToggleFrame);
        ed.setSelection ({ true, 0, 0, 0, PPQ });
        CHECK (ed.perform (Command::NextEntry) && ed.selection().start == PPQ && ed.selection().active);
        CHECK (ed.perform (Command::NextEntry) && ed.selection().start == 2 * PPQ);
        CHECK (ed.perform (Command::PrevEntry) && ed.selection().start == PPQ);
    }
    {
        // Push: a longer note pushes its measure's music along; a measure that gets too full asks
        Score s;
        Editor ed (s);
        setup (s, ed);
        bool asked = false;
        ed.onOverflow = [&] { asked = true; };
        ed.setLengthStep (PPQ);
        ed.setSelection ({ true, 0, 0, 0, PPQ });
        CHECK (ed.perform (Command::DoubleDurations) && asked && ed.overflowPending());
        ed.resolveOverflow (Editor::Overflow::Tie);
        // measure 2 is now too full in turn: it asks again; pushing settles the rest
        CHECK (ed.overflowPending() && s.contentLength (0, 0) == 4 * PPQ && dia (s, 0, 1) == 29);
        ed.resolveOverflow (Editor::Overflow::Push);
        CHECK (! ed.overflowPending() && s.contentLength (0, 1) == 4 * PPQ && dia (s, 1, 0) == 31);
    }
    {
        // transposing and doubling the selection
        Score s;
        Editor ed (s);
        setup (s, ed);
        ed.setSelection ({ true, 0, 0, 0, 2 * PPQ });
        CHECK (ed.perform (Command::Transpose, 1) && dia (s, 0, 0) == 29 && dia (s, 0, 1) == 30 && dia (s, 0, 2) == 30);
        CHECK (ed.perform (Command::Transpose, 3) && s.staves[0].measures[0].layers[0][0].notes[0].pitch.midi() == 63);
        CHECK (ed.perform (Command::Transpose, 6) && s.staves[0].measures[0].layers[0][0].notes[0].pitch.midi() == 51);
        ed.setLengthStep (PPQ); // a quarter-note grid
        CHECK (ed.perform (Command::DoubleDurations));
        // two halves, then the rest moved along: E F | G A B C | 
        CHECK (s.staves[0].measures[0].layers[0][0].value == 6 && s.staves[0].measures[0].layers[0].size() == 2);
        CHECK (dia (s, 1, 0) == 30 && dia (s, 2, 0) == 34);
        CHECK (ed.selection().end == 4 * PPQ);
        CHECK (ed.perform (Command::HalveDurations) && s.staves[0].measures[0].layers[0].size() == 4 && dia (s, 1, 0) == 32);
        // an eighth-note grid: a quarter becomes a dotted quarter; a 16th more is a dotted quarter tied to a 16th
        {
            auto& L = s.staves[0].measures[0].layers[0];
            ed.setLengthStep (PPQ / 2);
            ed.setSelection ({ true, 0, 0, 0, PPQ });
            CHECK (ed.perform (Command::DoubleDurations));
            CHECK (L[0].value == 5 && L[0].dots == 1);
            ed.setLengthStep (PPQ / 4);
            ed.setSelection ({ true, 0, 0, 0, PPQ });
            CHECK (ed.perform (Command::DoubleDurations));
            CHECK (L[0].value == 5 && L[0].dots == 1 && L[0].notes[0].tieToNext && L[1].value == 3 && ! L[1].notes[0].tieToNext);
            // the tied pair is one note: shortening takes a 16th off the whole, back to a dotted quarter
            ed.setSelection ({ true, 0, 0, 0, PPQ });
            CHECK (ed.perform (Command::HalveDurations));
            CHECK (L[0].value == 5 && L[0].dots == 1 && ! L[0].notes[0].tieToNext);
            ed.setLengthStep (PPQ * 2);
            CHECK (! ed.perform (Command::HalveDurations)); // can't take a half off a dotted quarter
            ed.setLengthStep (PPQ / 2);
            CHECK (ed.perform (Command::HalveDurations) && L[0].value == 5 && L[0].dots == 0);
            ed.setSelection ({ true, 0, 0, 0, 2 * PPQ });
        }
        // articulations go on every selected note
        CHECK (ed.perform (Command::Staccato));
        CHECK (s.staves[0].measures[0].layers[0][0].staccato && s.staves[0].measures[0].layers[0][1].staccato
               && ! s.staves[0].measures[0].layers[0][2].staccato);
    }
    {
        // clefs, signatures and ties picked and deleted
        Score s;
        Editor ed (s);
        setup (s, ed);
        s.staves[0].measures[1].clefChange = Clef::Bass;
        s.measures[1].timeSig = TimeSig { 3, 4 };
        s.measures[1].keyFifths = 2;
        s.staves[0].measures[0].layers[0][2].clefBefore = Clef::Alto;
        s.staves[0].measures[0].layers[0][0].notes[0].tieToNext = true;
        CHECK (ed.removeMark (6, 0, 0, 1, -1, 1, -1) && ! s.staves[0].measures[1].clefChange);
        CHECK (ed.removeMark (6, 0, 0, 0, 2, 0, 2) && ! s.staves[0].measures[0].layers[0][2].clefBefore);
        CHECK (ed.removeMark (7, 0, 0, 1, -1, 1, -1) && ! s.measures[1].timeSig);
        CHECK (ed.removeMark (8, 0, 0, 1, -1, 1, -1) && ! s.measures[1].keyFifths);
        CHECK (ed.removeMark (9, 0, 0, 0, 0, 0, 0) && ! s.staves[0].measures[0].layers[0][0].notes[0].tieToNext);
        CHECK (! ed.removeMark (7, 0, 0, 0, -1, 0, -1)); // the opening meter stays
    }
}

static void testCommandTraits()
{
    // every command belongs to one group, and the table matches what the editor does
    for (int c = 1; c < (int) Command::Count; ++c)
    {
        const auto cmd = (Command) c;
        const auto& tr = traitsOf (cmd);
        if (! tr.byWindow) continue;
        Score s = Score::makeEmpty (2);
        Editor ed (s);
        ed.setCursor ({ 0, 0, 0, 30 });
        const auto before = scoreToText (s);
        CHECK (! ed.perform (cmd, 1));      // menus and dialogs are the window's
        CHECK (scoreToText (s) == before);
    }
    // with the frame closed: typing waits, staff commands still work
    Score s = Score::makeEmpty (2);
    Editor ed (s);
    ed.setCursor ({ 0, 0, 0, 30 });
    ed.setFrameActive (false);
    CHECK (! ed.perform (Command::EnterValue, 5));
    CHECK (ed.perform (Command::SetMeter, 304) && s.timeSig == (TimeSig { 3, 4 }));
    CHECK (traitsOf (Command::SetClef).changesLayout && ! traitsOf (Command::EnterValue).changesLayout);
    CHECK (traitsOf (Command::Staccato).when == Availability::FrameOrSelection && traitsOf (Command::Staccato).keepsSelection);
}

static void testKeys()
{
    // signatures for roots and scales (Bitwig 6's list)
    CHECK (kScaleCount == 23);
    CHECK (keyFifthsFor (0, 0) == 0);    // C major
    CHECK (keyFifthsFor (9, 1) == 0);    // A minor
    CHECK (keyFifthsFor (2, 2) == 0);    // D Dorian
    CHECK (keyFifthsFor (4, 3) == 0);    // E Phrygian
    CHECK (keyFifthsFor (5, 4) == 0);    // F Lydian
    CHECK (keyFifthsFor (7, 5) == 0);    // G Mixolydian
    CHECK (keyFifthsFor (11, 6) == 0);   // B Locrian
    CHECK (keyFifthsFor (2, 0) == 2);    // D major
    CHECK (keyFifthsFor (0, 1) == -3);   // C minor
    CHECK (keyFifthsFor (0, 8) == -3);   // C harmonic minor: minor signature
    CHECK (keyFifthsFor (6, 0) == 6);    // F# major keeps its sharps
    CHECK (keyFifthsFor (3, 1) == -6);   // E flat minor
    CHECK (keyFifthsFor (1, 0) == -5);   // D flat major, not C# (7 sharps)
    CHECK (keyDisplayName (0, keyCode (2, 2)) == "D Dorian");
    CHECK (keyDisplayName (-3, keyCode (3, 0)) == "E\xe2\x99\xad major");
    CHECK (keyDisplayName (2, -1) == "D major");
    // set from the toolbar, saved and loaded with the clip
    Score s = Score::makeEmpty (4);
    Editor ed (s);
    ed.setCursor ({ 0, 2, 0, 30 });
    CHECK (ed.targetMeasure() == 2);
    CHECK (ed.setKeyAt (2, keyFifthsFor (2, 2), keyCode (2, 2)));
    CHECK (s.keyAt (2) == 0 && s.keyNameAt (3) == keyCode (2, 2) && s.keyNameAt (1) == -1);
    CHECK (ed.perform (Command::SetKey, 8 + 3) && s.keyAt (2) == 3 && s.keyNameAt (2) == keyCode (9, 0));
    CHECK (ed.perform (Command::SetMeter, 608) && s.timeSigAt (2) == (TimeSig { 6, 8 }) && s.timeSigAt (1) == (TimeSig { 4, 4 }));
    ed.setKeyAt (0, -1, keyCode (2, 1)); // D minor from the start
    Project p;
    p.clips.clear();
    Clip c;
    c.score = s;
    p.clips.push_back (c);
    Project back;
    std::string err;
    CHECK (Project::fromText (p.toText(), back, &err));
    const auto& bs = back.clips[0].score;
    CHECK (bs.keyFifths == -1 && bs.keyName == keyCode (2, 1) && bs.measures[2].keyName == keyCode (9, 0) && *bs.measures[2].keyFifths == 3);
    // deleting the key change forgets its name too
    CHECK (ed.removeMark (8, 0, 0, 2, -1, 2, -1) && s.keyNameAt (3) == keyCode (2, 1));
    // deleting the opening key too: back to C major
    CHECK (ed.removeMark (8, 0, 0, 0, -1, 0, -1) && s.keyAt (3) == 0 && s.keyNameAt (3) == -1);
    CHECK (! ed.removeMark (8, 0, 0, 0, -1, 0, -1)); // nothing left to delete
}

static void testFlipStemsAndMoveLayers()
{
    Score s = Score::makeEmpty (2);
    Editor ed (s);
    ed.setCursor ({ 0, 0, 0, 30 });
    for (int i = 0; i < 4; ++i) ed.perform (Command::EnterValue, 4); // four beamed eighths
    auto& es = s.staves[0].measures[0].layers[0];
    const auto groups = beamGroups (s, 0, 0, 0);
    CHECK (! groups.empty() && groups[0].size() >= 2);
    // flip at the second note: every note beamed to it turns with it
    ed.setCursor ({ 0, 0, 1, 30 });
    CHECK (ed.perform (Command::FreezeStem));
    const auto first = es[(size_t) groups[0][0]].stem;
    CHECK (first != StemDir::Auto);
    for (int i : groups[0]) CHECK (es[(size_t) i].stem == first);
    // again: back the other way
    ed.setCursor ({ 0, 0, 1, 30 });
    CHECK (ed.perform (Command::FreezeStem));
    for (int i : groups[0]) CHECK (es[(size_t) i].stem != first && es[(size_t) i].stem != StemDir::Auto);

    // layers: 1 has D4 quarters, 2 has G4 quarters; swap them, then move 1 on to 3
    Score t = Score::makeEmpty (2);
    Editor e2 (t);
    e2.setCursor ({ 0, 0, 0, 29 });
    for (int i = 0; i < 4; ++i) e2.perform (Command::EnterValue, 5);
    e2.setCursor ({ 0, 0, 0, 32, 1 });
    for (int i = 0; i < 4; ++i) e2.perform (Command::EnterValue, 5);
    auto L = [&] (int l) -> std::vector<Entry>& { return t.staves[0].measures[0].layers[(size_t) l]; };
    CHECK (L (0).size() == 4 && L (1).size() == 4);
    e2.setSelection ({ true, 0, 0, 0, t.measureStart (1) });
    CHECK (e2.moveLayers ({ 1, 0, -1, -1 }, false));
    CHECK (L (0).size() == 4 && L (0)[0].notes[0].pitch.dia == 32);
    CHECK (L (1).size() == 4 && L (1)[0].notes[0].pitch.dia == 29);
    CHECK (! e2.moveLayers ({ 2, 2, -1, -1 }, false)); // one destination, twice
    // chain: 1 -> 3 and 2 -> 1 (layer 2 empties, layer 1 takes layer 2's music)
    CHECK (e2.moveLayers ({ 2, 0, -1, -1 }, false));
    CHECK (L (2).size() == 4 && L (2)[0].notes[0].pitch.dia == 32);
    CHECK (L (0)[0].notes[0].pitch.dia == 29);
    CHECK (L (1).empty());
    // copy keeps the source
    CHECK (e2.moveLayers ({ 3, -1, -1, -1 }, true));
    CHECK (L (3).size() == 4 && L (0)[0].notes[0].pitch.dia == 29 && L (3)[0].notes[0].pitch.dia == 29);
    e2.perform (Command::Undo);
    CHECK (L (3).empty());

    // accidentals: sharp, again = back to the key; enharmonic cycles C# Db B## with no triples
    Score a = Score::makeEmpty (1);
    Editor e3 (a);
    e3.setCursor ({ 0, 0, 0, 28 });
    e3.perform (Command::EnterValue, 5);
    e3.setCursor ({ 0, 0, 0, 28 });
    auto& p = a.staves[0].measures[0].layers[0][0].notes[0].pitch;
    CHECK (e3.perform (Command::SetAccidental, 4) && p.alter == 1);
    std::vector<int> seen;
    for (int i = 0; i < 3; ++i)
    {
        CHECK (p.midi() == 61 && std::abs (p.alter) <= 2);
        seen.push_back (p.dia * 10 + p.alter);
        e3.setCursor ({ 0, 0, 0, p.dia });
        e3.perform (Command::Enharmonic);
    }
    CHECK (seen.size() == 3 && seen[0] != seen[1] && seen[1] != seen[2] && seen[0] != seen[2]);
    CHECK (p.midi() == 61 && p.dia * 10 + p.alter == seen[0]); // back round
    e3.setCursor ({ 0, 0, 0, p.dia });
    CHECK (e3.perform (Command::SetAccidental, 4) && p.alter == 0);
    e3.setCursor ({ 0, 0, 0, p.dia });
    CHECK (e3.perform (Command::SetAccidental, 4) && p.alter == 1);

    // into another track: lift from one score, drop on another at the same place
    Score from = Score::makeEmpty (2), into = Score::makeEmpty (2);
    Editor ef (from);
    ef.setCursor ({ 0, 1, 0, 30 });
    for (int i = 0; i < 2; ++i) ef.perform (Command::EnterValue, 5);
    ef.setCursor ({ 0, 1, 1, 30 });
    auto lifted = ef.liftNotes();
    CHECK (lifted.size() == 1 && lifted[0].measure == 1 && lifted[0].offset == PPQ);
    CHECK (from.staves[0].measures[1].layers[0][1].rest);
    Editor ei (into);
    ei.dropNotes (0, lifted);
    Tick at = 0;
    bool found = false;
    for (const auto& e : into.staves[0].measures[1].layers[0])
    {
        if (at == PPQ && ! e.rest && e.notes[0].pitch.dia == 30) found = true;
        at += e.duration();
    }
    CHECK (found);
    ef.perform (Command::Undo);
    CHECK (! from.staves[0].measures[1].layers[0][1].rest); // one undo puts it back here
}

static void testTypedMeters()
{
    TimeSig t;
    std::string err;
    CHECK (parseMeter ("(2+3)/8", t, err) && t.num == 5 && t.den == 8 && t.text == "(2+3)/8" && t.parts.size() == 2);
    CHECK (parseMeter ("2/8 + 3/8", t, err) && t.num == 5 && t.den == 8 && t.parts.size() == 2 && t.parts[1] == std::make_pair (3, 8));
    CHECK (parseMeter ("3/4+3/8", t, err) && t.num == 9 && t.den == 8 && t.parts.size() == 2 && ! t.isCompound());
    CHECK (parseMeter ("2/4+2/4", t, err) && t.num == 4 && t.den == 4);
    CHECK (parseMeter ("6/8", t, err) && t.num == 6 && t.den == 8 && t.text.empty() && t.parts.empty() && t.isCompound());
    CHECK (parseMeter ("3/4 x 2", t, err) && t.num == 6 && t.den == 4 && t.parts.empty());
    CHECK (parseMeter ("3/4*1/2", t, err) && t.num == 3 && t.den == 8);
    CHECK (parseMeter ("7/8-1/8", t, err) && t.num == 6 && t.den == 8 && t.parts.empty());
    CHECK (parseMeter ("(3/4)\xc3\xb7" "2", t, err) && t.num == 3 && t.den == 8 && meterLabel (t) == "(3/4)\xc3\xb7" "2");
    CHECK (parseMeter ("(2+2+3)/8", t, err) && t.parts.size() == 3);
    CHECK (! parseMeter ("3+4", t, err) && ! err.empty());
    CHECK (! parseMeter ("3/5", t, err));
    CHECK (! parseMeter ("1/8-1/8", t, err));
    CHECK (! parseMeter ("(2+3/8", t, err));
    CHECK (! parseMeter ("2/0", t, err));
    // beaming by the parts: (2+3)/8 eighths beam 2 + 3
    {
        TimeSig m;
        parseMeter ("(2+3)/8", m, err);
        const Tick e = PPQ / 2;
        CHECK (beamGroupOf (m, 0) == beamGroupOf (m, e) && beamGroupOf (m, e) != beamGroupOf (m, 2 * e));
        CHECK (beamGroupOf (m, 2 * e) == beamGroupOf (m, 4 * e));
        parseMeter ("(3+2)/8", m, err);
        CHECK (beamGroupOf (m, 0) == beamGroupOf (m, 2 * e) && beamGroupOf (m, 2 * e) != beamGroupOf (m, 3 * e));
    }
    // set from the editor, saved and read back
    {
        Score s = Score::makeEmpty (4);
        Editor ed (s);
        ed.setCursor ({ 0, 1, 0 });
        CHECK (! ed.setMeterText ("5+"));
        CHECK (ed.setMeterText ("2/8+3/8"));
        Score bs;
        CHECK (scoreFromText (scoreToText (s), bs));
        CHECK (bs.timeSigAt (1).text == "2/8+3/8" && bs.timeSigAt (1).parts.size() == 2 && bs.timeSigAt (1).num == 5);
        CHECK (bs.timeSigAt (0).text.empty());
    }
}

static void testKeyMapEditing()
{
    auto km = KeyMap::defaults();
    const auto undoKeys = km.keysFor (Command::Undo, 0);
    CHECK (! undoKeys.empty());
    km.unbind (undoKeys.front());
    KeyStroke k;
    CHECK (parseKey ("ctrl+alt+u", k));
    km.bind (k, { Command::Undo, 0 });
    // saved whole, it replaces the defaults when read back
    auto back = KeyMap::defaults();
    CHECK (back.load (km.saveComplete()).empty());
    CHECK (back.lookup (undoKeys.front()).command == Command::None && back.lookup (k).command == Command::Undo);
    km.clear();
    auto none = KeyMap::defaults();
    none.load (km.saveComplete());
    CHECK (none.bindings().empty());
}

static void testPasteVelocities()
{
    Score s = Score::makeEmpty (2);
    Editor ed (s);
    auto& L = s.staves[0].measures[0].layers[0];
    L.clear();
    for (int k = 0; k < 4; ++k)
    {
        Entry e;
        e.value = 5;
        Note n;
        n.pitch.dia = 30 + k;
        e.notes.push_back (n);
        L.push_back (e);
    }
    L[0].velocity = 100;
    L[1].velocity = 40;
    ed.setSelection ({ true, 0, 0, 0, 2 * PPQ });
    CHECK (ed.perform (Command::CopyVelocities));
    ed.setSelection ({ true, 0, 0, 2 * PPQ, 4 * PPQ });
    CHECK (ed.perform (Command::PasteVelocities));
    CHECK (L[2].velocity == 100 && L[3].velocity == 40 && L[2].notes[0].pitch.dia == 32);
    // a longer target repeats the pattern; undo puts it back
    ed.setSelection ({ true, 0, 0, 0, PPQ });
    CHECK (ed.perform (Command::CopyVelocities));
    ed.setSelection ({ true, 0, 0, PPQ, 4 * PPQ });
    CHECK (ed.perform (Command::PasteVelocities) && L[1].velocity == 100 && L[3].velocity == 100);
    CHECK (ed.perform (Command::Undo) && L[1].velocity == 40);
}

static bool sameMusic (const Score& a, const Score& b)
{
    if (a.staves.size() != b.staves.size() || a.numMeasures() != b.numMeasures()) return false;
    for (size_t st = 0; st < a.staves.size(); ++st)
    {
        if (a.staves[st].clef != b.staves[st].clef) return false;
        for (int m = 0; m < a.numMeasures(); ++m)
            for (int l = 0; l < kLayers; ++l)
            {
                const auto& x = a.staves[st].measures[(size_t) m].layers[(size_t) l];
                const auto& y = b.staves[st].measures[(size_t) m].layers[(size_t) l];
                if (x.size() != y.size()) { std::printf ("  staff %d m %d layer %d: %d vs %d entries\n", (int) st, m, l, (int) x.size(), (int) y.size()); return false; }
                for (size_t i = 0; i < x.size(); ++i)
                {
                    const auto& e = x[i]; const auto& f = y[i];
                    if (e.rest != f.rest || e.value != f.value || e.dots != f.dots || e.duration() != f.duration() || e.grace != f.grace
                        || e.notes.size() != f.notes.size() || e.dynamic != f.dynamic || e.staccato != f.staccato || e.accent != f.accent
                        || e.tenuto != f.tenuto || e.slurStart != f.slurStart || e.slurEnd != f.slurEnd || e.tuplet.actual != f.tuplet.actual
                        || e.velocity != f.velocity || e.clefBefore != f.clefBefore)
                    { std::printf ("  staff %d m %d layer %d entry %d differs\n", (int) st, m, l, (int) i); return false; }
                    for (size_t k = 0; k < e.notes.size(); ++k)
                        if (e.notes[k].pitch != f.notes[k].pitch || e.notes[k].tieToNext != f.notes[k].tieToNext)
                        { std::printf ("  staff %d m %d layer %d entry %d note %d differs\n", (int) st, m, l, (int) i, (int) k); return false; }
                }
            }
    }
    for (int m = 0; m < a.numMeasures(); ++m)
        if (a.timeSigAt (m) != b.timeSigAt (m) || a.keyAt (m) != b.keyAt (m) || a.measures[(size_t) m].barline != b.measures[(size_t) m].barline
            || a.measures[(size_t) m].repeatEnd != b.measures[(size_t) m].repeatEnd || a.measures[(size_t) m].repeatStart != b.measures[(size_t) m].repeatStart)
        { std::printf ("  measure %d attributes differ\n", m); return false; }
    return true;
}

static void testMusicXmlImport()
{
    // export → import gives back the same music
    Score s = Score::makeEmpty (3, true);
    s.keyFifths = -2;
    Editor ed (s);
    ed.setCursor ({ 0, 0, 0, 30 });
    ed.perform (Command::StartTuplet, 3);
    for (int i = 0; i < 3; ++i) ed.perform (Command::EnterValue, 4);
    ed.perform (Command::SetDynamic, 6);
    ed.perform (Command::EnterValue, 6);
    ed.perform (Command::EnterValue, 5);
    ed.perform (Command::SetLayer, 2);
    ed.perform (Command::EnterValue, 7);
    ed.setCursor ({ 0, 1, 0, 33 });
    ed.perform (Command::EnterValue, 5);
    ed.perform (Command::TieNext);
    ed.perform (Command::EnterValue, 6);
    ed.perform (Command::EnterValue, 4);
    ed.perform (Command::EnterValue, 4);
    ed.setCursor ({ 1, 1, 0, 21 });
    ed.perform (Command::EnterValue, 7);
    s.measures[1].repeatEnd = true;
    s.measures[2].timeSig = TimeSig { 3, 4 };
    s.measures[2].barline = Barline::Final;
    s.staves[0].measures[1].layers[0][0].staccato = true;
    s.staves[0].measures[1].layers[0][3].accent = true;
    s.staves[0].measures[0].layers[0][1].velocity = 99;
    const auto xml = toMusicXml (s, "Round trip", "test");
    const auto f = fromMusicXml (xml);
    CHECK (f.error.empty());
    CHECK (f.parts.size() == 1 && f.title == "Round trip");
    if (! f.parts.empty()) CHECK (sameMusic (s, f.parts[0].score));

    // additive meter and a typed one survive
    {
        Score t = Score::makeEmpty (1);
        std::string err;
        CHECK (parseMeter ("(2+3)/8", t.timeSig, err));
        const auto g = fromMusicXml (toMusicXml (t, "t", "x"));
        CHECK (! g.parts.empty() && g.parts[0].score.timeSig.parts.size() == 2 && g.parts[0].score.timeSig.num == 5);
    }

    // a file as another program writes it: two parts, divisions 2, a chord, a pickup,
    // a Bb clarinet (written a step higher), a clef change, lyrics to skip, octave line, tempo
    const char* other = R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE score-partwise PUBLIC "-//Recordare//DTD MusicXML 4.0 Partwise//EN" "http://www.musicxml.org/dtds/partwise.dtd">
<score-partwise version="4.0">
  <work><work-title>Two &amp; parts</work-title></work>
  <part-list>
    <score-part id="P1"><part-name>Flute</part-name></score-part>
    <score-part id="P2"><part-name>Clarinet in B&#x266d;</part-name></score-part>
  </part-list>
  <part id="P1">
    <measure number="0" implicit="yes">
      <attributes><divisions>2</divisions><key><fifths>1</fifths><mode>major</mode></key><time><beats>3</beats><beat-type>4</beat-type></time><clef><sign>G</sign><line>2</line></clef></attributes>
      <direction placement="above"><direction-type><metronome><beat-unit>quarter</beat-unit><per-minute>96</per-minute></metronome></direction-type><sound tempo="96"/></direction>
      <note><pitch><step>D</step><octave>5</octave></pitch><duration>2</duration><voice>1</voice><type>quarter</type><lyric><text>la</text></lyric></note>
    </measure>
    <measure number="1">
      <direction><direction-type><dynamics><p/></dynamics></direction-type></direction>
      <note><pitch><step>G</step><octave>4</octave></pitch><duration>1</duration><voice>1</voice><type>eighth</type><notations><articulations><staccato/></articulations></notations></note>
      <note><chord/><pitch><step>B</step><octave>4</octave></pitch><duration>1</duration><voice>1</voice><type>eighth</type></note>
      <note><rest/><duration>1</duration><voice>1</voice><type>eighth</type></note>
      <direction><direction-type><octave-shift type="down" size="8"/></direction-type></direction>
      <note><pitch><step>F</step><alter>1</alter><octave>6</octave></pitch><duration>4</duration><voice>1</voice><type>half</type><notations><slur type="start"/></notations></note>
      <direction><direction-type><octave-shift type="stop" size="8"/></direction-type></direction>
      <barline location="right"><bar-style>light-heavy</bar-style></barline>
    </measure>
  </part>
  <part id="P2">
    <measure number="0" implicit="yes">
      <attributes><divisions>2</divisions><key><fifths>3</fifths></key><time><beats>3</beats><beat-type>4</beat-type></time><clef><sign>G</sign><line>2</line></clef><transpose><diatonic>-1</diatonic><chromatic>-2</chromatic></transpose></attributes>
      <note><rest/><duration>2</duration><voice>1</voice><type>quarter</type></note>
    </measure>
    <measure number="1">
      <note><pitch><step>E</step><octave>4</octave></pitch><duration>3</duration><voice>1</voice><type>quarter</type><dot/></note>
      <attributes><clef><sign>F</sign><line>4</line></clef></attributes>
      <note><pitch><step>E</step><octave>3</octave></pitch><duration>3</duration><voice>1</voice></note>
    </measure>
  </part>
</score-partwise>
)";
    const auto o = fromMusicXml (other);
    CHECK (o.error.empty() && o.parts.size() == 2);
    CHECK (o.title == "Two & parts");
    CHECK (std::abs (o.tempo - 96) < 0.01);
    if (o.parts.size() == 2)
    {
        const auto& fl = o.parts[0].score;
        CHECK (o.parts[0].name == "Flute");
        CHECK (fl.numMeasures() == 2 && fl.measures[0].pickupLength == PPQ && fl.keyFifths == 1 && fl.keyName >= 0);
        CHECK (fl.timeSig.num == 3 && fl.timeSig.den == 4);
        const auto& m1 = fl.staves[0].measures[1].layers[0];
        CHECK (m1.size() == 3);
        if (m1.size() == 3)
        {
            CHECK (m1[0].notes.size() == 2 && m1[0].staccato && m1[0].dynamic == Dynamic::p && m1[0].value == 4);
            CHECK (m1[1].rest && m1[1].value == 4);
            CHECK (m1[2].value == 6 && m1[2].octaveStart == 1 && m1[2].octaveEnd && m1[2].slurStart);
            CHECK (m1[2].notes[0].pitch.midi() == 90); // F#6 sounds where it is written
        }
        CHECK (fl.measures[1].barline == Barline::Final);
        const auto& cl = o.parts[1].score;
        CHECK (cl.keyFifths == 1); // three sharps written = G major sounding
        const auto& c1 = cl.staves[0].measures[1].layers[0];
        // a length with no written value is written out to show the beat: eighth tied to a quarter
        CHECK (c1.size() == 3);
        if (c1.size() == 3)
        {
            CHECK (c1[0].notes[0].pitch == (Pitch { 4 * 7 + 1, 0 })); // written E4 sounds D4
            CHECK (c1[0].dots == 1 && c1[1].value == 4 && c1[1].notes[0].tieToNext && c1[2].value == 5);
            CHECK (c1[1].clefBefore == Clef::Bass && c1[1].notes[0].pitch == (Pitch { 3 * 7 + 1, 0 }));
        }
        CHECK (cl.staves[0].measures[0].layers[0].size() == 1);
    }
    CHECK (! fromMusicXml ("<notxml").error.empty());
    CHECK (musicXmlRootFile (musicXmlContainer ("score.musicxml")) == "score.musicxml");
}

static void testSplitAndDeleteMeasures()
{
    // four measures of 4/4 quarters C D E F, a half note across beat 2-3 in measure 2, mf at the start
    Score s = Score::makeEmpty (4);
    Editor ed (s);
    ed.setCursor ({ 0, 0, 0, 28 });
    ed.perform (Command::EnterValue, 5);
    ed.perform (Command::SetDynamic, 6);
    for (int i = 0; i < 3; ++i) ed.perform (Command::EnterValue, 5);
    ed.perform (Command::EnterValue, 5);
    ed.perform (Command::EnterValue, 6);
    ed.perform (Command::EnterValue, 5);
    for (int i = 0; i < 8; ++i) ed.perform (Command::EnterValue, 5);
    s.measures[2].keyFifths = 2;
    while (s.numMeasures() > 4) s.removeMeasure (4);
    CHECK (s.staves[0].measures[0].layers[0][0].dynamic == Dynamic::mf);

    // cut in the middle of measure 2, inside the half note (beat 2.5 is not on its start)
    Score h, t;
    std::string why;
    const Tick at = s.measureStart (1) + PPQ * 2;
    CHECK (splitScore (s, at, h, t, why));
    CHECK (h.numMeasures() == 2 && t.numMeasures() == 3);
    CHECK (h.timeSigAt (1).num == 2 && h.timeSigAt (1).den == 4);
    CHECK (t.timeSig.num == 2 && t.timeSig.den == 4 && t.timeSigAt (1).num == 4);
    CHECK (h.contentLength (0, 1) == 2 * PPQ && t.contentLength (0, 0) == 2 * PPQ);
    const auto& hl = h.staves[0].measures[1].layers[0];
    const auto& tl = t.staves[0].measures[0].layers[0];
    CHECK (hl.size() == 2 && hl[1].value == 5 && ! hl[1].notes[0].tieToNext); // half note's first quarter, not tied out of the clip
    CHECK (tl.size() == 2 && tl[0].value == 5 && tl[0].dynamic == Dynamic::mf); // its second quarter starts the tail, at mf
    CHECK (t.keyAt (1) == 2 && t.keyAt (0) == 0);

    // a cut on a barline keeps the meters
    CHECK (splitScore (s, s.measureStart (2), h, t, why));
    CHECK (h.numMeasures() == 2 && t.numMeasures() == 2 && t.timeSig.num == 4 && t.keyFifths == 2);
    CHECK (! splitScore (s, 0, h, t, why));

    // 6/8 cut after the first dotted quarter: 3/8 + 3/8
    {
        Score c = Score::makeEmpty (2);
        c.timeSig = { 6, 8 };
        CHECK (splitScore (c, 3 * PPQ / 2, h, t, why));
        CHECK (h.timeSigAt (0).num == 3 && h.timeSigAt (0).den == 8 && t.timeSig.num == 3 && t.timeSig.den == 8 && t.timeSigAt (1).num == 6);
    }

    // delete measure 3 (the key change): measure 4 keeps the key; music pulls together
    ed.setCursor ({ 0, 2, 0, 28 });
    const auto fourth = s.staves[0].measures[3].layers[0];
    CHECK (ed.perform (Command::DeleteMeasures));
    CHECK (s.numMeasures() == 3 && s.keyAt (2) == 2);
    CHECK (s.staves[0].measures[2].layers[0].size() == fourth.size());
    ed.perform (Command::Undo);
    CHECK (s.numMeasures() == 4);
    // deleting every measure isn't allowed
    ed.perform (Command::SelectAll);
    CHECK (! ed.perform (Command::DeleteMeasures));
}

static void testGridCursor()
{
    // Free grid: the classic way, an empty measure is one slot
    {
        Score s = Score::makeEmpty (3);
        Editor ed (s);
        ed.setCursor ({ 0, 0, 0, 30 });
        ed.perform (Command::NextEntry);
        CHECK (ed.cursor().measure == 1 && ed.cursor().gap == 0);
    }
    // Quarter grid: the bar stops on every beat of an empty measure, typing on beat 3 puts a half rest first
    {
        Score s = Score::makeEmpty (3);
        Editor ed (s);
        ed.setCursorGrid (PPQ);
        ed.setCursor ({ 0, 0, 0, 30 });
        ed.perform (Command::NextEntry);
        CHECK (ed.cursor().measure == 0 && ed.cursor().gap == PPQ);
        ed.perform (Command::NextEntry);
        CHECK (ed.cursor().gap == 2 * PPQ);
        CHECK (ed.cursorTick() == 2 * PPQ);
        ed.perform (Command::EnterValue, 5); // a quarter on beat 3
        const auto& m0 = s.staves[0].measures[0].layers[0];
        CHECK (m0.size() == 2 && m0[0].rest && m0[0].value == 6 && ! m0[1].rest);
        CHECK (s.onsetOf (0, 0, 0, 1) == 2 * PPQ);
        CHECK (ed.cursor().entry == 2 && ed.cursor().gap == 0);
        // on past the note: beat 4, then the next measure
        ed.perform (Command::NextEntry);
        CHECK (ed.cursor().measure == 1);
        ed.perform (Command::Undo);
        CHECK (s.staves[0].measures[0].layers[0].empty()); // the rests go with the note
    }
    // after some music: the bar goes on from the last grid line, and back again
    {
        Score s = Score::makeEmpty (3);
        Editor ed (s);
        ed.setCursorGrid (PPQ / 2); // eighths
        ed.setCursor ({ 0, 0, 0, 30 });
        ed.perform (Command::EnterValue, 5); // a quarter
        ed.perform (Command::NextEntry);
        ed.perform (Command::NextEntry);
        CHECK (ed.cursorTick() == 2 * PPQ);
        ed.perform (Command::PrevEntry);
        CHECK (ed.cursorTick() == PPQ * 3 / 2);
        ed.perform (Command::PrevEntry);
        CHECK (ed.cursor().gap == 0 && ed.cursor().entry == 1);
        ed.perform (Command::PrevEntry);
        CHECK (ed.cursor().entry == 0);
        // Left from the next (empty) measure lands on the last eighth of this one's empty part
        ed.setCursor ({ 0, 1, 0, 30 });
        ed.perform (Command::PrevEntry);
        CHECK (ed.cursor().measure == 0 && ed.cursorTick() == PPQ * 7 / 2);
        ed.perform (Command::EnterValue, 4); // an eighth on the last eighth
        CHECK (s.contentLength (0, 0) == 4 * PPQ);
        CHECK (s.onsetOf (0, 0, 0, (int) s.staves[0].measures[0].layers[0].size() - 1) == PPQ * 7 / 2);
    }
    // measure grid: only the start of the measure
    {
        Score s = Score::makeEmpty (3);
        Editor ed (s);
        ed.setCursorGrid (-1);
        ed.setCursor ({ 0, 0, 0, 30 });
        ed.perform (Command::NextEntry);
        CHECK (ed.cursor().measure == 1);
    }
    // split points: start of the measure, the insertion bar (on a grid line too), end of the measure
    {
        Score s = Score::makeEmpty (3);
        Editor ed (s);
        ed.setCursorGrid (PPQ);
        Cursor c { 0, 1, 0, 30 };
        c.gap = PPQ;
        ed.setCursor (c);
        CHECK (ed.splitPoint (-1) == 4 * PPQ);
        CHECK (ed.splitPoint (0) == 5 * PPQ);
        CHECK (ed.splitPoint (1) == 8 * PPQ);
    }
}

static void testLoopRange()
{
    // a 4/4 clip of 4 measures, a whole note on C, D, E, F; brackets go round measures 2 and 3, and 4
    Score s = Score::makeEmpty (4);
    for (int m = 0; m < 4; ++m)
    {
        Entry e;
        e.value = 7; // whole note
        Note n;
        n.pitch.dia = 28 + m;
        e.notes.push_back (n);
        s.staves[0].measures[(size_t) m].layers[0].push_back (e);
    }
    const Tick bar = s.measureCapacity (0);
    CHECK (loopSpans (s).empty());
    Tick a = 0, b = 0;
    CHECK (measureRange (s, 1, 2, a, b) && a == bar && b == 3 * bar);

    Score::LoopBracket l;
    l.from = 1;
    l.to = 2;
    l.passes = 3;
    s.loops.push_back (l);
    l.from = 3;
    l.to = 3;
    l.on = false;
    l.direction = PlayDirection::PingPong;
    s.loops.push_back (l);
    auto spans = loopSpans (s);
    CHECK (spans.size() == 1 && spans[0].start == bar && spans[0].end == 3 * bar && spans[0].passes == 3);

    // saved and read back, the one that is off too
    s.direction = PlayDirection::Backwards;
    Score t;
    CHECK (scoreFromText (scoreToText (s), t) && t.loops.size() == 2 && t.loops[0] == s.loops[0] && t.loops[1] == s.loops[1]
           && t.direction == PlayDirection::Backwards);
    s.direction = PlayDirection::Forward;

    // a version 8 score (one bracket) still reads
    {
        auto text = scoreToText (s);
        text.replace (text.find ("score 11"), 8, "score 8");
        const auto at = text.find ("loops ");
        const auto end = text.find ("playback");
        text.replace (at, end - at, "loop 1 1 2 4\n");
        Score v8;
        CHECK (scoreFromText (text, v8) && v8.loops.size() == 1 && v8.loops[0].on && v8.loops[0].from == 1 && v8.loops[0].to == 2
               && v8.loops[0].passes == 4 && v8.loops[0].direction == PlayDirection::Forward);
    }

    // a version 9 score (whole measures only) still reads
    {
        auto text = scoreToText (s);
        text.replace (text.find ("score 11"), 8, "score 9");
        const auto at = text.find ("loops ");
        const auto end = text.find ("playback");
        text.replace (at, end - at, "loops 0 1\nlb 1 1 2 4 2\n");
        Score v9;
        CHECK (scoreFromText (text, v9) && v9.loops.size() == 1 && v9.loops[0].from == 1 && v9.loops[0].to == 2 && v9.loops[0].passes == 4
               && v9.loops[0].direction == PlayDirection::PingPong && v9.loops[0].fromTick == 0 && v9.loops[0].toTick == 0);
    }

    // brackets that start and end inside measures (the grid)
    {
        Score q = Score::makeEmpty (2);
        for (int m = 0; m < 2; ++m)
            for (int i = 0; i < 4; ++i)
            {
                Entry e;
                e.value = 5; // quarter note
                Note n;
                n.pitch.dia = 28 + m * 4 + i;
                e.notes.push_back (n);
                q.staves[0].measures[(size_t) m].layers[0].push_back (e);
            }
        CHECK (q.staves[0].measures[0].layers[0][0].duration() == PPQ);
        const auto base = buildSequence (q);
        auto starts = [&] (const Sequence& x) { // which quarter each note is
            std::vector<int> v;
            for (const auto& e : x.events)
                for (int i = 0; i < 8; ++i)
                    if (base.events[(size_t) i].note == e.note) v.push_back (i);
            return v;
        };
        Score::LoopBracket b1, b2;
        q.placeLoop (b1, PPQ, 3 * PPQ);
        q.placeLoop (b2, 3 * PPQ, 5 * PPQ);
        b1.passes = b2.passes = 2;
        CHECK (b1.from == 0 && b1.to == 0 && b1.fromTick == PPQ && b1.toTick == 3 * PPQ);
        CHECK (b2.from == 0 && b2.to == 1 && b2.fromTick == 3 * PPQ && b2.toTick == PPQ);
        q.loops = { b2, b1 };
        q.tidyLoops();
        CHECK (q.loops.size() == 2 && q.loops[0] == b1 && q.loops[1] == b2); // side by side in one measure
        CHECK (q.loopAtTick (0) == -1 && q.loopAtTick (PPQ) == 0 && q.loopAtTick (3 * PPQ) == 1 && q.loopAtTick (5 * PPQ) == -1);
        Score back;
        CHECK (scoreFromText (scoreToText (q), back) && back.loops == q.loops);
        CHECK (starts (performedSequence (q)) == (std::vector<int> { 0, 1, 2, 1, 2, 3, 4, 3, 4, 5, 6, 7 }));
        CHECK (performedSequence (q).length == 12 * PPQ);
        q.loops[0].direction = PlayDirection::Backwards;
        CHECK (starts (performedSequence (q)) == (std::vector<int> { 0, 2, 1, 2, 1, 3, 4, 3, 4, 5, 6, 7 }));
        // an overlap is shortened to the tick
        q.placeLoop (q.loops[1], 2 * PPQ, 5 * PPQ);
        q.tidyLoops();
        CHECK (q.loops.size() == 2 && q.loopStart (q.loops[1]) == 3 * PPQ && q.loopEnd (q.loops[1]) == 5 * PPQ);
        // to a barline: whole measures again
        q.placeLoop (b1, 4 * PPQ, 8 * PPQ);
        CHECK (b1.from == 1 && b1.to == 1 && b1.fromTick == 0 && b1.toTick == 0);
        // the measure one starts in taken out: it keeps the rest
        q.removeMeasure (0);
        CHECK (q.loops.size() == 1 && q.loops[0].from == 0 && q.loops[0].fromTick == 0 && q.loops[0].toTick == PPQ);

        // a note held past the bracket's end stops where playback jumps back
        Score h = Score::makeEmpty (1);
        Entry e;
        e.value = 7;
        e.notes.push_back (Note {});
        h.staves[0].measures[0].layers[0].push_back (e);
        Score::LoopBracket hb;
        h.placeLoop (hb, 0, PPQ);
        hb.passes = 2;
        h.loops.push_back (hb);
        const auto hp = performedSequence (h);
        CHECK (hp.events.size() == 2 && hp.events[0].length == PPQ && hp.events[1].start == PPQ && hp.events[1].length > PPQ);
    }

    // side by side: one that would overlap the one before is shortened
    {
        Score o = s;
        o.loops[1].from = 2;
        o.tidyLoops();
        CHECK (o.loops.size() == 2 && o.loops[1].from == 3 && o.loopAt (2) == 0 && o.loopAt (3) == 1 && o.loopAt (0) == -1);
        o.loops[1].from = 1;
        o.loops[1].to = 2;
        o.tidyLoops();
        CHECK (o.loops.size() == 1); // nothing of it was left
    }

    // what plays, written out (the first note of each measure's pitch)
    auto pitches = [] (const Sequence& q) {
        std::vector<int> v;
        for (const auto& e : q.events) v.push_back (e.note);
        return v;
    };
    const int C = buildSequence (s).events[0].note, D = C + 2, E = C + 4, F = C + 5;
    CHECK (pitches (performedSequence (s)) == (std::vector<int> { C, D, E, D, E, D, E, F }));
    s.loops[0].direction = PlayDirection::Backwards;
    CHECK (pitches (performedSequence (s)) == (std::vector<int> { C, E, D, E, D, E, D, F }));
    s.loops[0].direction = PlayDirection::PingPong;
    s.loops[0].passes = 4;
    CHECK (pitches (performedSequence (s)) == (std::vector<int> { C, D, E, E, D, D, E, E, D, F }));
    CHECK (performedSequence (s).length == 10 * bar);
    // backwards notes keep their place in time: each whole note fills its measure
    for (const auto& e : performedSequence (s).events) CHECK (e.start % bar == 0);
    // a second bracket, switched on
    s.loops[1].on = true;
    s.loops[1].passes = 2;
    s.loops[1].direction = PlayDirection::Backwards;
    CHECK (pitches (performedSequence (s)) == (std::vector<int> { C, D, E, E, D, D, E, E, D, F, F }));

    // the whole clip backwards: its brackets play their own way in it, then it goes on backwards; and ping-pong
    s.direction = PlayDirection::Backwards;
    CHECK (pitches (playSequence (s)) == (std::vector<int> { F, E, D, C }));
    CHECK (pitches (performedSequence (s)) == (std::vector<int> { F, F, E, D, D, E, E, D, D, E, C }));
    {
        Score d = s;
        d.loops[1].on = false;
        d.loops[0].passes = 2;
        d.loops[0].direction = PlayDirection::Forward;
        CHECK (pitches (performedSequence (d)) == (std::vector<int> { F, D, E, D, E, C }));
        d.loops[0].direction = PlayDirection::Backwards;
        CHECK (pitches (performedSequence (d)) == (std::vector<int> { F, E, D, E, D, C }));
        d.direction = PlayDirection::PingPong; // it meets the bracket both ways
        CHECK (pitches (performedSequence (d)) == (std::vector<int> { C, E, D, E, D, F, F, E, D, E, D, C }));
        d.loops[0].direction = PlayDirection::Forward;
        CHECK (pitches (performedSequence (d)) == (std::vector<int> { C, D, E, D, E, F, F, D, E, D, E, C }));
        d.loops[0].on = false;
        CHECK (pitches (performedSequence (d)) == (std::vector<int> { C, D, E, F, F, E, D, C }));
    }
    s.direction = PlayDirection::PingPong;
    CHECK (pitches (playSequence (s)) == (std::vector<int> { C, D, E, F, F, E, D, C }) && playSequence (s).length == 8 * bar);

    // a short note backwards: written 1 beat at the start of a measure, it plays in that measure's last beat
    {
        Sequence q;
        q.length = 4 * PPQ;
        q.events.push_back ({ 0, PPQ / 2, PPQ, 60, 80, 1 });
        const auto r = reverseSequence (q, 0, 4 * PPQ);
        CHECK (r.events.size() == 1 && r.events[0].start == 3 * PPQ && r.events[0].length == PPQ / 2);
    }

    // a measure put in before them moves them on; one taken out inside makes one shorter
    s.insertMeasure (0);
    CHECK (s.loops[0].from == 2 && s.loops[0].to == 3 && s.loops[1].from == 4);
    s.removeMeasure (3);
    CHECK (s.loops[0].from == 2 && s.loops[0].to == 2 && s.loops[1].from == 3 && s.loops[1].to == 3);
    // its only measure taken out: the bracket goes
    s.removeMeasure (3);
    CHECK (s.loops.size() == 1);

    // a version 10 score still reads: the button on, every bracket a Loop
    {
        auto text = scoreToText (s);
        text.replace (text.find ("score 11"), 8, "score 10");
        const auto at = text.find ("loops ");
        const auto end = text.find ("playback");
        text.replace (at, end - at, "loops 0 1\nlb 1 0 0 2 0 960 0\n");
        Score v;
        CHECK (scoreFromText (text, v) && v.loopsShown() && v.loops.size() == 1 && v.loops[0].fromTick == 960 && v.loops[0].mode == Score::BracketMode::Loop && v.loops[0].id == 1);
    }

    // what comes after a bracket: on, stop, another bracket (each time its own), and the loop button
    {
        Score q = Score::makeEmpty (2);
        for (int m = 0; m < 2; ++m)
            for (int i = 0; i < 4; ++i)
            {
                Entry e;
                e.value = 5;
                Note n;
                n.pitch.dia = 28 + m * 4 + i;
                e.notes.push_back (n);
                q.staves[0].measures[(size_t) m].layers[0].push_back (e);
            }
        std::vector<int> pitches;
        for (const auto& e : buildSequence (q).events) pitches.push_back (e.note);
        auto plays = [&] (const Score& sc) {
            std::string out;
            for (const auto& e : performedSequence (sc).events)
                for (size_t i = 0; i < pitches.size(); ++i)
                    if (pitches[i] == e.note) out += (char) ('0' + i);
            return out;
        };
        using L = Score::LoopBracket;
        using M = Score::BracketMode;
        for (int k = 0; k < 2; ++k)
        {
            L l;
            q.placeLoop (l, (1 + 3 * k) * PPQ, (3 + 3 * k) * PPQ); // notes 1 2, and 4 5
            q.loops.push_back (l);
        }
        q.tidyLoops();
        CHECK (q.loops[0].id == 1 && q.loops[1].id == 2);
        CHECK (plays (q) == "01234567");
        q.loops[0].mode = M::Once;
        CHECK (plays (q) == "012");
        q.loops[0].mode = M::Next;
        CHECK (plays (q) == "0124567"); // on to the next bracket: 3 is left out
        q.loops[0].passes = 2;
        CHECK (plays (q) == "012124567");
        q.loops[0].passes = 0;
        q.loops[1].mode = M::Next;
        CHECK (plays (q) == "0124567"); // the last one has no next: on past it
        q.loops[1].goTo = { 1, L::kGoOn };
        CHECK (plays (q) == "012451245" "67");
        q.loops[1].goTo = { 1 };
        CHECK (plays (q) == "01245"); // for ever: once round
        q.loops[1].goTo = { 1, 2, L::kGoStop };
        CHECK (plays (q) == "01245124545");
        Score back;
        CHECK (scoreFromText (scoreToText (q), back) && back.loops == q.loops && back.loops[1].id == 2 && back.loopsOn);
        q.loops[1].goTo = { 1, L::kGoOn };
        q.direction = PlayDirection::Backwards;
        q.loops[0].mode = M::Loop;
        CHECK (plays (q) == "76" "45" "12" "0"); // the second bracket, then back to the first (a bracket keeps its own direction)
        q.direction = PlayDirection::Forward;
        q.loopsOn = false;
        CHECK (! q.loopsShown() && loopSpans (q).empty() && plays (q) == "01234567");
        CHECK (scoreFromText (scoreToText (q), back) && ! back.loopsOn && back.loops.size() == 2);
        // a custom loop: its own passes and direction, then on past it, or where it was told to go
        q = back;
        q.loopsOn = true;
        q.direction = PlayDirection::Forward;
        for (auto& b : q.loops) { b.mode = M::Loop; b.passes = 0; b.goTo.clear(); }
        Score::setLoopMode (q.loops[0], M::Custom, PlayDirection::PingPong);
        CHECK (q.loops[0].custom.passes == 2 && plays (q) == "01221" "34567");
        q.loops[0].custom.passes = 3;
        q.loops[0].custom.goTo = { 2, L::kGoStop };
        q.loops[1].mode = M::Custom;
        q.loops[1].custom.passes = 1;
        q.loops[1].custom.goTo = { 1 };
        CHECK (plays (q) == "0122112" "45" "122112");
        CHECK (scoreFromText (scoreToText (q), back) && back.loops == q.loops && back.loops[0].custom.goTo.size() == 2);
        Score::nextLoopMode (q.loops[0]); // on to Loop: the custom loop is kept for the next time
        CHECK (q.loops[0].direction == PlayDirection::Forward && q.loops[0].custom.direction == PlayDirection::PingPong);
        // the button on a bracket goes through the same six as a clip's
        L l;
        std::string seen;
        for (int i = 0; i < 6; ++i) { seen += (char) ('0' + (int) l.mode * 3 + (int) l.direction); Score::nextLoopMode (l); }
        CHECK (l == L() && seen == "012369");
    }
}

static void testClipPlayModes()
{
    // play modes, Go to per pass, and links survive saving; ids stay unique
    Project p = Project::makeDefault();
    for (int k = 0; k < 3; ++k)
    {
        Clip c;
        c.score = Score::makeEmpty (1);
        p.clips.push_back (c);
    }
    p.clips[3] = p.clips[2]; // a copy keeps its id until fixIds
    CHECK (p.fixIds());
    CHECK (p.clips[2].id != p.clips[3].id && p.clips[0].id != 0);
    CHECK (! p.fixIds());

    p.clips[0].mode = PlayMode::Next;  // 1 goes on to 2
    p.clips[1].mode = PlayMode::Next;  // 2 goes back to 1 the first time, then on to 4
    p.clips[1].goTo = { p.clips[0].id, p.clips[3].id };
    p.clips[2].mode = PlayMode::Once;
    p.clips[3].mode = PlayMode::Next;  // the last clip: nowhere to go, it stops
    p.clips[2].links.push_back ({ 0x123456789abcdef0ull, 77 });
    CHECK (p.nextAfter (0) == 1);
    CHECK (p.nextAfter (1, 0) == 0 && p.nextAfter (1, 1) == 3 && p.nextAfter (1, 5) == 3);
    CHECK (p.nextAfter (2) == -1 && p.nextAfter (3) == -1);
    // a pass can go on to the next clip in the list, or stop
    p.clips[0].goTo = { p.clips[0].id, Clip::kGoNext, Clip::kGoStop };
    CHECK (p.nextAfter (0, 0) == 0 && p.nextAfter (0, 1) == 1 && p.nextAfter (0, 2) == -1 && p.nextAfter (0, 9) == -1);
    {
        Project r;
        std::string e2;
        CHECK (Project::fromText (p.toText(), r, &e2) && r.clips[0].goTo.size() == 3 && r.clips[0].goTo[1] == Clip::kGoNext);
    }
    p.clips[0].goTo.clear();
    // Graham's example: 1 goes to 2; 2 goes back to 1, then on to 3 (index 2, which plays once)
    {
        Project r = p;
        r.clips[1].goTo = { r.clips[0].id, r.clips[2].id };
        CHECK ((r.route (0) == std::vector<int> { 0, 1, 0, 1, 2 }));
        CHECK ((r.route (2) == std::vector<int> { 2 }));
        // a route that goes round for ever is written once round
        r.clips[1].goTo = { r.clips[0].id };
        CHECK ((r.route (0) == std::vector<int> { 0, 1 }));
    }

    {
        // a custom loop: its passes, then the next clip, or where it was told to go each time
        Project r = p;
        auto& c = r.clips[0];
        c.setMode (PlayMode::Custom, PlayDirection::Backwards);
        CHECK (! c.loops() && c.passes() == 2 && c.score.direction == PlayDirection::Backwards && r.nextAfter (0) == 1);
        c.custom.goTo = { r.clips[2].id, Clip::kGoStop };
        CHECK (r.nextAfter (0, 0) == 2 && r.nextAfter (0, 1) == -1 && (r.route (0) == std::vector<int> { 0, 2 }));
        Project back;
        std::string e2;
        CHECK (Project::fromText (r.toText(), back, &e2) && back.clips[0].mode == PlayMode::Custom && back.clips[0].custom == c.custom);
        c.custom.passes = 0;
        CHECK (c.loops() && r.nextAfter (0) == -1 && (r.route (0) == std::vector<int> { 0 }));
        std::string seen;
        for (int i = 0; i < 6; ++i) { c.nextMode(); seen += (char) ('0' + (int) c.mode * 3 + (int) c.score.direction); }
        CHECK (seen == "34506" ":" && c.mode == PlayMode::Custom && c.custom.passes == 0);
    }

    Project q;
    std::string err;
    CHECK (Project::fromText (p.toText(), q, &err));
    CHECK (q.clips.size() == 4 && q.clips[1].goTo.size() == 2 && q.clips[1].goTo[1] == p.clips[3].id);
    CHECK (q.clips[0].mode == PlayMode::Next && q.clips[2].mode == PlayMode::Once && q.clips[3].mode == PlayMode::Next);
    CHECK (q.clips[2].links.size() == 1 && q.clips[2].links[0].track == 0x123456789abcdef0ull && q.clips[2].links[0].clip == 77);
    CHECK (q.clips[1].id == p.clips[1].id);
    CHECK (q.toText() == p.toText());
    {
        // the track a track follows (version 9)
        Project f = p;
        f.followTrack = 0xfedcba9876543210ull;
        Project g;
        CHECK (Project::fromText (f.toText(), g, &err) && g.followTrack == 0xfedcba9876543210ull);
    }

    // a version 7 project still reads: loop on and off, and ids are given
    std::string v7 = p.toText();
    v7.replace (v7.find ("staffpaper-project 10"), 21, "staffpaper-project 7");
    v7.erase (v7.find ("follow "), v7.find ('\n', v7.find ("follow ")) - v7.find ("follow ") + 1);
    v7.replace (v7.find ("colours "), v7.find ('\n', v7.find ("colours ")) - v7.find ("colours "), "colours 0 0");
    for (size_t at; (at = v7.find ("clipplay")) != std::string::npos;)
        v7.erase (at, v7.find ('\n', at) - at + 1);
    CHECK (Project::fromText (v7, q, &err));
    CHECK (q.clips.size() == 4 && q.clips[0].id != 0 && q.clips[1].goTo.empty());
}

int main()
{
    testClipPlayModes();
    testLoopRange();
    testGridCursor();
    testSplitAndDeleteMeasures();
    testMusicXmlImport();
    testFlipStemsAndMoveLayers();
    testTypedMeters();
    testPasteVelocities();
    testKeyMapEditing();
    testPitch();
    testKeyMap();
    testEntryAndFill();
    testMultipleDots();
    testExtendSelectionByGrid();
    testAccidentals();
    testChordsRestsTies();
    testRepeats();
    testArticulations();
    testScheduler();
    testSerialization();
    testBeams();
    testClassicMacKeys();
    testLayers();
    testCopyPaste();
    testDynamics();
    testLayerSerializationAndXml();
    testGrandStaffSplitAndMove();
    testGrandStaffClefs();
    testGrandStaffOffAndOn();
    testChordAndDeleteKeys();
    testOverflowChoices();
    testDynamicsSetStartingVelocity();
    testOctaveLines();
    testFillOnLeave();
    testMidiImport();
    testDeleteMusic();
    testKeys();
    testCommandTraits();
    if (failures == 0) std::printf ("all core tests passed\n");
    return failures == 0 ? 0 : 1;
}
