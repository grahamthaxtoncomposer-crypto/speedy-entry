#include "PluginEditor.h"
#include "CustomLoopMenu.h"
#include "NumberedColours.h"

#include "Glyphs.h"

#include "staffpaper/Layout.h"
#include "staffpaper/MidiImport.h"
#include "staffpaper/MusicXml.h"
#include "staffpaper/MusicXmlImport.h"

#include <set>

using namespace staffpaper;

namespace
{
const char* kGroups[][2] = {
    { "Entering notes", "EnterValue InsertValue EnterRestValue Dot StartTuplet TupletDialog AddChordNote RemoveChordNote ToggleRest ClearToRest DeleteEntry DeleteMusic GraceNote SlashGraceNote ToggleInsertMode" },
    { "Pitch and accidentals", "SetAccidental Enharmonic RaiseHalfStep LowerHalfStep ToggleAccidental FreezeAccidental AccidentalParens" },
    { "Ties, beams, stems", "TieNext TiePrevious BreakJoinBeam ResetBeams FlatBeam FreezeStem AutoStem HideEntry" },
    { "Layers (voices)", "ToggleVoice SetLayer MoveLayers" },
    { "Articulations, slurs, dynamics (these change playback)", "Staccato Tenuto Accent SlurStart SlurEnd DynamicsMenu SetDynamic" },
    { "Staves, clefs, keys, time signatures", "OctaveLine GrandStaff SetClef KeyMenu SetKey SetMeter MeterDialog MoveToStaffAbove MoveToStaffBelow" },
    { "Moving around", "CursorUp CursorDown OctaveUp OctaveDown PrevEntry NextEntry PrevMeasure NextMeasure StaffUp StaffDown ToggleFrame PrevClip NextClip" },
    { "Selecting, copy and paste", "SelectNext SelectPrev SelectMeasure SelectAll Copy Cut Paste CopyVelocities PasteVelocities ClearSelection DeleteMusic DeleteMeasures Transpose DoubleDurations HalveDurations MoveNoteEarlier MoveNoteLater" },
    { "Loop brackets (the one under the mouse, else the one at the insertion bar)", "LoopBrackets LoopNew LoopSwitch LoopMode LoopPasses LoopDelete" },
    { "General", "Undo Redo MeasureMenu ShowCommands" },
};

juce::String friendlyKey (const KeyStroke& k)
{
    juce::String s;
#if JUCE_MAC
    if (k.mods & ModCtrl) s << juce::String (juce::CharPointer_UTF8 ("\xe2\x8c\x98"));   // ⌘
    if (k.mods & ModAlt) s << juce::String (juce::CharPointer_UTF8 ("\xe2\x8c\xa5"));    // ⌥
    if (k.mods & ModShift) s << juce::String (juce::CharPointer_UTF8 ("\xe2\x87\xa7"));  // ⇧
#else
    if (k.mods & ModCtrl) s << "Ctrl+";
    if (k.mods & ModAlt) s << "Alt+";
    if (k.mods & ModShift) s << "Shift+";
#endif
    KeyStroke bare { k.key, 0 };
    auto name = juce::String (describeKey (bare));
    if (name.length() > 1) name = name.substring (0, 1).toUpperCase() + name.substring (1);
    else name = name.toUpperCase();
    return s + name;
}

juce::String describeCommand (Command c, int arg)
{
    static const char* values[] = { "", "64th", "32nd", "16th", "eighth", "quarter", "half", "whole", "double whole" };
    switch (c)
    {
        case Command::EnterValue: return juce::String ("Enter a ") + values[juce::jlimit (1, 8, arg)];
        case Command::InsertValue: return juce::String ("Insert a ") + values[juce::jlimit (1, 8, arg)];
        case Command::EnterRestValue: return juce::String ("Enter a ") + values[juce::jlimit (1, 8, arg)] + " rest";
        case Command::StartTuplet: return "Start a tuplet of " + juce::String (arg);
        case Command::TupletDialog: return "Tuplet with any ratio...";
        case Command::SetLayer: return "Layer " + juce::String (arg);
        case Command::SetDynamic: return juce::String ("Dynamic ") + dynamicName ((Dynamic) juce::jlimit (0, 9, arg - 1));
        case Command::ToggleVoice: return "Switch between layer 1 and 2";
        case Command::ToggleFrame: return "Leave / re-enter the entry frame";
        case Command::DynamicsMenu: return "Dynamics (pppp to ffff)...";
        case Command::KeyMenu: return "Key signature (any root, major, minor or church mode)...";
        case Command::MoveNoteLater: return "Move later by one grid step";
        case Command::MoveNoteEarlier: return "Move earlier by one grid step";
        case Command::CopyVelocities: return "Copy velocities (of the selected notes)";
        case Command::PasteVelocities: return "Paste velocities (onto the selected notes, note by note)";
        case Command::DeleteMeasures: return "Delete measure (the selected measures, or this one; the music after it moves up)";
        case Command::SplitClip: return "Split clip at the insertion bar (a cut inside a measure gives each half a fitting time signature)";
        case Command::SplitClipAtMeasure: return "Split clip at the start of this measure";
        case Command::SplitClipAtMeasureEnd: return "Split clip at the end of this measure";
        case Command::MeterDialog: return "Time signature... (type any meter: 7/8, (2+3)/8, 2/8+3/8)";
        case Command::SetKey:
        {
            const int f = juce::jlimit (-7, 7, arg - 8);
            return "Key signature " + juce::String (juce::CharPointer_UTF8 (keyDisplayName (f, -1).c_str()));
        }
        case Command::SetMeter: return "Time signature " + juce::String (arg / 100) + "/" + juce::String (arg % 100);
        case Command::ShowCommands: return "Show this list";
        case Command::LoopBrackets: return "Loop: show or hide the loop brackets";
        case Command::LoopNew: return "New loop bracket (over the selection, or from the insertion bar)";
        case Command::LoopSwitch: return "Loop bracket on / off";
        case Command::LoopMode: return "Loop bracket's play mode (Loop, backwards, ping-pong, Once, Next, Custom)";
        case Command::LoopPasses: return "Loop bracket's number of passes...";
        case Command::LoopDelete: return "Delete loop bracket";
        case Command::PrevClip: return "Previous clip";
        case Command::NextClip: return "Next clip";
        case Command::SelectNext: return "Extend selection right";
        case Command::SelectPrev: return "Extend selection left";
        case Command::ToggleInsertMode: return "Insert mode on / off";
        case Command::ClearToRest: return "Turn into a rest (nothing moves)";
        case Command::DeleteEntry: return "Delete and close the gap in the measure";
        case Command::DeleteMusic: return "Delete... (asks how: turn into rests, close the gap in the measure or the whole clip)";
        case Command::ClearSelection: return "Turn the selected music into rests";
        case Command::Transpose:
        {
            static const char* t[] = { "Up a step", "Down a step", "Up a half step", "Down a half step", "Up an octave", "Down an octave" };
            return juce::String ("Transpose: ") + t[juce::jlimit (1, 6, arg) - 1];
        }
        case Command::DoubleDurations: return "Lengthen by one grid step";
        case Command::SetAccidental:
        {
            static const char* a[] = { "Double flat", "Flat", "Natural", "Sharp", "Double sharp" };
            return juce::String (a[juce::jlimit (1, 5, arg) - 1]) + " (again: back to the key)";
        }
        case Command::Enharmonic: return "Enharmonic spelling (also the whole selection)";
        case Command::OctaveLine:
        {
            static const char* o[] = { "No octave line", "8va line", "8vb line", "15ma line", "15mb line", "Automatic octave lines" };
            return o[juce::jlimit (0, 5, arg)];
        }
        case Command::FreezeStem: return "Flip stem (with the notes beamed to it; the whole selection in Select)";
        case Command::MoveLayers: return "Move layers... (move or copy the selection's layers to other layers)";
        case Command::HalveDurations: return "Shorten by one grid step";
        case Command::MoveToStaffAbove: return "Move the note to the staff above";
        case Command::MoveToStaffBelow: return "Move the note to the staff below";
        case Command::GrandStaff: return "Grand staff on / off (splits at middle C)";
        case Command::SetClef:
        {
            static const char* names[] = { "Treble", "Bass", "Alto", "Tenor", "Treble 8vb", "Treble 8va", "Bass 8vb", "Bass 8va" };
            return juce::String (names[juce::jlimit (1, 4, arg) - 1]) + " clef at the insertion bar";
        }
        default: break;
    }
    // split CamelCase
    juce::String n (commandName (c)), out;
    for (int i = 0; i < n.length(); ++i)
    {
        if (i > 0 && juce::CharacterFunctions::isUpperCase (n[i])) out << ' ';
        out << (i == 0 ? n.substring (0, 1) : n.substring (i, i + 1).toLowerCase());
    }
    return out;
}

// --------------------------------------------------------------------------- overlay panels

struct Panel : public juce::Component
{
    juce::TextButton close { "Close" };
    juce::String title;
    juce::Colour bg, fg;
    std::function<void()> onClose;

    Panel (const juce::String& t, juce::Colour b, juce::Colour f) : title (t), bg (b), fg (f)
    {
        addAndMakeVisible (close);
        close.onClick = [this] { if (onClose) onClose(); };
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (bg);
        g.setColour (fg);
        g.setFont (juce::FontOptions (HouseLook::uiFontName(), 16.0f, juce::Font::bold));
        g.drawText (title, 16, 8, getWidth() - 140, 28, juce::Justification::centredLeft);
    }
    juce::Rectangle<int> content() const { return getLocalBounds().withTrimmedTop (44).reduced (16, 8); }
    void resized() override { close.setBounds (getWidth() - 96, 10, 80, 26); }
};

// The commands and their shortcuts, editable like a notation program's key commands page:
// click + to add keys to a command, the x on a key to remove it, a search box filters by name or key.
// Keys already used elsewhere ask first (the old command loses them). Clear all / Reset to defaults ask first too.
struct KeysPanel : public Panel
{
    struct Row
    {
        enum Kind { Header, Command, Text } kind = Text;
        juce::String title;
        staffpaper::Command cmd = staffpaper::Command::None;
        int arg = 0;
    };

    struct List : public juce::Component
    {
        KeysPanel& owner;
        explicit List (KeysPanel& o) : owner (o) {}
        // hit areas worked out while painting
        struct Hit { juce::Rectangle<float> r; int row; int key; }; // key -1 = the + chip
        std::vector<Hit> hits;
        void paint (juce::Graphics& g) override { owner.paintList (g, *this); }
        void mouseUp (const juce::MouseEvent& e) override
        {
            for (const auto& h : hits)
                if (h.r.contains (e.position)) { owner.clicked (h.row, h.key); return; }
        }
        void mouseMove (const juce::MouseEvent& e) override
        {
            bool over = false;
            for (const auto& h : hits) over = over || h.r.contains (e.position);
            setMouseCursor (over ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        }
    };

    StaffPaperProcessor& proc;
    juce::TextEditor search;
    juce::TextButton clearAll { "Clear all" }, resetAll { "Reset shortcuts" }, resetButtons { "Reset palettes" }, yes { "Replace" }, no { "Cancel" };
    juce::Viewport view;
    List list { *this };
    std::vector<Row> rows, shown;
    int capturing = -1;          // the row (in shown) waiting for keys
    juce::String question;       // the confirm bar's question, empty when none
    std::function<void()> onYes; // what the confirm bar's Replace / OK does
    std::function<void()> onKeysChanged;
    // palette buttons: a command's picture sits at the start of its row; a click adds or removes it in the palettes
    std::function<std::unique_ptr<IconButton> (staffpaper::Command, int)> pictureFor;
    std::function<std::vector<int> (staffpaper::Command)> pictureArgs;
    std::function<void (staffpaper::Command, int)> togglePicture;
    std::function<void (staffpaper::Command, int, std::function<void()>)> pictureMenu;
    std::function<void()> resetPictures;
    std::vector<std::unique_ptr<IconButton>> pictures;
    static constexpr int kRowH = 34, kHeaderH = 34, kPicW = 44;

    KeysPanel (StaffPaperProcessor& p, juce::Colour b, juce::Colour f) : Panel ("Commands and shortcuts", b, f), proc (p)
    {
        search.setTextToShowWhenEmpty ("Search commands or keys", f.withAlpha (0.45f));
        search.setColour (juce::TextEditor::backgroundColourId, f.withAlpha (0.06f));
        search.setColour (juce::TextEditor::textColourId, f);
        search.setColour (juce::TextEditor::outlineColourId, f.withAlpha (0.2f));
        search.setFont (HouseLook::uiFont (14.0f, false));
        search.onTextChange = [this] { capturing = -1; filter(); };
        search.onEscapeKey = [this] { if (search.isEmpty()) { if (onClose) onClose(); } else search.clear(); filter(); };
        addAndMakeVisible (search);
        for (auto* btn : { &clearAll, &resetAll, &resetButtons, &yes, &no })
        {
            btn->setWantsKeyboardFocus (false);
            addChildComponent (*btn);
        }
        clearAll.setVisible (true);
        resetAll.setVisible (true);
        resetButtons.setVisible (true);
        resetButtons.onClick = [this] {
            ask ("Put the palettes back to the factory buttons, in every instance? Your shortcuts stay as they are.", "Reset", [this] {
                if (resetPictures) resetPictures();
                build();
            });
        };
        clearAll.onClick = [this] {
            ask ("Remove every shortcut, to start from scratch? (Reset to defaults brings them back.)", "Clear all", [this] {
                proc.keyMap.clear();
                saveKeys();
            });
        };
        resetAll.onClick = [this] {
            ask ("Put every shortcut back to the factory defaults? Your own changes are lost.", "Reset", [this] {
                proc.keyMapFile().deleteFile();
                proc.reloadKeyMap();
                changed();
            });
        };
        yes.onClick = [this] { auto f = onYes; endQuestion(); if (f) f(); };
        no.onClick = [this] { endQuestion(); };
        view.setViewedComponent (&list, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        setWantsKeyboardFocus (true);
        build();
    }

    void build()
    {
        rows.clear();
        if (proc.keyMapProblems.isNotEmpty())
        {
            rows.push_back ({ Row::Header, "Problems in your key map file", {}, 0 });
            for (const auto& l : juce::StringArray::fromLines (proc.keyMapProblems))
                if (l.isNotEmpty()) rows.push_back ({ Row::Text, l, {}, 0 });
        }
        // a command with an argument shows one row per argument that has (or had) a key
        auto defaults = KeyMap::defaults();
        auto argsOf = [&] (Command c) {
            std::set<int> args;
            for (const auto* km : { &defaults, &proc.keyMap })
                for (const auto& [k, bnd] : km->bindings())
                    if (bnd.command == c) args.insert (bnd.arg);
            return args;
        };
        std::set<std::pair<int, int>> seen;
        for (auto& grp : kGroups)
        {
            rows.push_back ({ Row::Header, grp[0], {}, 0 });
            for (const auto& name : juce::StringArray::fromTokens (grp[1], " ", ""))
            {
                const auto cmd = commandFromName (name.toStdString());
                if (cmd == Command::None) continue;
                auto args = argsOf (cmd);
                if (pictureArgs)
                    for (int a : pictureArgs (cmd)) args.insert (a);
                if (args.empty()) args.insert (0);
                for (int a : args)
                    if (seen.insert ({ (int) cmd, a }).second)
                        rows.push_back ({ Row::Command, describeCommand (cmd, a), cmd, a });
            }
        }
        rows.push_back ({ Row::Header, "Mouse", {}, 0 });
        for (const char* t : { "Entry tool: click a measure to put the insertion bar there and open the entry frame.",
                               "Selection tool: drag over music to select it (snaps to the grid), click a note, Shift-click to add.",
                               "Selection tool: Delete or Backspace asks how to delete.",
                               "Click a slur, tie, dynamic, articulation, octave line, clef, key or time signature to select it; Delete removes it.",
                               "Loop bracket: drag an end to stretch it, the middle to move it; drag beside it to draw another; right-click for its menu.",
                               "Velocity lane: drag a dot up or down; double-click resets it.",
                               "Cmd + mouse wheel zooms. Option + mouse wheel spaces the notes. Space goes to Bitwig (play / stop)." })
            rows.push_back ({ Row::Text, t, {}, 0 });
        filter();
    }

    void filter()
    {
        const auto q = search.getText().trim().toLowerCase();
        shown.clear();
        size_t header = SIZE_MAX;
        bool headerShown = false;
        for (size_t i = 0; i < rows.size(); ++i)
        {
            const auto& r = rows[i];
            if (r.kind == Row::Header) { header = i; headerShown = false; if (q.isEmpty()) shown.push_back (r); continue; }
            bool match = q.isEmpty();
            if (! match)
            {
                match = r.title.toLowerCase().contains (q);
                if (! match && r.kind == Row::Command)
                    for (const auto& k : proc.keyMap.keysFor (r.cmd, r.arg))
                        match = match || friendlyKey (k).toLowerCase().contains (q) || juce::String (describeKey (k)).contains (q);
            }
            if (! match) continue;
            if (! q.isEmpty() && ! headerShown && header != SIZE_MAX) { shown.push_back (rows[header]); headerShown = true; }
            shown.push_back (r);
        }
        layoutList();
    }

    void layoutList()
    {
        int h = 4;
        for (const auto& r : shown) h += r.kind == Row::Header ? kHeaderH : kRowH;
        list.setSize (std::max (100, view.getWidth() - view.getScrollBarThickness()), h + 8);
        // the pictures: lit when the button is in the palettes, a click adds or removes it
        pictures.clear();
        float y = 4.0f;
        for (const auto& r : shown)
        {
            if (r.kind == Row::Command && pictureFor)
                if (auto b = pictureFor (r.cmd, r.arg))
                {
                    b->setWantsKeyboardFocus (false);
                    b->setMouseClickGrabsKeyboardFocus (false);
                    b->setBounds (6, juce::roundToInt (y) + 2, kPicW - 6, kRowH - 4);
                    b->setTooltip ("Click to put this button in a palette or take it out; right-click to choose which tabs");
                    const auto cmd = r.cmd;
                    const int arg = r.arg;
                    b->onRightClick = [this, cmd, arg] {
                        juce::Component::SafePointer<KeysPanel> safe (this);
                        if (pictureMenu) pictureMenu (cmd, arg, [safe] { if (safe) safe->layoutList(); });
                    };
                    b->onClick = [this, cmd, arg] {
                        if (togglePicture) togglePicture (cmd, arg);
                        juce::Component::SafePointer<KeysPanel> safe (this);
                        juce::MessageManager::callAsync ([safe] { if (safe) safe->layoutList(); });
                    };
                    list.addAndMakeVisible (*b);
                    pictures.push_back (std::move (b));
                }
            y += r.kind == Row::Header ? kHeaderH : kRowH;
        }
        list.repaint();
    }

    void paintList (juce::Graphics& g, List& l)
    {
        l.hits.clear();
        float y = 4.0f;
        const float w = (float) l.getWidth();
        const float keysX = w * 0.55f;
        for (int i = 0; i < (int) shown.size(); ++i)
        {
            const auto& r = shown[(size_t) i];
            if (r.kind == Row::Header)
            {
                g.setColour (fg);
                g.setFont (HouseLook::uiFont (13.0f));
                g.drawText (r.title, juce::Rectangle<float> (4, y + 8, w - 8, kHeaderH - 8.0f), juce::Justification::centredLeft);
                g.setColour (fg.withAlpha (0.15f));
                g.fillRect (4.0f, y + kHeaderH - 2.0f, w - 8, 1.0f);
                y += kHeaderH;
                continue;
            }
            const auto row = juce::Rectangle<float> (0, y, w, (float) kRowH);
            if (i == capturing)
            {
                g.setColour (fg.withAlpha (0.08f));
                g.fillRoundedRectangle (row.reduced (2, 1), 6.0f);
            }
            g.setColour (r.kind == Row::Text ? fg.withAlpha (0.7f) : fg);
            g.setFont (HouseLook::uiFont (13.0f, false));
            g.drawText (r.title, row.withTrimmedLeft (r.kind == Row::Command ? (float) kPicW + 8 : 10.0f).withRight (r.kind == Row::Text ? w - 8 : keysX - 8),
                        juce::Justification::centredLeft, true);
            if (r.kind == Row::Command)
            {
                float x = keysX;
                const auto font = HouseLook::uiFont (12.5f, false);
                g.setFont (font);
                const auto keys = proc.keyMap.keysFor (r.cmd, r.arg);
                for (int k = 0; k < (int) keys.size(); ++k)
                {
                    const auto t = friendlyKey (keys[(size_t) k]);
                    const float tw = juce::GlyphArrangement::getStringWidth (font, t);
                    const auto chip = juce::Rectangle<float> (x, y + 4, tw + 30, kRowH - 8.0f);
                    if (chip.getRight() > w - 40) break;
                    g.setColour (fg.withAlpha (0.1f));
                    g.fillRoundedRectangle (chip, 5.0f);
                    g.setColour (fg);
                    g.drawText (t, chip.withTrimmedLeft (8).withWidth (tw + 2), juce::Justification::centredLeft, false);
                    // the x that removes this key
                    const auto xr = juce::Rectangle<float> (chip.getRight() - 18, chip.getY(), 16, chip.getHeight());
                    g.setColour (fg.withAlpha (0.5f));
                    const auto c = xr.getCentre();
                    g.drawLine (c.x - 3, c.y - 3, c.x + 3, c.y + 3, 1.2f);
                    g.drawLine (c.x + 3, c.y - 3, c.x - 3, c.y + 3, 1.2f);
                    l.hits.push_back ({ xr, i, k });
                    x = chip.getRight() + 6;
                }
                const auto plus = juce::Rectangle<float> (x, y + 4, i == capturing ? 190.0f : 26.0f, kRowH - 8.0f);
                g.setColour (i == capturing ? fg.withAlpha (0.18f) : fg.withAlpha (0.06f));
                g.fillRoundedRectangle (plus, 5.0f);
                g.setColour (fg.withAlpha (i == capturing ? 1.0f : 0.7f));
                g.drawText (i == capturing ? juce::String (juce::CharPointer_UTF8 ("Press the keys\xe2\x80\xa6 (Esc cancels)")) : juce::String ("+"),
                            plus, juce::Justification::centred, false);
                l.hits.push_back ({ plus, i, -1 });
            }
            y += kRowH;
        }
    }

    void clicked (int row, int key)
    {
        if (question.isNotEmpty()) return;
        const auto r = shown[(size_t) row];
        if (key >= 0)
        {
            const auto keys = proc.keyMap.keysFor (r.cmd, r.arg);
            if (key < (int) keys.size()) proc.keyMap.unbind (keys[(size_t) key]);
            capturing = -1;
            saveKeys();
            return;
        }
        capturing = capturing == row ? -1 : row;
        list.repaint();
        grabKeyboardFocus();
    }

    bool keyPressed (const juce::KeyPress& kp) override
    {
        if (question.isNotEmpty())
        {
            if (kp == juce::KeyPress::escapeKey) { endQuestion(); return true; }
            if (kp == juce::KeyPress::returnKey) { yes.triggerClick(); return true; }
            return true;
        }
        if (capturing < 0)
        {
            if (kp == juce::KeyPress::escapeKey) { if (onClose) onClose(); return true; }
            return false;
        }
        if (kp == juce::KeyPress::escapeKey && ! kp.getModifiers().isAnyModifierKeyDown()) { capturing = -1; list.repaint(); return true; }
        const auto candidates = StaffView::keyCandidates (kp);
        if (candidates.empty()) return true;
        const auto k = candidates.front();
        const auto r = shown[(size_t) capturing];
        const auto old = proc.keyMap.lookup (k);
        auto assign = [this, k, r] {
            proc.keyMap.bind (k, { r.cmd, r.arg });
            capturing = -1;
            saveKeys();
        };
        if (old.command == Command::None || (old.command == r.cmd && old.arg == r.arg)) { assign(); return true; }
        ask (friendlyKey (k) + " is used by \"" + describeCommand (old.command, old.arg) + "\". Using it here removes it from \""
                 + describeCommand (old.command, old.arg) + "\".",
             "Replace", assign);
        return true;
    }

    void ask (const juce::String& q, const juce::String& okText, std::function<void()> f)
    {
        question = q;
        onYes = std::move (f);
        yes.setButtonText (okText);
        yes.setVisible (true);
        no.setVisible (true);
        resized();
        repaint();
        grabKeyboardFocus();
    }

    void endQuestion()
    {
        question.clear();
        onYes = nullptr;
        yes.setVisible (false);
        no.setVisible (false);
        resized();
        repaint();
    }

    // the user's map, written whole so that removed defaults stay removed
    void saveKeys()
    {
        auto f = proc.keyMapFile();
        f.getParentDirectory().createDirectory();
        f.replaceWithText (proc.keyMap.saveComplete());
        proc.keyMapProblems.clear();
        changed();
    }

    void changed()
    {
        build();
        if (onKeysChanged) onKeysChanged();
    }

    void paint (juce::Graphics& g) override
    {
        Panel::paint (g);
        if (question.isNotEmpty())
        {
            auto bar = questionArea().toFloat();
            g.setColour (fg.withAlpha (0.08f));
            g.fillRoundedRectangle (bar, 8.0f);
            g.setColour (fg);
            g.setFont (HouseLook::uiFont (13.0f, false));
            g.drawFittedText (question, bar.reduced (12, 4).withTrimmedRight (200).toNearestInt(), juce::Justification::centredLeft, 2);
        }
    }

    juce::Rectangle<int> questionArea() const { return content().removeFromTop (34 + 8 + 44).withTrimmedTop (42); }

    void resized() override
    {
        Panel::resized();
        auto r = content();
        auto top = r.removeFromTop (34);
        resetButtons.setBounds (top.removeFromRight (130).reduced (0, 2));
        top.removeFromRight (8);
        resetAll.setBounds (top.removeFromRight (130).reduced (0, 2));
        top.removeFromRight (8);
        clearAll.setBounds (top.removeFromRight (100).reduced (0, 2));
        top.removeFromRight (16);
        search.setBounds (top.reduced (0, 1));
        r.removeFromTop (8);
        if (question.isNotEmpty())
        {
            auto bar = r.removeFromTop (44);
            r.removeFromTop (8);
            auto btns = bar.reduced (8, 8);
            no.setBounds (btns.removeFromRight (80));
            btns.removeFromRight (8);
            yes.setBounds (btns.removeFromRight (100));
        }
        view.setBounds (r);
        layoutList();
    }
};

struct SettingsPanel : public Panel
{
    struct Row
    {
        std::unique_ptr<juce::Label> label;
        std::unique_ptr<juce::Slider> slider;
        bool dynamics = false;
    };
    std::vector<Row> rows;
    juce::ToggleButton allClips { "Apply to all clips" }, midiEntry { "Enter pitches from a MIDI keyboard" },
        midiThru { "Pass MIDI input through to the instrument" };
    juce::Label offsetLabel;
    juce::Slider offset;
    juce::TextButton classical { "Classical defaults" };
    juce::Label overflowLabel, deleteLabel, spacingLabel, lengthLabel;
    juce::Slider spacing;
    std::function<void (float)> setNoteSpacing;
    juce::ComboBox overflowBox, deleteBox, lengthBox;
    std::function<void (int)> setOverflow, setDeleteMode, setLengthMode;
    StaffPaperProcessor& proc;
    std::function<void()> onChanged;
    std::function<bool()> getMidiEntry;
    std::function<void (bool)> setMidiEntry;
    // the track shown: its clip's playback (or all its clips') and its own settings
    std::function<void (const std::function<void (PlaybackSettings&)>&, bool allClips)> applyPlayback;
    std::function<void (const std::function<void (TrackSettings&)>&)> changeTrack;
    // its colours: the track's own, the playhead's and the loop brackets' (automatic = from the track's)
    struct ColourRow
    {
        juce::Label label;
        ColourStrip strip;
        juce::ToggleButton automatic { "Automatic" };
    };
    std::array<ColourRow, 3> colours;
    juce::Label colourTitle;
    std::function<int (int row)> colourShown, colourPicked; // the number drawn; the number picked (0 = automatic)
    std::function<void (int row, int n)> setColourNumber;
    juce::Component body; // everything under the title: scrolls when the window is too low for it
    juce::Viewport view;

    SettingsPanel (StaffPaperProcessor& p, juce::Colour b, juce::Colour f, const juce::String& title,
                   const PlaybackSettings& pb, const TrackSettings& track)
        : Panel (title, b, f), proc (p)
    {
        addRow ("Ordinary notes length (%)", 30, 100, pb.normalLength * 100, [] (PlaybackSettings& s, double v) { s.normalLength = v / 100; });
        addRow ("Staccato length (%)", 10, 90, pb.staccatoLength * 100, [] (PlaybackSettings& s, double v) { s.staccatoLength = v / 100; });
        addRow ("Staccato velocity change", -40, 20, pb.staccatoVelocity, [] (PlaybackSettings& s, double v) { s.staccatoVelocity = (int) v; });
        addRow ("Tenuto length (%)", 70, 110, pb.tenutoLength * 100, [] (PlaybackSettings& s, double v) { s.tenutoLength = v / 100; });
        addRow ("Slur overlap (%)", 0, 30, pb.legatoOverlap * 100, [] (PlaybackSettings& s, double v) { s.legatoOverlap = v / 100; });
        addRow ("Last note of a slur length (%)", 30, 100, pb.slurEndLength * 100, [] (PlaybackSettings& s, double v) { s.slurEndLength = v / 100; });
        addRow ("First note of a slur velocity change", -20, 30, pb.slurStartVelocity, [] (PlaybackSettings& s, double v) { s.slurStartVelocity = (int) v; });
        addRow ("Last note of a slur velocity change", -40, 10, pb.slurEndVelocity, [] (PlaybackSettings& s, double v) { s.slurEndVelocity = (int) v; });
        addRow ("Base velocity", 1, 127, pb.velocity, [] (PlaybackSettings& s, double v) { s.velocity = (int) v; });
        addRow ("Accent velocity boost", 0, 60, pb.accentBoost, [] (PlaybackSettings& s, double v) { s.accentBoost = (int) v; });
        for (int d = 0; d < (int) Dynamic::Count; ++d)
            addRow (juce::String (dynamicName ((Dynamic) d)) + " velocity", 1, 127, pb.dynamicVelocity[(size_t) d],
                    [d] (PlaybackSettings& s, double v) { s.dynamicVelocity[(size_t) d] = (int) v; }, true);

        for (auto* t : { &allClips, &midiEntry, &midiThru })
        {
            t->setColour (juce::ToggleButton::textColourId, f);
            t->setColour (juce::ToggleButton::tickColourId, f);
            t->setColour (juce::ToggleButton::tickDisabledColourId, f.withAlpha (0.5f));
            body.addAndMakeVisible (*t);
        }
        midiThru.setToggleState (track.midiThru, juce::dontSendNotification);
        midiThru.onClick = [this] {
            const bool on = midiThru.getToggleState();
            if (changeTrack) changeTrack ([on] (TrackSettings& t) { t.midiThru = on; });
        };
        midiEntry.onClick = [this] { if (setMidiEntry) setMidiEntry (midiEntry.getToggleState()); };

        offsetLabel.setText ("Song clip starts at Bitwig bar", juce::dontSendNotification);
        offsetLabel.setColour (juce::Label::textColourId, f);
        offset.setRange (1, 999, 1);
        offset.setValue (track.offsetBars + 1, juce::dontSendNotification);
        offset.setSliderStyle (juce::Slider::IncDecButtons);
        offset.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 60, 24);
        offset.onValueChange = [this] {
            const double bars = offset.getValue() - 1;
            if (changeTrack) changeTrack ([bars] (TrackSettings& t) { t.offsetBars = bars; });
        };
        body.addAndMakeVisible (offsetLabel);
        body.addAndMakeVisible (offset);

        overflowLabel.setText ("When a note doesn't fit in the measure", juce::dontSendNotification);
        overflowLabel.setColour (juce::Label::textColourId, f);
        for (auto [id, text] : { std::pair<int, const char*> { 1, "Ask each time" }, { 2, "Push into the next measure" }, { 3, "Push everything to the end of the clip" },
                                 { 4, "Change the time signature (to one that fits)" }, { 5, "Leave the measure too full" } })
            overflowBox.addItem (text, id);
        overflowBox.setSelectedId (proc.overflow + 1, juce::dontSendNotification);
        overflowBox.onChange = [this] { if (setOverflow) setOverflow (overflowBox.getSelectedId() - 1); };
        body.addAndMakeVisible (overflowLabel);
        body.addAndMakeVisible (overflowBox);

        deleteLabel.setText ("When you delete notes", juce::dontSendNotification);
        deleteLabel.setColour (juce::Label::textColourId, f);
        for (auto [id, text] : { std::pair<int, const char*> { 1, "Ask each time" }, { 2, "Turn into rests" }, { 3, "Close the gap in the measure" },
                                 { 4, "Close the gap in the whole clip" } })
            deleteBox.addItem (text, id);
        deleteBox.setSelectedId (proc.deleteMode + 1, juce::dontSendNotification);
        deleteBox.onChange = [this] { if (setDeleteMode) setDeleteMode (deleteBox.getSelectedId() - 1); };
        body.addAndMakeVisible (deleteLabel);
        body.addAndMakeVisible (deleteBox);

        lengthLabel.setText ("When a note gets longer or moves (Lengthen, Shorten, Move later / earlier)", juce::dontSendNotification);
        lengthLabel.setColour (juce::Label::textColourId, f);
        lengthBox.addItem ("Push the music after it (a too-full measure asks)", 1);
        lengthBox.addItem ("Write over the notes after it", 2);
        lengthBox.setSelectedId (proc.lengthMode + 1, juce::dontSendNotification);
        lengthBox.onChange = [this] { if (setLengthMode) setLengthMode (lengthBox.getSelectedId() - 1); };
        body.addAndMakeVisible (lengthLabel);
        body.addAndMakeVisible (lengthBox);

        spacingLabel.setText ("Note spacing (%): tight ... spread out (Option + mouse wheel too)", juce::dontSendNotification);
        spacingLabel.setColour (juce::Label::textColourId, f);
        spacing.setSliderStyle (juce::Slider::LinearHorizontal);
        spacing.setTextBoxStyle (juce::Slider::TextBoxRight, false, 50, 22);
        spacing.setRange (30, 300, 1);
        spacing.setSkewFactorFromMidPoint (100);
        spacing.setDoubleClickReturnValue (true, 100);
        spacing.setScrollWheelEnabled (false);
        spacing.setValue (proc.noteSpacing * 100, juce::dontSendNotification);
        spacing.onValueChange = [this] { if (setNoteSpacing) setNoteSpacing ((float) spacing.getValue() / 100.0f); };
        body.addAndMakeVisible (spacingLabel);
        body.addAndMakeVisible (spacing);

        classical.onClick = [this] {
            const PlaybackSettings d;
            std::vector<double> vals { d.normalLength * 100, d.staccatoLength * 100, (double) d.staccatoVelocity, d.tenutoLength * 100,
                                       d.legatoOverlap * 100, d.slurEndLength * 100, (double) d.slurStartVelocity, (double) d.slurEndVelocity,
                                       (double) d.velocity, (double) d.accentBoost };
            for (int v : d.dynamicVelocity) vals.push_back (v);
            for (size_t i = 0; i < rows.size() && i < vals.size(); ++i) rows[i].slider->setValue (vals[i], juce::sendNotificationSync);
        };
        body.addAndMakeVisible (classical);

        colourTitle.setText ("Colours", juce::dontSendNotification);
        colourTitle.setFont (HouseLook::uiFont (15.0f).boldened());
        colourTitle.setColour (juce::Label::textColourId, f);
        body.addAndMakeVisible (colourTitle);
        const char* names[] = { "This track", "Playhead", "Loop bracket" };
        for (int i = 0; i < (int) colours.size(); ++i)
        {
            auto& c = colours[(size_t) i];
            c.label.setText (names[i], juce::dontSendNotification);
            c.label.setColour (juce::Label::textColourId, f);
            c.strip.setColour (juce::Label::textColourId, f);
            c.strip.swatch = 34.0f;
            c.strip.gap = 6.0f;
            c.strip.onPick = [this, i] (int n) {
                if (setColourNumber) setColourNumber (i, n);
                refreshColours (false);
            };
            body.addAndMakeVisible (c.label);
            body.addAndMakeVisible (c.strip);
            if (i == 0) continue; // the track's own colour is always a picked one
            c.automatic.setColour (juce::ToggleButton::textColourId, f);
            c.automatic.setColour (juce::ToggleButton::tickColourId, f);
            c.automatic.setColour (juce::ToggleButton::tickDisabledColourId, f.withAlpha (0.5f));
            c.automatic.onClick = [this, i] {
                // automatic, or the colour it has now kept as it is
                const bool on = colours[(size_t) i].automatic.getToggleState();
                if (setColourNumber && colourShown) setColourNumber (i, on ? 0 : colourShown (i));
                refreshColours (true);
            };
            body.addAndMakeVisible (c.automatic);
        }
        view.setViewedComponent (&body, false);
        view.setScrollBarsShown (true, false);
        Panel::addAndMakeVisible (view);
    }

    // the strips as the colours are now; centred on them when the panel opens or a colour follows the track again
    void refreshColours (bool centre)
    {
        if (! colourShown || ! colourPicked) return;
        for (int i = 0; i < (int) colours.size(); ++i)
        {
            auto& c = colours[(size_t) i];
            const int n = colourShown (i);
            const bool automatic = i > 0 && colourPicked (i) == 0;
            if (centre || (automatic && n != c.strip.current)) c.strip.centreOn (n);
            c.strip.current = n;
            c.automatic.setToggleState (automatic, juce::dontSendNotification);
            c.strip.repaint();
        }
    }

    void refreshToggles() { if (getMidiEntry) midiEntry.setToggleState (getMidiEntry(), juce::dontSendNotification); }

    void changed()
    {
        if (onChanged) onChanged();
    }

    void addRow (const juce::String& name, double lo, double hi, double value, std::function<void (PlaybackSettings&, double)> apply, bool dyn = false)
    {
        Row r;
        r.dynamics = dyn;
        r.label = std::make_unique<juce::Label> ("", name);
        r.label->setColour (juce::Label::textColourId, fg);
        r.slider = std::make_unique<juce::Slider> (juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
        r.slider->setRange (lo, hi, 1);
        r.slider->setValue (value, juce::dontSendNotification);
        r.slider->setScrollWheelEnabled (false); // the wheel scrolls the panel
        r.slider->setTextBoxStyle (juce::Slider::TextBoxRight, false, 50, 22);
        auto* s = r.slider.get();
        s->onValueChange = [this, s, apply] {
            const double v = s->getValue();
            if (applyPlayback) applyPlayback ([apply, v] (PlaybackSettings& pb) { apply (pb, v); }, allClips.getToggleState());
        };
        body.addAndMakeVisible (*r.label);
        body.addAndMakeVisible (*r.slider);
        rows.push_back (std::move (r));
    }

    void resized() override
    {
        Panel::resized();
        view.setBounds (content());
        // the colours go above the two columns of sliders
        const int slidersH = 10 * 26 + 8 + 28, coloursH = 26 + 3 * 42 + 16, rightH = 420;
        const int needed = std::max (slidersH + coloursH, rightH);
        const bool scrolls = needed > view.getHeight();
        body.setSize (view.getWidth() - (scrolls ? view.getScrollBarThickness() + 4 : 0), std::max (needed, view.getHeight()));
        auto r = body.getLocalBounds();
        auto left = r.removeFromLeft (juce::jmin (470, r.getWidth() * 4 / 10));
        r.removeFromLeft (20);
        auto middle = r.removeFromLeft (juce::jmin (300, r.getWidth() / 2));
        auto above = left.removeFromTop (coloursH).withRight (middle.getRight());
        middle.removeFromTop (coloursH);
        r.removeFromLeft (20);
        for (auto& row : rows)
        {
            auto& col = row.dynamics ? middle : left;
            auto line = col.removeFromTop (26);
            row.label->setBounds (line.removeFromLeft (row.dynamics ? 110 : 230));
            row.slider->setBounds (line);
        }
        left.removeFromTop (8);
        classical.setBounds (left.removeFromTop (28).removeFromLeft (170));
        colourTitle.setBounds (above.removeFromTop (26));
        for (auto& c : colours)
        {
            auto line = above.removeFromTop (42);
            c.label.setBounds (line.removeFromLeft (100));
            c.automatic.setBounds (line.removeFromRight (110));
            line.removeFromRight (10);
            c.strip.setBounds (line);
        }
        for (auto* t : { &allClips, &midiEntry, &midiThru })
            t->setBounds (r.removeFromTop (28));
        r.removeFromTop (8);
        offsetLabel.setBounds (r.removeFromTop (24));
        offset.setBounds (r.removeFromTop (28).removeFromLeft (160));
        r.removeFromTop (12);
        overflowLabel.setBounds (r.removeFromTop (24));
        overflowBox.setBounds (r.removeFromTop (30).removeFromLeft (260));
        r.removeFromTop (12);
        deleteLabel.setBounds (r.removeFromTop (24));
        deleteBox.setBounds (r.removeFromTop (30).removeFromLeft (260));
        r.removeFromTop (12);
        lengthLabel.setBounds (r.removeFromTop (24));
        lengthBox.setBounds (r.removeFromTop (30).removeFromLeft (340));
        r.removeFromTop (12);
        spacingLabel.setBounds (r.removeFromTop (24));
        spacing.setBounds (r.removeFromTop (28).removeFromLeft (300));
    }
};
// The window that asks what to do with a note that doesn't fit in the measure.
struct OverflowPanel : public juce::Component
{
    using O = Editor::Overflow;
    struct Choice
    {
        O what;
        juce::String key, title, detail;
    };
    std::vector<Choice> choices;
    std::vector<std::unique_ptr<IconButton>> buttons;
    juce::TextEditor num, den;
    IconButton apply { Icon::None, "Use this time signature" };
    juce::ToggleButton always { "Do this every time (you can change it in Settings)" };
    std::function<void (O, bool, TimeSig)> onChoice; // O::Ask = cancel
    HouseLook& look;
    juce::Rectangle<int> card;
    int measureNumber;

    OverflowPanel (HouseLook& l, TimeSig fits, int measure) : look (l), measureNumber (measure)
    {
        choices = {
            { O::Tie, "1", "Push into the next measure", "The rest goes into the next measure, tied; its music moves along (asks again if that one is too full)" },
            { O::Push, "2", "Push everything to the end of the clip", "The rest goes on, tied, and all the music after it moves along; measures are added at the end" },
            { O::Meter, "3", "Change the time signature", "For this measure only; the next one goes back. Type any time signature:" },
            { O::Leave, "4", "Leave the measure too full", "Sort it out later" },
            { O::Ask, "Esc", "Cancel", "Take the note back out" },
        };
        for (auto& c : choices)
        {
            auto b = std::make_unique<IconButton> (Icon::None, c.title);
            b->setWantsKeyboardFocus (false);
            b->setTooltip (c.detail);
            const auto what = c.what;
            b->onClick = [this, what] {
                if (what == O::Meter) editMeter();
                else choose (what);
            };
            addAndMakeVisible (*b);
            buttons.push_back (std::move (b));
        }
        for (auto* t : { &num, &den })
        {
            t->setInputRestrictions (2, "0123456789");
            t->setJustification (juce::Justification::centred);
            t->setFont (HouseLook::uiFont (15.0f));
            t->setSelectAllWhenFocused (true);
            t->onReturnKey = [this] { useMeter(); };
            t->onEscapeKey = [this] { choose (O::Ask); };
            addAndMakeVisible (*t);
        }
        num.setText (juce::String (fits.num), false);
        den.setText (juce::String (fits.den), false);
        apply.setWantsKeyboardFocus (false);
        apply.onClick = [this] { useMeter(); };
        addAndMakeVisible (apply);
        always.setWantsKeyboardFocus (false);
        addAndMakeVisible (always);
        setWantsKeyboardFocus (true);
    }

    void editMeter()
    {
        num.grabKeyboardFocus();
        num.selectAll();
    }

    void useMeter()
    {
        static const int dens[] = { 1, 2, 4, 8, 16, 32, 64 };
        const int n = num.getText().getIntValue();
        const int d = den.getText().getIntValue();
        const bool ok = n >= 1 && n <= 99 && std::find (std::begin (dens), std::end (dens), d) != std::end (dens);
        if (! ok)
        {
            den.grabKeyboardFocus(); // the bottom number must be 1, 2, 4, 8, 16, 32 or 64
            return;
        }
        if (onChoice) onChoice (O::Meter, always.getToggleState(), TimeSig { n, d });
    }

    void choose (O what)
    {
        if (onChoice) onChoice (what, always.getToggleState(), TimeSig {});
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey) { choose (O::Ask); return true; }
        if (k == juce::KeyPress::returnKey) { choose (O::Tie); return true; }
        const auto c = k.getTextCharacter();
        if (c == '3') { editMeter(); return true; }
        if (c >= '1' && c <= '4') { choose (choices[(size_t) (c - '1')].what); return true; }
        return true; // nothing else gets through while we ask
    }

    void paint (juce::Graphics& g) override
    {
        const auto& p = look.palette();
        g.fillAll (juce::Colours::black.withAlpha (look.isDark() ? 0.45f : 0.2f));
        auto r = card.toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (r.translated (0, 4).expanded (2), 14.0f);
        g.setColour (p.panel);
        g.fillRoundedRectangle (r, 12.0f);
        g.setColour (p.line);
        g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
        g.setColour (p.ink);
        g.setFont (HouseLook::uiFont (16.0f));
        g.drawText ("This doesn't fit in measure " + juce::String (measureNumber), card.reduced (20, 0).withHeight (52).withY (card.getY() + 6),
                    juce::Justification::centredLeft);
        g.setColour (p.muted);
        g.setFont (HouseLook::uiFont (12.0f, false));
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            const auto b = buttons[i]->getBounds();
            g.drawText (choices[i].key, b.getRight() + 8, b.getY(), 40, b.getHeight(), juce::Justification::centredLeft);
            g.drawText (choices[i].detail, card.getX() + 20, b.getBottom() + 1, card.getWidth() - 40, 16, juce::Justification::centredLeft);
        }
        // the slash between the meter's numbers
        g.setColour (p.ink);
        g.setFont (HouseLook::uiFont (18.0f));
        g.drawText ("/", num.getRight(), num.getY(), den.getX() - num.getRight(), num.getHeight(), juce::Justification::centred);
    }

    void resized() override
    {
        const int rowH = 52, meterRow = 40;
        card = getLocalBounds().withSizeKeepingCentre (std::min (620, getWidth() - 20),
                                                       std::min (getHeight() - 10, 60 + (int) buttons.size() * rowH + meterRow + 44));
        auto r = card.reduced (20, 0).withTrimmedTop (58);
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            buttons[i]->setBounds (r.removeFromTop (32).withWidth (r.getWidth() - 50));
            r.removeFromTop (20);
            if (choices[i].what == O::Meter)
            {
                auto m = r.removeFromTop (meterRow).withTrimmedBottom (8);
                num.setBounds (m.removeFromLeft (46));
                m.removeFromLeft (22);
                den.setBounds (m.removeFromLeft (46));
                m.removeFromLeft (12);
                apply.setBounds (m.removeFromLeft (150));
            }
        }
        always.setBounds (r.removeFromTop (28));
    }
};

// The window that asks how to delete notes: the same look and wording as the one above.
struct DeletePanel : public juce::Component
{
    using D = Editor::DeleteMode;
    struct Choice
    {
        D what;
        juce::String key, title, detail;
    };
    std::vector<Choice> choices;
    std::vector<std::unique_ptr<IconButton>> buttons;
    juce::ToggleButton always { "Do this every time (you can change it in Settings)" };
    std::function<void (D, bool)> onChoice; // D::Ask = cancel
    HouseLook& look;
    juce::Rectangle<int> card;
    juce::String heading;

    DeletePanel (HouseLook& l, const juce::String& what) : look (l), heading ("Delete " + what)
    {
        choices = {
            { D::Rests, "1", "Turn into rests", "Same length; nothing moves" },
            { D::CloseMeasure, "2", "Close the gap in the measure", "The music after it in the measure moves left; rests fill the end of the measure" },
            { D::CloseClip, "3", "Close the gap in the whole clip", "All the music after it moves left and is barred again, to the end of the clip" },
            { D::Ask, "Esc", "Cancel", "Keep the music as it is" },
        };
        for (auto& c : choices)
        {
            auto b = std::make_unique<IconButton> (Icon::None, c.title);
            b->setWantsKeyboardFocus (false);
            b->setTooltip (c.detail);
            const auto what = c.what;
            b->onClick = [this, what] { choose (what); };
            addAndMakeVisible (*b);
            buttons.push_back (std::move (b));
        }
        always.setWantsKeyboardFocus (false);
        addAndMakeVisible (always);
        setWantsKeyboardFocus (true);
    }

    void choose (D what)
    {
        if (onChoice) onChoice (what, always.getToggleState());
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey) { choose (D::Ask); return true; }
        if (k == juce::KeyPress::returnKey) { choose (D::Rests); return true; }
        const auto c = k.getTextCharacter();
        if (c >= '1' && c <= '3') { choose (choices[(size_t) (c - '1')].what); return true; }
        return true; // nothing else gets through while we ask
    }

    void paint (juce::Graphics& g) override
    {
        const auto& p = look.palette();
        g.fillAll (juce::Colours::black.withAlpha (look.isDark() ? 0.45f : 0.2f));
        auto r = card.toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (r.translated (0, 4).expanded (2), 14.0f);
        g.setColour (p.panel);
        g.fillRoundedRectangle (r, 12.0f);
        g.setColour (p.line);
        g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
        g.setColour (p.ink);
        g.setFont (HouseLook::uiFont (16.0f));
        g.drawText (heading, card.reduced (20, 0).withHeight (52).withY (card.getY() + 6), juce::Justification::centredLeft);
        g.setColour (p.muted);
        g.setFont (HouseLook::uiFont (12.0f, false));
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            const auto b = buttons[i]->getBounds();
            g.drawText (choices[i].key, b.getRight() + 8, b.getY(), 40, b.getHeight(), juce::Justification::centredLeft);
            g.drawText (choices[i].detail, card.getX() + 20, b.getBottom() + 1, card.getWidth() - 40, 16, juce::Justification::centredLeft);
        }
    }

    void resized() override
    {
        const int rowH = 52;
        card = getLocalBounds().withSizeKeepingCentre (std::min (620, getWidth() - 20),
                                                       std::min (getHeight() - 10, 60 + (int) buttons.size() * rowH + 44));
        auto r = card.reduced (20, 0).withTrimmedTop (58);
        for (auto& b : buttons)
        {
            b->setBounds (r.removeFromTop (32).withWidth (r.getWidth() - 50));
            r.removeFromTop (20);
        }
        always.setBounds (r.removeFromTop (28));
    }
};

struct MeterPanel : public juce::Component
{
    // Type a time signature: 7/8, (2+3)/8, 2/8+3/8, 3/4*2 ... It reads as you type.
    juce::TextEditor field;
    IconButton ok { Icon::None, "Set" }, cancel { Icon::None, "Cancel" };
    std::function<void (const std::string&)> onDone;
    std::function<void()> onCancel;
    HouseLook& look;
    juce::Rectangle<int> card;
    int measure;
    juce::String verdict;
    bool valid = false;

    MeterPanel (HouseLook& l, const TimeSig& current, int measureNumber) : look (l), measure (measureNumber)
    {
        field.setFont (HouseLook::uiFont (22.0f));
        field.setJustification (juce::Justification::centred);
        field.setText (juce::String (juce::CharPointer_UTF8 (meterLabel (current).c_str())), false);
        field.setSelectAllWhenFocused (true);
        field.onTextChange = [this] { check(); };
        field.onReturnKey = [this] { done(); };
        field.onEscapeKey = [this] { if (onCancel) onCancel(); };
        addAndMakeVisible (field);
        ok.onClick = [this] { done(); };
        cancel.onClick = [this] { if (onCancel) onCancel(); };
        for (auto* b : { &ok, &cancel }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (*b); }
        check();
    }

    TimeSig shown;      // the last meter that read correctly: the preview keeps it while you type
    juce::String shownText;

    void check()
    {
        TimeSig t;
        std::string error;
        valid = parseMeter (field.getText().toStdString(), t, error);
        if (! valid) verdict = juce::String (juce::CharPointer_UTF8 (error.c_str()));
        else
        {
            shown = t;
            verdict = juce::String (t.num) + "/" + juce::String (t.den);
            if (! t.parts.empty())
            {
                verdict << ", beamed ";
                for (size_t k = 0; k < t.parts.size(); ++k)
                    verdict << (k ? " + " : "") << t.parts[k].first << "/" << t.parts[k].second;
            }
        }
        ok.setEnabled (valid);
        repaint();
    }

    void done()
    {
        if (valid && onDone) onDone (field.getText().toStdString());
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey) { if (onCancel) onCancel(); return true; }
        if (k == juce::KeyPress::returnKey) { done(); return true; }
        return true;
    }

    juce::Rectangle<int> previewArea() const
    {
        return card.reduced (20, 0).withTrimmedTop (58 + 44 + 14).withHeight (196);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& p = look.palette();
        g.fillAll (juce::Colours::black.withAlpha (look.isDark() ? 0.45f : 0.2f));
        auto r = card.toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (r.translated (0, 4).expanded (2), 14.0f);
        g.setColour (p.panel);
        g.fillRoundedRectangle (r, 12.0f);
        g.setColour (p.line);
        g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
        g.setColour (p.ink);
        g.setFont (HouseLook::uiFont (16.0f));
        g.drawText ("Time signature from measure " + juce::String (measure), card.reduced (20, 0).withHeight (52).withY (card.getY() + 6),
                    juce::Justification::centredLeft);

        // The preview: a short staff with a clef and the time signature, drawn as the score draws it.
        const auto box = previewArea().toFloat();
        g.setColour (p.page);
        g.fillRoundedRectangle (box, 10.0f);
        const float space = 20.0f;
        const float middle = std::round (box.getCentreY());
        const float left = box.getX() + 24.0f, right = box.getRight() - 24.0f;
        const auto ink = valid ? p.ink : p.ink.withAlpha (0.35f);
        g.setColour (p.ink.withAlpha (0.6f));
        for (int k = -2; k <= 2; ++k) g.fillRect (left, middle + k * space - 0.5f, right - left, 1.0f);
        g.fillRect (right - 1.0f, middle - 2 * space, 1.5f, 4 * space);
        g.setColour (ink);
        g.setFont (MusicFont::forStaffSpace (space));
        g.drawSingleLineText (juce::String::charToString (Glyph::gClef), juce::roundToInt (left + space * 0.6f), juce::roundToInt (middle + space));
        const float clefEnd = left + space * 3.6f;
        const float w = timeSignatureWidth (shown, space);
        const float x = std::max (clefEnd, std::min (clefEnd + space * 0.6f, right - w - space));
        drawTimeSignature (g, shown, space, x, middle);

        g.setColour (valid ? p.ink : p.muted);
        g.setFont (HouseLook::uiFont (14.0f, false));
        g.drawText (verdict, previewArea().translated (0, previewArea().getHeight() + 8).withHeight (22), juce::Justification::centred);
        g.setColour (p.muted);
        g.setFont (HouseLook::uiFont (12.0f, false));
        g.drawFittedText (juce::String (juce::CharPointer_UTF8 (
                              "Any fraction: 7/8, (2+3)/8 or 2/8+3/8 (beamed by their parts), 3/4\xc3\x97" "2, (9/8)\xe2\x88\x92(1/8)... "
                              "Use + \xe2\x88\x92 \xc3\x97 (or x, *) \xc3\xb7 (or :) / and brackets.")),
                          card.getX() + 20, ok.getY() - 46, card.getWidth() - 40, 38, juce::Justification::topLeft, 2);
    }

    void resized() override
    {
        card = getLocalBounds().withSizeKeepingCentre (std::min (560, getWidth() - 20), std::min (getHeight() - 10, 456));
        auto r = card.reduced (20, 0).withTrimmedTop (58);
        field.setBounds (r.removeFromTop (44));
        auto buttons = card.reduced (20, 14).removeFromBottom (32);
        cancel.setBounds (buttons.removeFromRight (100));
        buttons.removeFromRight (8);
        ok.setBounds (buttons.removeFromRight (100));
    }
};

// Any number of passes for a loop bracket or a clip's custom loop.
struct PassesPanel : public juce::Component
{
    juce::TextEditor field;
    IconButton ok { Icon::None, "Set" }, cancel { Icon::None, "Cancel" };
    std::function<void (int)> onDone;
    std::function<void()> onCancel;
    HouseLook& look;
    juce::Rectangle<int> card;

    PassesPanel (HouseLook& l, int now) : look (l)
    {
        field.setFont (HouseLook::uiFont (22.0f));
        field.setJustification (juce::Justification::centred);
        field.setInputRestrictions (4, "0123456789");
        field.setText (juce::String (std::max (1, now)), false);
        field.setSelectAllWhenFocused (true);
        field.onTextChange = [this] { ok.setEnabled (value() > 0); };
        field.onReturnKey = [this] { done(); };
        field.onEscapeKey = [this] { if (onCancel) onCancel(); };
        addAndMakeVisible (field);
        ok.onClick = [this] { done(); };
        cancel.onClick = [this] { if (onCancel) onCancel(); };
        for (auto* b : { &ok, &cancel }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (*b); }
    }

    int value() const { return juce::jlimit (0, kMaxPasses, field.getText().getIntValue()); }
    void done() { if (value() > 0 && onDone) onDone (value()); }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey) { if (onCancel) onCancel(); }
        else if (k == juce::KeyPress::returnKey) done();
        return true;
    }

    void paint (juce::Graphics& g) override
    {
        const auto& p = look.palette();
        g.fillAll (juce::Colours::black.withAlpha (look.isDark() ? 0.45f : 0.2f));
        auto r = card.toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (r.translated (0, 4).expanded (2), 14.0f);
        g.setColour (p.panel);
        g.fillRoundedRectangle (r, 12.0f);
        g.setColour (p.line);
        g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
        g.setColour (p.ink);
        g.setFont (HouseLook::uiFont (16.0f));
        g.drawText ("Number of passes", card.reduced (20, 0).withHeight (52).withY (card.getY() + 2), juce::Justification::centredLeft);
        g.setColour (p.muted);
        g.setFont (HouseLook::uiFont (12.0f, false));
        g.drawText ("1 to " + juce::String (kMaxPasses), field.getBounds().translated (0, field.getHeight() + 4).withHeight (20), juce::Justification::centred);
    }

    void resized() override
    {
        card = getLocalBounds().withSizeKeepingCentre (std::min (280, getWidth() - 20), std::min (getHeight() - 10, 182));
        auto r = card.reduced (20, 0).withTrimmedTop (50);
        field.setBounds (r.removeFromTop (44));
        auto buttons = card.reduced (20, 16).removeFromBottom (32);
        cancel.setBounds (buttons.removeFromRight (buttons.getWidth() / 2 - 4));
        buttons.removeFromRight (8);
        ok.setBounds (buttons);
    }
};

struct MoveLayersPanel : public juce::Component
{
    // One row per layer: where its music goes. A destination taken in one row is greyed out in the others.
    std::array<juce::ComboBox, kLayers> to;
    IconButton move { Icon::None, "Move" }, copy { Icon::None, "Copy" }, ok { Icon::None, "Move layers" }, cancel { Icon::None, "Cancel" };
    std::function<void (std::array<int, kLayers>, bool)> onDone;
    std::function<void()> onCancel;
    HouseLook& look;
    juce::Rectangle<int> card;
    std::array<bool, kLayers> hasMusic {};

    MoveLayersPanel (HouseLook& l, std::array<bool, kLayers> music) : look (l), hasMusic (music)
    {
        for (int i = 0; i < kLayers; ++i)
        {
            auto& c = to[(size_t) i];
            c.addItem (juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94  stays")), 1);
            for (int d = 0; d < kLayers; ++d) c.addItem ("Layer " + juce::String (d + 1), d + 2);
            c.setSelectedId (1, juce::dontSendNotification);
            c.onChange = [this] { refresh(); };
            c.setWantsKeyboardFocus (false);
            addAndMakeVisible (c);
        }
        for (auto* b : { &move, &copy })
        {
            b->toggleLook = true;
            b->setWantsKeyboardFocus (false);
            addAndMakeVisible (*b);
        }
        move.setToggleState (true, juce::dontSendNotification);
        move.onClick = [this] { setCopy (false); };
        copy.onClick = [this] { setCopy (true); };
        ok.onClick = [this] { done(); };
        cancel.onClick = [this] { if (onCancel) onCancel(); };
        for (auto* b : { &ok, &cancel }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (*b); }
        setWantsKeyboardFocus (true);
        refresh();
    }

    bool copying() const { return copy.getToggleState(); }
    void setCopy (bool c)
    {
        copy.setToggleState (c, juce::dontSendNotification);
        move.setToggleState (! c, juce::dontSendNotification);
        ok.setButtonText (c ? "Copy layers" : "Move layers");
        repaint();
    }
    int dest (int i) const { return to[(size_t) i].getSelectedId() - 2; } // -1 = stays

    void refresh()
    {
        for (int i = 0; i < kLayers; ++i)
            for (int d = 0; d < kLayers; ++d)
            {
                bool taken = false;
                for (int j = 0; j < kLayers; ++j) taken = taken || (j != i && dest (j) == d);
                to[(size_t) i].setItemEnabled (d + 2, ! taken);
            }
        bool any = false;
        for (int i = 0; i < kLayers; ++i) any = any || (dest (i) >= 0 && dest (i) != i);
        ok.setEnabled (any);
        repaint();
    }

    void done()
    {
        if (! ok.isEnabled()) return;
        std::array<int, kLayers> map {};
        for (int i = 0; i < kLayers; ++i) map[(size_t) i] = dest (i);
        if (onDone) onDone (map, copying());
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey) { if (onCancel) onCancel(); return true; }
        if (k == juce::KeyPress::returnKey) { done(); return true; }
        return true; // nothing else gets through while the box is open
    }

    void paint (juce::Graphics& g) override
    {
        const auto& p = look.palette();
        g.fillAll (juce::Colours::black.withAlpha (look.isDark() ? 0.45f : 0.2f));
        auto r = card.toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (r.translated (0, 4).expanded (2), 14.0f);
        g.setColour (p.panel);
        g.fillRoundedRectangle (r, 12.0f);
        g.setColour (p.line);
        g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
        g.setColour (p.ink);
        g.setFont (HouseLook::uiFont (16.0f));
        g.drawText (copying() ? "Copy layers" : "Move layers", card.reduced (20, 0).withHeight (52).withY (card.getY() + 6), juce::Justification::centredLeft);
        for (int i = 0; i < kLayers; ++i)
        {
            const auto b = to[(size_t) i].getBounds();
            g.setColour (hasMusic[(size_t) i] ? p.ink : p.muted);
            g.setFont (HouseLook::uiFont (14.0f));
            g.drawText ("Layer " + juce::String (i + 1) + juce::String (juce::CharPointer_UTF8 ("  \xe2\x86\x92")),
                        card.getX() + 20, b.getY(), 110, b.getHeight(), juce::Justification::centredLeft);
            if (! hasMusic[(size_t) i])
            {
                g.setColour (p.muted);
                g.setFont (HouseLook::uiFont (12.0f, false));
                g.drawText ("(empty here)", b.getRight() + 10, b.getY(), 120, b.getHeight(), juce::Justification::centredLeft);
            }
        }
        g.setColour (p.muted);
        g.setFont (HouseLook::uiFont (12.0f, false));
        g.drawFittedText (copying() ? "The music stays where it is and also goes to the chosen layer, replacing what is there in the selection."
                                    : "The music goes to the chosen layer, replacing what is there in the selection; the layer it left is emptied. Swaps work (1 to 2 and 2 to 1).",
                          card.getX() + 20, ok.getY() - 44, card.getWidth() - 40, 36, juce::Justification::topLeft, 2);
    }

    void resized() override
    {
        card = getLocalBounds().withSizeKeepingCentre (std::min (520, getWidth() - 20), std::min (getHeight() - 10, 58 + 40 + kLayers * 40 + 50 + 52));
        auto r = card.reduced (20, 0).withTrimmedTop (58);
        auto mode = r.removeFromTop (30);
        move.setBounds (mode.removeFromLeft (90));
        mode.removeFromLeft (6);
        copy.setBounds (mode.removeFromLeft (90));
        r.removeFromTop (12);
        for (auto& c : to) c.setBounds (r.removeFromTop (40).withTrimmedLeft (110).withWidth (170).reduced (0, 5));
        auto buttons = card.reduced (20, 14).removeFromBottom (32);
        cancel.setBounds (buttons.removeFromRight (100));
        buttons.removeFromRight (8);
        ok.setBounds (buttons.removeFromRight (140));
    }
};

} // namespace

// --------------------------------------------------------------------------- editor

StaffPaperEditor::StaffPaperEditor (StaffPaperProcessor& p)
    : AudioProcessorEditor (p), proc (p), clips (p.project)
{
    setLookAndFeel (&look);
    setWantsKeyboardFocus (false);

    std::vector<juce::Button*> all { &newClip, &dupClip, &splitClip, &splitMeasureClip, &splitEndClip, &delClip, &undoButton, &redoButton, &hearButton, &hearMoveButton, &importButton, &exportButton,
                                     &dragButton, &commandsButton, &settingsButton, &zoomOut, &zoomIn, &themeButton, &colourButton,
                                     &tempoSync, &meterSync, &cueButton, &playButton, &stopButton, &loopButton, &entryTool, &selectTool, &customButton,
                                     &insertButton, &frameButton, &gridButton, &clefButton, &tonicButton, &grandStaffButton, &scoreButton, &staffUpButton, &staffDownButton };
    for (int l = 0; l < kLayers; ++l) all.push_back (&layerButtons[l]);
    for (auto* b : all)
    {
        b->setWantsKeyboardFocus (false);
        b->setMouseClickGrabsKeyboardFocus (false);
        addAndMakeVisible (*b);
    }
    addAndMakeVisible (title);
    layerCaption.setText ("LAYER", juce::dontSendNotification);
    layerCaption.setJustificationType (juce::Justification::centredRight);
    layerCaption.setFont (HouseLook::uiFont (10.5f));
    layerCaption.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (layerCaption);
    addChildComponent (tonicBox); // kept for its state; the square Tonic button shows it
    addAndMakeVisible (scaleBox);
    addAndMakeVisible (tempoSlider);
    addAndMakeVisible (staff);
    addAndMakeVisible (clips);
    addAndMakeVisible (tracks);
    clips.toBack(); // the sync buttons sit on the right of the clip strip
    tempoSlider.setWantsKeyboardFocus (false);

    // header: the clip and what to do with it
    title.onClick = [this] {
        if (remote.active) editOwnTrack();
        else clips.startRename (proc.project.selectedClip);
    };
    newClip.setTooltip ("New clip");
    hearButton.toggleLook = true;
    hearMoveButton.toggleLook = true;
    dupClip.setTooltip ("Duplicate this clip");
    delClip.setTooltip ("Delete this clip");
    newClip.onClick = [this] { clips.addClip(); staff.grabKeyboardFocus(); };
    dupClip.onClick = [this] { clips.duplicateClip (remote.active ? remote.clip : proc.project.selectedClip); staff.grabKeyboardFocus(); };
    splitClip.setTooltip (tipFor ("Split the clip at the insertion bar (a cut inside a measure gives each half a fitting time signature)", Command::SplitClip));
    splitMeasureClip.setTooltip (tipFor ("Split the clip at the start of this measure", Command::SplitClipAtMeasure));
    splitEndClip.setTooltip (tipFor ("Split the clip at the end of this measure", Command::SplitClipAtMeasureEnd));
    splitClip.onClick = [this] { splitCurrentClip (0); staff.grabKeyboardFocus(); };
    splitMeasureClip.onClick = [this] { splitCurrentClip (-1); staff.grabKeyboardFocus(); };
    splitEndClip.onClick = [this] { splitCurrentClip (+1); staff.grabKeyboardFocus(); };
    delClip.onClick = [this] {
        // the clip shown: this track's, or the other track's being edited here
        const int i = remote.active ? remote.clip : proc.project.selectedClip;
        if (! remote.active && proc.project.clips.size() <= 1) return;
        juce::Component::SafePointer<StaffPaperEditor> safe (this);
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::NoIcon, "Delete clip",
                                            "Delete \"" + clips.displayName (i) + "\"? This can't be undone.", "Delete", "Cancel", this,
                                            juce::ModalCallbackFunction::create ([safe, i] (int r) {
                                                if (safe && r == 1) safe->clips.deleteClip (i);
                                            }));
    };

    undoButton.setTooltip (tipFor ("Undo", Command::Undo));
    redoButton.setTooltip (tipFor ("Redo", Command::Redo));
    undoButton.onClick = [this] { runCommand (Command::Undo); };
    redoButton.onClick = [this] { runCommand (Command::Redo); };
    hearButton.setClickingTogglesState (true);
    hearButton.setTooltip ("Hear notes: play each note once, short, as you enter it");
    hearButton.onClick = [this] {
        const bool on = hearButton.getToggleState();
        changeShownSettings ([on] (TrackSettings& t) { t.audition = on; });
        staff.grabKeyboardFocus();
    };
    // the two hear buttons: the same speaker, one with a note (as you enter), one with an up-down arrow (as you move)
    hearButton.setBadge (Icon::NoteBadge);
    hearMoveButton.setBadge (Icon::UpDown);
    hearMoveButton.setClickingTogglesState (true);
    hearMoveButton.setTooltip ("Hear the insertion bar: play the pitch you move to as you go up or down the staff");
    hearMoveButton.onClick = [this] {
        const bool on = hearMoveButton.getToggleState();
        changeShownSettings ([on] (TrackSettings& t) { t.auditionMove = on; });
        staff.grabKeyboardFocus();
    };
    hearButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    hearMoveButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    importButton.setTooltip ("Import a MusicXML or MIDI file (from Dorico, Sibelius, MuseScore, Finale...)");
    importButton.onClick = [this] { chooseImport(); };
    exportButton.setTooltip ("Export this clip as MusicXML, compressed MusicXML or MIDI");
    exportButton.onClick = [this] { showFileMenu(); };
    dragButton.setTooltip ("MIDI: drag this onto a Bitwig track or clip slot to copy the clip as MIDI");
    dragButton.onStateChange = [this] {
        if (dragButton.isDown() && juce::Desktop::getInstance().getMainMouseSource().isDragging())
            startMidiDrag (shownClip());
    };
    commandsButton.setTooltip (tipFor ("Every command and its key", Command::ShowCommands));
    commandsButton.onClick = [this] { if (overlay) { overlay.reset(); staff.grabKeyboardFocus(); } else showCommandsWindow(); };
    settingsButton.setTooltip ("Settings: playback, note entry and colours");
    commandsButton.toggleLook = true; // lit while the window is open
    settingsButton.toggleLook = true;
    settingsButton.onClick = [this] { if (overlay) { overlay.reset(); staff.grabKeyboardFocus(); } else showSettings(); };
    zoomIn.setTooltip ("Zoom in (Cmd + mouse wheel; Option + mouse wheel spaces the notes closer or further apart)");
    staff.onNoteSpacingChanged = [this] (float f) { proc.noteSpacing = f; };
    staff.onPlayheadMoved = [this] (uint64_t key, double tick) { movePlayhead (key, tick); };
    // juggling unsynced tracks: a click on a track's playhead handle starts or stops that track alone
    staff.onPlayheadClicked = [this] (uint64_t key) {
        if (key == proc.scoreUid) proc.togglePlayAlone();
        else proc.bus.requestSeek (key, ClipBus::kToggleAlone);
    };
    zoomOut.setTooltip ("Zoom out");
    zoomIn.onClick = [this] { staff.setStaffSpace (staff.getStaffSpace() * 1.15f); proc.zoom = staff.getStaffSpace(); };
    zoomOut.onClick = [this] { staff.setStaffSpace (staff.getStaffSpace() / 1.15f); proc.zoom = staff.getStaffSpace(); };
    themeButton.onClick = [this] { proc.darkMode = ! proc.darkMode; applyTheme(); edited(); };
    colourButton.setTooltip ("The colour of the track shown and its selection colour, by number (1 to 19)");
    colourButton.onClick = [this] { showColourMenu(); };
    zoomOut.setConnectedEdges (juce::Button::ConnectedOnRight);
    zoomIn.setConnectedEdges (juce::Button::ConnectedOnLeft);
    undoButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    redoButton.setConnectedEdges (juce::Button::ConnectedOnLeft);

    // transport and sync
    // All play and All stop reach every open track; each clip has its own play button in the clip strip
    playButton.setTooltip ("All play: every track starts (a synced track launches the clip it shows)");
    stopButton.setTooltip ("All stop: every track stops (press again to go back to the start)");
    playButton.onClick = [this] { proc.allPlay(); staff.grabKeyboardFocus(); };
    stopButton.onClick = [this] { proc.allStop(); staff.grabKeyboardFocus(); };
    playButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    stopButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    // the loop brackets of the clip shown (right-click: their menu); all of it works while playing
    loopButton.toggleLook = true;
    loopButton.onClick = [this] { toggleLoop (remote.active ? remote.uid : proc.scoreUid); staff.grabKeyboardFocus(); };
    loopButton.onRightClick = [this] { showLoopMenu (remote.active ? remote.uid : proc.scoreUid, loopButton.getScreenBounds()); };
    staff.onLoopChanged = [this] (const StaffView::LoopBracket& b) {
        int shift = 0;
        if (loopScore (b.key, shift) == nullptr) return;
        changeLoop (b.key, [b, shift] (Score& s) {
            if (b.index < 0 || b.index >= (int) s.loops.size()) return;
            auto& l = s.loops[(size_t) b.index];
            l.from = std::max (0, b.from + shift);
            l.to = std::max (l.from, b.to + shift);
            l.fromTick = b.fromTick;
            l.toTick = b.toTick;
            s.tidyLoops();
        });
    };
    staff.onLoopToggled = [this] (uint64_t key, int index) {
        changeLoop (key, [index] (Score& s) {
            if (index >= 0 && index < (int) s.loops.size()) s.loops[(size_t) index].on = ! s.loops[(size_t) index].on;
        });
    };
    staff.onLoopMode = [this] (uint64_t key, int index) {
        changeLoop (key, [index] (Score& s) {
            if (index >= 0 && index < (int) s.loops.size()) Score::nextLoopMode (s.loops[(size_t) index]);
        });
    };
    staff.onLoopDeleted = [this] (uint64_t key, int index) {
        changeLoop (key, [index] (Score& s) {
            if (index >= 0 && index < (int) s.loops.size()) s.loops.erase (s.loops.begin() + index);
        });
    };
    staff.onLoopAdded = [this] (const StaffView::LoopBracket& b) {
        int shift = 0;
        if (loopScore (b.key, shift) == nullptr) return;
        changeLoop (b.key, [b, shift] (Score& s) {
            Score::LoopBracket l;
            l.from = std::max (0, b.from + shift);
            l.to = std::max (l.from, b.to + shift);
            l.fromTick = b.fromTick;
            l.toTick = b.toTick;
            s.loops.push_back (l);
            s.tidyLoops();
        });
    };
    staff.loopHint = [this] (StaffView::LoopPart part, const StaffView::LoopBracket* b) { return loopHint (part, b); };
    staff.onLoopMenu = [this] (uint64_t key, int index, juce::Rectangle<int> area) { showLoopMenu (key, index, area); };
    tempoSlider.setSliderStyle (juce::Slider::LinearBar);
    tempoSlider.setRange (20, 300, 0.1);
    tempoSlider.setValue (proc.ownTempo.load(), juce::dontSendNotification);
    tempoSlider.setTextValueSuffix (" BPM");
    tempoSlider.setNumDecimalPlacesToDisplay (1);
    tempoSlider.setVelocityBasedMode (true);
    tempoSlider.setTooltip ("Tempo: drag, or double-click to type it (set by Bitwig while Tempo is synced)");
    // the tempo of the track shown (its own, while it doesn't follow Bitwig)
    tempoSlider.onValueChange = [this] {
        const double bpm = tempoSlider.getValue();
        changeShownSettings ([bpm] (TrackSettings& t) { t.tempo = bpm; });
    };
    tempoSync.setClickingTogglesState (true);
    meterSync.setClickingTogglesState (true);
    meterSync.setGlyph (juce::String::charToString (Glyph::timeSig0 + 4) + "\n" + juce::String::charToString (Glyph::timeSig0 + 4), 0, 0);
    meterSync.setStaffLine (0);
    // the sync of the track shown here: this window's own, or the other track being edited here
    tempoSync.onClick = [this] {
        setTrackSynced (remote.active ? remote.uid : proc.scoreUid, tempoSync.getToggleState());
        refreshToolbar();
    };
    cueButton.toggleLook = true;
    cueButton.setClickingTogglesState (true);
    cueButton.setBadge (Icon::Play);
    cueButton.onClick = [this] {
        const bool on = cueButton.getToggleState();
        changeShownSettings ([on] (TrackSettings& t) { t.cueOnly = on; });
    };
    meterSync.onClick = [this] {
        const bool on = meterSync.getToggleState();
        changeShownSettings ([on] (TrackSettings& t) { t.followMeter = on; });
    };

    // tools
    entryTool.setRadioGroupId (55);
    selectTool.setRadioGroupId (55);
    staffTool.setRadioGroupId (55);
    entryTool.setConnectedEdges (juce::Button::ConnectedOnRight);
    selectTool.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    customButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    staffTool.setConnectedEdges (juce::Button::ConnectedOnLeft);
    staffTool.setTooltip ("Staff properties tool: clefs, key and time signatures, grand staff, at the measure you click");
    staffTool.onClick = [this] { setTool (2); };
    customButton.toggleLook = true;
    customButton.setTooltip ("My tools: your own button bars (click to show; right-click to pick, add, rename or delete a bar)");
    customButton.onClick = [this] { setCustomShown (! customShown); };
    customButton.onRightClick = [this] { showCustomMenu(); };
    customLock.setWantsKeyboardFocus (false);
    customLock.setMouseClickGrabsKeyboardFocus (false);
    customLock.toggleLook = true;
    customLock.onClick = [this] {
        customUnlocked = ! customUnlocked;
        customLock.setIcon (customUnlocked ? Icon::Unlock : Icon::Lock);
        customLock.setToggleState (customUnlocked, juce::dontSendNotification);
        customLock.setTooltip (customUnlocked ? "Unlocked: drag the bar sideways to see more buttons; click to lock" : "Locked: click to unlock and drag the bar sideways");
        resized();
        if (! customUnlocked) staff.grabKeyboardFocus();
    };
    customLock.setTooltip ("Locked: click to unlock and drag the bar sideways");
    addChildComponent (customLock);
    customDrag.setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
    customDrag.onDrag = [this] (int dx, bool start) {
        if (start) { customDragFrom = customScroll; return; }
        const int to = customDragFrom - juce::roundToInt ((float) dx / (float) std::max (1, customStep));
        if (to != customScroll) { customScroll = to; resized(); }
    };
    addChildComponent (customDrag);
    keySync.setEnabled (false);
    keySync.setTooltip ("Key sync: when on, the key comes from Bitwig (any of its scales) and the Tonic and Scale menus are locked. "
                        "Bitwig doesn't pass its key to plug-ins yet, so for now you choose the key here.");
    entryTool.setTooltip ("Entry tool: click a measure and type (Esc leaves or re-enters the frame)");
    selectTool.setTooltip ("Selection tool: click or drag over music, then copy, paste, delete, transpose... (its own palettes)");
    entryTool.onClick = [this] { setTool (0); };
    selectTool.onClick = [this] { setTool (1); };
    insertButton.setClickingTogglesState (true);
    insertButton.setTooltip (tipFor ("Insert mode: new notes push the music after them along", Command::ToggleInsertMode));
    insertButton.onClick = [this] { if (editor) editor->setInsertMode (insertButton.getToggleState()); staff.grabKeyboardFocus(); };
    frameButton.setTooltip (tipFor ("Leave the entry frame, or go back into the last measure", Command::ToggleFrame));
    frameButton.onClick = [this] { runCommand (Command::ToggleFrame, 0); };
    for (int l = 0; l < kLayers; ++l)
    {
        auto& b = layerButtons[l];
        b.setText (juce::String (l + 1));
        b.setRadioGroupId (77);
        b.setConnectedEdges ((l > 0 ? juce::Button::ConnectedOnLeft : 0) | (l + 1 < kLayers ? juce::Button::ConnectedOnRight : 0));
        b.setTooltip (tipFor ("Layer " + juce::String (l + 1) + (l < 2 ? " (' switches between 1 and 2)" : ""), Command::SetLayer, l + 1));
        b.onClick = [this, l] { runCommand (Command::SetLayer, l + 1); };
    }
    clefButton.onClick = [this] { showClefMenu(); };
    grandStaffButton.toggleLook = true;
    grandStaffButton.setTooltip (tipFor ("Grand staff: splits the music at middle C (middle C goes on the top staff). Off: back to one staff.",
                                         Command::GrandStaff));
    grandStaffButton.onClick = [this] { runCommand (Command::GrandStaff); };
    scoreButton.setTooltip ("Tracks: the other tracks with this plug-in, shown as a score: show or hide them, change their order. Click another track's staff to edit it here.");
    scoreButton.onClick = [this] { showTracksMenu(); };
    staffUpButton.setTooltip (tipFor ("Move the note (or the selected notes) to the staff above", Command::MoveToStaffAbove));
    staffDownButton.setTooltip (tipFor ("Move the note (or the selected notes) to the staff below", Command::MoveToStaffBelow));
    staffUpButton.onClick = [this] { runCommand (Command::MoveToStaffAbove); };
    staffDownButton.onClick = [this] { runCommand (Command::MoveToStaffBelow); };
    staffUpButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    staffDownButton.setConnectedEdges (juce::Button::ConnectedOnLeft);

    gridButton.onClick = [this] { showGridMenu(); };

    // the key: a tonic and a scale, set from a measure like the time signature
    {
        static const char* tonics[12] = { "C", "C\xe2\x99\xaf / D\xe2\x99\xad", "D", "E\xe2\x99\xad", "E", "F",
                                          "F\xe2\x99\xaf / G\xe2\x99\xad", "G", "A\xe2\x99\xad", "A", "B\xe2\x99\xad", "B" };
        for (int r = 0; r < 12; ++r) tonicBox.addItem (juce::String (juce::CharPointer_UTF8 (tonics[r])), r + 1);
        tonicBox.setTooltip ("Tonic of the key from this measure (or of the picked key change)");
        tonicButton.setTooltip ("Tonic of the key from this measure (or of the picked key change)");
        tonicButton.onClick = [this] {
            juce::PopupMenu m;
            for (int r = 0; r < 12; ++r)
                m.addItem (r + 1, tonicBox.getItemText (r), true, tonicBox.getSelectedId() == r + 1);
            juce::Component::SafePointer<StaffPaperEditor> safe (this);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&tonicButton), [safe] (int r) {
                if (safe == nullptr) return;
                if (r > 0) safe->tonicBox.setSelectedId (r, juce::sendNotificationSync);
                safe->staff.grabKeyboardFocus();
            });
        };
        scaleBox.setTooltip ("Scale of the key from this measure: major, minor or a church mode");
        for (auto* b : { &tonicBox, &scaleBox })
        {
            b->setWantsKeyboardFocus (false);
            b->onChange = [this] { applyKeyFromBoxes(); };
        }
    }

    buildPalettes();

    staff.setKeyMap (&proc.keyMap);
    staff.onKey = [this] (const juce::String& k, const juce::String& c) {
        lastKey = k;
        notice.clear();
        lastCommand = c;
        refreshToolbar();
        repaint (getLocalBounds().removeFromBottom (24));
    };
    staff.onScoreEdited = [this] { edited(); };
    staff.onPickChanged = [this] { refreshToolbar(); };
    staff.onEditSignature = [this] (int kind) {
        if (customShown) setCustomShown (false);
        if (openPalette != staffPalette) showPalette (staffPalette);
        if (kind == 8) tonicButton.triggerClick();
        else if (kind == 7) runCommand (Command::MeasureMenu, 0);
    };
    staff.onWindowCommand = [this] (Command c) {
        if (c == Command::ShowCommands) { if (overlay) { overlay.reset(); staff.grabKeyboardFocus(); } else showCommandsWindow(); }
        // the clip before or after, on the track shown
        if (c == Command::PrevClip || c == Command::NextClip)
        {
            const int step = c == Command::NextClip ? 1 : -1;
            if (remote.active) editTrack (remote.uid, remote.clip + step);
            else selectClip (proc.project.selectedClip + step);
        }
        if (traitsOf (c).group == CommandGroup::Window) runLoopCommand (c);
        if (c == Command::KeyMenu) showKeyMenu();
        if (c == Command::MoveLayers) showMoveLayersWindow();
        if (c == Command::MeterDialog) showMeterWindow();
        if (c == Command::SplitClip || c == Command::SplitClipAtMeasure || c == Command::SplitClipAtMeasureEnd)
            splitCurrentClip (c == Command::SplitClipAtMeasure ? -1 : c == Command::SplitClipAtMeasureEnd ? 1 : 0);
        if (c == Command::StaffUp || c == Command::StaffDown) moveToNextTrack (c == Command::StaffUp);
        if (c == Command::MoveToStaffAbove || c == Command::MoveToStaffBelow) moveNotesToNextTrack (c == Command::MoveToStaffAbove);
    };

    // the strip shows this track's clips, or the clips of the track being edited here: those are played,
    // stopped and changed in that track, as if done in its own window
    auto foreignId = [this] (int i) -> uint32_t {
        const auto it = peerProjects.find (remote.uid);
        if (it == peerProjects.end() || i < 0 || i >= (int) it->second.project.clips.size()) return 0;
        return it->second.project.clips[(size_t) i].id;
    };
    clips.onLaunch = [this, foreignId] (int i, bool start) {
        if (clips.showingForeign()) proc.launchOther (remote.uid, foreignId (i), start);
        else proc.launchClip (i, start);
    };
    clips.onCancelCue = [this] { if (clips.showingForeign()) proc.cancelCueOther (remote.uid); else proc.cancelCue(); };
    clips.onForeignEdited = [this] (const Project& changed) {
        if (! remote.active) return;
        auto& pp = peerProjects[remote.uid];
        pp.project = changed; // shown here at once; that track's own version follows
        pp.ok = true;
        proc.sendClipList (remote.uid, changed);
        // the clip being edited moved, went, or was renamed
        if (pendingForeignSelect >= 0 || changed.selectedClip != remote.clip
            || remote.clip >= (int) changed.clips.size())
        {
            const int sel = pendingForeignSelect >= 0 ? pendingForeignSelect : changed.selectedClip;
            pendingForeignSelect = -1;
            editTrack (remote.uid, juce::jlimit (0, (int) changed.clips.size() - 1, sel));
        }
        else
        {
            remote.clipName = juce::String (changed.clips[(size_t) remote.clip].name);
            refreshToolbar();
        }
    };
    clips.linkTargets = [this] {
        // the other open tracks and their clips, top to bottom in this window's order
        std::vector<ClipView::LinkTrack> out;
        const uint64_t shown = clips.showingForeign() ? remote.uid : proc.scoreUid;
        for (const auto& r : scoreRows())
        {
            if (r.key == shown) continue;
            ClipView::LinkTrack t { r.key, r.label, {} };
            const Project* prj = r.key == proc.scoreUid ? &proc.project : nullptr;
            if (auto it = peerProjects.find (r.key); ! prj && it != peerProjects.end() && it->second.ok) prj = &it->second.project;
            if (prj)
                for (int k = 0; k < (int) prj->clips.size(); ++k)
                    t.clips.push_back ({ prj->clips[(size_t) k].id, juce::String (k + 1) + "  " + ClipView::nameOf (*prj, k) });
            out.push_back (std::move (t));
        }
        return out;
    };
    clips.onStop = [this] { if (clips.showingForeign()) proc.stopOther (remote.uid); else proc.stopClips(); };
    clips.onSong = [this] { if (clips.showingForeign()) proc.songOther (remote.uid); else proc.returnToSong(); };
    clips.sendTargets = [this] {
        std::vector<std::pair<uint64_t, juce::String>> out;
        const uint64_t shown = clips.showingForeign() ? remote.uid : proc.scoreUid;
        for (const auto& r : scoreRows())
            if (r.key != shown) out.push_back ({ r.key, r.label });
        return out;
    };
    clips.onSendTo = [this] (int i, uint64_t uid, bool move) { sendClipTo (i, uid, move); };
    clips.onSelect = [this] (int i) { selectClip (i); };
    clips.askPasses = [this] (int now, std::function<void (int)> set) { showPassesWindow (now, std::move (set)); };
    clips.onProjectEdited = [this] { remote.active = false; bindEditor(); edited(); };
    staff.onOtherClicked = [this] (uint64_t key) {
        if (key == proc.scoreUid) { editOwnTrack(); return; }
        for (const auto& p : peerList)
            if (p.uid == key)
            {
                const auto it = peerProjects.find (key);
                if (it != peerProjects.end() && it->second.ok) editTrack (key, shownClipOf (it->second.project, p.status));
            }
    };
    staff.onStaffLabel = [this] (uint64_t key, juce::Rectangle<int> area) { showStaffMenu (key, area); };
    tracks.onPick = [this] (uint64_t key) { if (staff.onOtherClicked) staff.onOtherClicked (key); staff.grabKeyboardFocus(); };
    proc.onRemoteEdit = [this] (int clip) {
        // another window changed one of our clips
        if (! remote.active && clip == proc.project.selectedClip) bindEditor();
        staff.repaint();
        clips.repaint();
        refreshToolbar();
    };
    proc.onClipReceived = [this] {
        // our clip list was replaced (a clip added, or the list changed in another window): the clip shown here is
        // a new copy, so the editor and the staff take it again
        if (! remote.active) bindEditor();
        staff.repaint();
        clips.repaint();
        refreshToolbar();
    };
    proc.onScoreOrder = [this] { refreshOthers (true); };
    clips.onSelectForeign = [this] (int i) {
        const auto it = peerProjects.find (remote.uid);
        if (it != peerProjects.end() && i < (int) it->second.project.clips.size()) editTrack (remote.uid, i);
        else pendingForeignSelect = i; // a clip just added there: shown once the change is sent
    };
    clips.onDragOut = [this] (int i, const juce::MouseEvent&) { startMidiDrag (i); };
    clips.onClipMoved = [this] (int from, int to) { proc.clipMoved (from, to); };

    proc.onProjectReplaced = [this] {
        editorClip = -1;
        bindEditor();
        applyTheme();
        staff.setStaffSpace (proc.zoom);
        staff.setNoteSpacing (proc.noteSpacing);
        tempoSlider.setValue (proc.ownTempo.load(), juce::dontSendNotification);
        refreshToolbar();
        repaint();
    };
    proc.onTrackInfo = [this] { applyTheme(); };

    staff.setStaffSpace (proc.zoom);
    staff.setTool (proc.tool == 1 ? StaffView::Tool::Select : StaffView::Tool::Entry);
    setGridSize (proc.grid);
    bindEditor();
    applyTheme();
    refreshToolbar();

    setResizable (true, true);
    setResizeLimits (900, 460, 4000, 2400);
    setSize (1280, 720);
    startTimerHz (30);
    staff.grabKeyboardFocus();
}

StaffPaperEditor::~StaffPaperEditor()
{
    proc.onProjectReplaced = nullptr;
    proc.onTrackInfo = nullptr;
    proc.onRemoteEdit = nullptr;
    proc.onClipReceived = nullptr;
    proc.onScoreOrder = nullptr;
    staff.setScore (nullptr, nullptr);
    setLookAndFeel (nullptr);
}

void StaffPaperEditor::bindEditor()
{
    auto& prj = proc.project;
    if (prj.clips.empty()) prj = Project::makeDefault();
    prj.selectedClip = juce::jlimit (0, (int) prj.clips.size() - 1, prj.selectedClip);
    const bool midiEntry = editor ? editor->midiEntry : false;
    const Cursor oldCursor = editor ? editor->cursor() : Cursor {};
    const uint64_t uidNow = remote.active ? remote.uid : 0;
    const int clipNow = remote.active ? remote.clip : prj.selectedClip;
    const bool sameClip = editor != nullptr && editorClip == clipNow && editorUid == uidNow;
    editor = std::make_unique<Editor> (shownScore());
    editor->fillOnLeave = true; // leaving a measure you were writing in fills it with rests
    if (sameClip) editor->setCursor (oldCursor);
    if (proc.tool == 1) editor->setFrameActive (false);
    editorClip = clipNow;
    editorUid = uidNow;
    editor->midiEntry = midiEntry;
    editor->heldMidiNotes = [this] { return proc.heldNotes(); };
    editor->onChange = [this] { edited(); };
    editor->overflowPolicy = (Editor::Overflow) proc.overflow;
    editor->onOverflow = [this] {
        juce::Component::SafePointer<StaffPaperEditor> safe (this);
        juce::MessageManager::callAsync ([safe] { if (safe) safe->showOverflowWindow(); });
    };
    editor->deletePolicy = (Editor::DeleteMode) proc.deleteMode;
    editor->lengthMode = (Editor::LengthMode) proc.lengthMode;
    editor->onDeleteAsk = [this] {
        juce::Component::SafePointer<StaffPaperEditor> safe (this);
        juce::MessageManager::callAsync ([safe] { if (safe) safe->showDeleteWindow(); });
    };
    // notes sound on the instrument of the track they are written on: another track's on its own instrument
    editor->onAudition = [this] (const std::vector<int>& notes, int channel) {
        if (! shownSettings().audition) return;
        if (remote.active) proc.bus.requestAudition (remote.uid, notes, channel);
        else proc.audition (notes, channel);
    };
    editor->onCursorPitch = [this] (int midi, int channel) {
        if (! shownSettings().auditionMove) return;
        if (remote.active) proc.bus.requestAudition (remote.uid, { midi }, channel);
        else proc.audition ({ midi }, channel);
    };
    staff.setScore (&shownScore(), editor.get());
    refreshOthers (true);
    clips.scrollToSelected();
}

void StaffPaperEditor::selectClip (int index)
{
    auto& prj = proc.project;
    if (index < 0 || index >= (int) prj.clips.size()) return;
    if (remote.active)
    {
        remote.active = false;
        prj.selectedClip = index;
        bindEditor();
        proc.projectChanged(); // the own transport plays the clip that is showing
        refreshToolbar();
    }
    else if (index != prj.selectedClip)
    {
        prj.selectedClip = index;
        bindEditor();
        edited();
    }
    clips.scrollToSelected();
    staff.grabKeyboardFocus();
}

void StaffPaperEditor::edited()
{
    // the one path after any change to the music: the score's owner hears about it, then the views catch up
    if (remote.active)
    {
        remote.pending = true; // the clip belongs to another track: send it there
        sendRemote();
    }
    else
    {
        proc.projectChanged();
        clips.repaint();
    }
    staff.repaint();
    refreshToolbar();
}

juce::Colour StaffPaperEditor::accentColour() const
{
    return NumberedColours::colour (proc.project.colourNumber > 0 ? proc.project.colourNumber : 1);
}

void StaffPaperEditor::applyTheme()
{
    const bool dark = proc.darkMode;
    const auto accent = accentColour();
    look.setPalette (dark ? HouseLook::Palette::dark (accent) : HouseLook::Palette::light (accent));
    if (dark != panelsDark)
    {
        // an open settings or commands panel takes the new light / dark colours at once
        panelsDark = dark;
        const bool settingsOpen = dynamic_cast<SettingsPanel*> (overlay.get()) != nullptr;
        const bool keysOpen = dynamic_cast<KeysPanel*> (overlay.get()) != nullptr;
        if (overlay && ! settingsOpen && ! keysOpen)
        {
            // the boxes (delete, too-full measure, move layers) draw from the palette: a redraw is enough
            overlay->sendLookAndFeelChange();
            overlay->repaint();
        }
        if (settingsOpen || keysOpen)
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<StaffPaperEditor> (this), settingsOpen] {
                if (! safe) return;
                safe->overlay.reset();
                if (settingsOpen) safe->showSettings();
                else safe->showCommandsWindow();
            });
    }
    {
        auto th = dark ? StaffView::Theme::dark (accent) : StaffView::Theme::light (accent);
        // the selection: its own number, else the "opposite" of the track colour (green to red: 12 steps on)
        th.select = NumberedColours::colour (shownColour (proc.scoreUid, ColourOf::Selection));
        staff.setTheme (th);
    }
    const auto& p = look.palette();
    layerCaption.setColour (juce::Label::textColourId, p.muted);
    tracks.bg = p.panel.darker (dark ? 0.12f : 0.03f);
    tracks.ink = p.ink;
    tracks.repaint();
    clips.setTheme ({ p.panel.darker (dark ? 0.12f : 0.03f), p.soft, p.ink, p.muted, p.line, accent, juce::Colour (0xff3ddc97) });
    themeButton.setIcon (dark ? Icon::Sun : Icon::Moon);
    themeButton.setTooltip (dark ? "Light mode" : "Dark mode");
    refreshColourButton();
    sendLookAndFeelChange();
    repaint();
}

void StaffPaperEditor::refreshToolbar()
{
    refreshColourButton();
    // every setting here is the shown track's: this window's own, or the other track being edited here
    const bool shownSynced = trackSynced (remote.active ? remote.uid : proc.scoreUid);
    const auto set = shownSettings();
    const juce::String whose = remote.active ? remote.label + ": " : juce::String();
    tempoSync.setToggleState (shownSynced, juce::dontSendNotification);
    tempoSync.setTooltip (whose + (shownSynced ? "Tempo: Bitwig (click to use its own play buttons and BPM)"
                                               : "Tempo: own (click to follow Bitwig's transport and tempo)"));
    meterSync.setToggleState (set.followMeter, juce::dontSendNotification);
    meterSync.setTooltip (whose + (set.followMeter ? "Time signature: Bitwig's (click to let each clip keep its own)" : "Time signature: each clip's own (click to take Bitwig's)"));
    cueButton.setToggleState (set.cueOnly, juce::dontSendNotification);
    cueButton.setEnabled (shownSynced);
    cueButton.setTooltip (whose + (set.cueOnly ? "Start: cued clips only (Bitwig's Play starts the clips you launched; click to start with Bitwig)"
                                               : "Start: with Bitwig (Bitwig's Play starts the song clip; click to start only cued clips)"));
    // a track that follows another takes its tempo from it
    juce::String leaderName;
    if (set.follow != 0)
        for (const auto& r : scoreRows())
            if (r.key == set.follow) leaderName = r.label;
    tempoSlider.setEnabled (! shownSynced && set.follow == 0);
    tempoSlider.setTooltip (whose + (set.follow != 0 ? "Tempo: follows " + (leaderName.isNotEmpty() ? leaderName : juce::String ("its leader track"))
                                                       + " (change it there, or in the staff name menu)"
                                                     : juce::String ("Tempo: drag, or double-click to type it (set by Bitwig while Tempo is synced)")));
    if (! tempoSlider.isMouseButtonDown())
        tempoSlider.setValue (shownSynced ? proc.hostTempo.load() : set.tempo, juce::dontSendNotification);
    {
        const auto& sc = shownScore();
        loopButton.setToggleState (sc.loopsShown(), juce::dontSendNotification);
        const juce::String count = juce::String ((int) sc.loops.size()) + (sc.loops.size() == 1 ? " loop bracket" : " loop brackets");
        loopButton.setTooltip (whose + (sc.loops.empty() ? tipFor ("Loop: click for a loop bracket", Command::LoopBrackets)
                                        : sc.loopsShown() ? tipFor (count + " (click: hide; right-click: menu)", Command::LoopBrackets)
                                                          : tipFor (count + " hidden (click: show; right-click: menu)", Command::LoopBrackets)));
    }
    hearButton.setToggleState (set.audition, juce::dontSendNotification);
    hearMoveButton.setToggleState (set.auditionMove, juce::dontSendNotification);
    hearButton.setTooltip (whose + "Hear notes: play each note once, short, as you enter it");
    hearMoveButton.setTooltip (whose + "Hear the insertion bar: play the pitch you move to as you go up or down the staff");
    entryTool.setToggleState (proc.tool == 0, juce::dontSendNotification);
    selectTool.setToggleState (proc.tool == 1, juce::dontSendNotification);
    customButton.setToggleState (customShown, juce::dontSendNotification);
    // each tool has its own second row: Entry's has Insert and the entry palettes, Select's the grid and selection,
    // Staff's the clef, key and grand staff
    {
        const int t = proc.tool;
        const bool staffTab = openPalette == staffPalette && ! customShown;
        const bool changed = insertButton.isVisible() != (t == 0) || tonicButton.isVisible() != staffTab;
        insertButton.setVisible (t == 0);
        frameButton.setVisible (t == 0);
        for (juce::Component* b : { (juce::Component*) &clefButton, (juce::Component*) &tonicButton, (juce::Component*) &scaleBox,
                                    (juce::Component*) &grandStaffButton })
            b->setVisible (staffTab);
        if (! paletteForTool (openPalette))
        {
            const int last = lastPalette[(size_t) t];
            showPalette (paletteForTool (last) ? last : firstPaletteFor (t));
        }
        else if (changed)
            resized();
    }

    auto& prj = proc.project;
    const int sel = prj.selectedClip;
    title.number = juce::String (remote.active ? remote.clip + 1 : sel + 1);
    title.name = remote.active ? remote.label + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + remote.clipName
                                     + juce::String (juce::CharPointer_UTF8 ("   \xe2\x86\x90 back to ")) + ownLabel()
                               : clips.displayName (sel);
    title.colour = remote.active ? look.palette().muted : clips.clipColour (sel);
    title.ink = look.palette().ink;
    title.muted = look.palette().muted;
    title.repaint();
    {
        // every clip button works on the clip shown, also another track's
        int count = (int) prj.clips.size();
        if (remote.active)
            if (const auto it = peerProjects.find (remote.uid); it != peerProjects.end()) count = (int) it->second.project.clips.size();
        delClip.setEnabled (count > 1);
    }

    if (editor)
    {
        insertButton.setToggleState (editor->insertMode(), juce::dontSendNotification);
        for (int l = 0; l < kLayers; ++l)
            layerButtons[l].setToggleState (editor->cursor().layer == l, juce::dontSendNotification);
        const auto& sc = shownScore();
        juce::String where;
        const auto clef = clefTarget (where);
        juce::juce_wchar g = Glyph::gClef;
        float gy = 2.0f;
        if (clef == Clef::Bass || clef == Clef::Bass8vb || clef == Clef::Bass8va || clef == Clef::Baritone) { g = Glyph::fClef; gy = -3.0f; }
        else if (clef == Clef::Alto || clef == Clef::Tenor || clef == Clef::Soprano || clef == Clef::MezzoSoprano) { g = Glyph::cClef; gy = 0.0f; }
        clefButton.setGlyph (juce::String::charToString (g), 0, 0);
        clefButton.setStaffLine (g == Glyph::fClef ? 3 : g == Glyph::cClef ? (clef == Clef::Tenor ? 3 : 2) : 1);
        clefButton.setTooltip (juce::String (clefName (clef)) + " clef " + where + " (click to change)");
        grandStaffButton.setToggleState (sc.isGrandStaff(), juce::dontSendNotification);
        {
            // the key in force at that measure; a Bitwig scale outside the own list is still shown (when synced)
            const int m = keyMeasure();
            const int fifths = sc.keyAt (m), code = sc.keyNameAt (m);
            const int root = code >= 0 ? (code / 32) % 12 : ((fifths * 7) % 12 + 12) % 12;
            const int scale = code >= 0 ? juce::jlimit (0, kScaleCount - 1, code % 32) : 0;
            static const char* own[7] = { "Major (Ionian)", "Minor (Aeolian)", "Dorian", "Phrygian", "Lydian", "Mixolydian", "Locrian" };
            scaleBox.clear (juce::dontSendNotification);
            for (int i = 0; i < 7; ++i) scaleBox.addItem (own[i], i + 1);
            if (scale >= 7) scaleBox.addItem (scaleName (scale), scale + 1);
            tonicBox.setSelectedId (root + 1, juce::dontSendNotification);
            {
                // the short spelling: flats in flat keys, sharps otherwise
                static const char* sharpNames[12] = { "C", "C\xe2\x99\xaf", "D", "E\xe2\x99\xad", "E", "F", "F\xe2\x99\xaf", "G", "A\xe2\x99\xad", "A", "B\xe2\x99\xad", "B" };
                static const char* flatNames[12] = { "C", "D\xe2\x99\xad", "D", "E\xe2\x99\xad", "E", "F", "G\xe2\x99\xad", "G", "A\xe2\x99\xad", "A", "B\xe2\x99\xad", "B" };
                tonicButton.setText (juce::String (juce::CharPointer_UTF8 ((fifths < 0 ? flatNames : sharpNames)[root])));
            }
            scaleBox.setSelectedId (scale + 1, juce::dontSendNotification);
            const bool synced = keySync.getToggleState();
            tonicBox.setEnabled (! synced);
            scaleBox.setEnabled (! synced);
            const bool change = staff.pickedMeasure (8) >= 0 && m > 0;
            tonicBox.setTooltip (synced ? "The key comes from Bitwig: turn Key sync off to choose your own"
                                        : change ? "Tonic of the picked key change at measure " + juce::String (m + 1)
                                                 : "Tonic of the key from measure " + juce::String (m + 1));
        }
        staffUpButton.setEnabled (sc.isGrandStaff());
        staffDownButton.setEnabled (sc.isGrandStaff());
        undoButton.setEnabled (editor->canUndo());
        redoButton.setEnabled (editor->canRedo());
    }
    resized();
}

// --------------------------------------------------------------------------- toolbar helpers

juce::String StaffPaperEditor::keysFor (Command c, int arg) const
{
    juce::StringArray out;
    for (const auto& line : juce::StringArray::fromLines (juce::String (proc.keyMap.save())))
    {
        const int eq = line.indexOf (" = ");
        if (eq < 0) continue;
        KeyStroke k;
        if (! parseKey (line.substring (0, eq).toStdString(), k)) continue;
        const auto b = proc.keyMap.lookup (k);
        if (b.command == c && b.arg == arg) out.add (friendlyKey (k));
    }
    return out.joinIntoString ("  or  ");
}

juce::String StaffPaperEditor::tipFor (const juce::String& what, Command c, int arg) const
{
    const auto keys = keysFor (c, arg);
    return keys.isEmpty() ? what : what + "\t" + keys; // the hint line shows the keys after the tab
}

void StaffPaperEditor::runCommand (Command c, int arg)
{
    if (! editor) return;
    staff.runCommand (c, arg);
    if (! overlay) staff.grabKeyboardFocus(); // a window that just opened keeps the keys
    refreshToolbar();
}

void StaffPaperEditor::ClipTitle::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    // a chip in the clip's colour with its number, then the name
    const float h = 24.0f;
    auto chip = juce::Rectangle<float> (r.getX(), r.getCentreY() - h * 0.5f, std::max (h, 14.0f + 8.0f * (float) number.length()), h);
    g.setColour (colour);
    g.fillRoundedRectangle (chip, 6.0f);
    g.setColour (colour.getPerceivedBrightness() > 0.6f ? juce::Colour (0xff171916) : juce::Colour (0xfff2f0e9));
    g.setFont (HouseLook::uiFont (13.0f));
    g.drawText (number, chip, juce::Justification::centred);
    g.setColour (ink);
    g.setFont (HouseLook::uiFont (17.0f));
    auto text = r.withTrimmedLeft (chip.getWidth() + 10.0f);
    g.drawFittedText (name, text.toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
    if (isMouseOver())
    {
        const float w = std::min (text.getWidth(), juce::GlyphArrangement::getStringWidth (HouseLook::uiFont (17.0f), name));
        g.setColour (muted);
        g.fillRect (text.getX(), text.getCentreY() + 11.0f, w, 1.0f);
    }
}

void StaffPaperEditor::showDeleteWindow()
{
    if (! editor || ! editor->hasMusicToDelete() || overlay) return;
    const auto& sel = editor->selection();
    juce::String what = "this note";
    if (sel.active) what = "the selected music";
    else
    {
        const int t = editor->targetEntry();
        const auto& c = editor->cursor();
        const auto& es = shownScore().staves[(size_t) c.staff].measures[(size_t) c.measure].layers[(size_t) c.layer];
        if (t >= 0 && t < (int) es.size() && es[(size_t) t].rest) what = "this rest";
    }
    auto panel = std::make_unique<DeletePanel> (look, what);
    panel->onChoice = [this] (Editor::DeleteMode how, bool always) {
        if (always && how != Editor::DeleteMode::Ask)
        {
            proc.deleteMode = (int) how;
            if (editor) editor->deletePolicy = how;
        }
        if (editor && how != Editor::DeleteMode::Ask) editor->deleteMusic (how);
        // never delete the window from inside its own button
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<StaffPaperEditor> (this)] {
            if (! safe) return;
            safe->overlay.reset();
            safe->resized();
            safe->staff.markSpacingDirty();
            safe->staff.grabKeyboardFocus();
            safe->edited();
        });
    };
    overlay = std::move (panel);
    addAndMakeVisible (*overlay);
    resized();
    overlay->grabKeyboardFocus();
}

void StaffPaperEditor::showMeterWindow()
{
    if (! editor || overlay) return;
    const int m = editor->targetMeasure();
    auto panel = std::make_unique<MeterPanel> (look, shownScore().timeSigAt (m), m + 1);
    auto close = [this] {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<StaffPaperEditor> (this)] {
            if (! safe) return;
            safe->overlay.reset();
            safe->resized();
            safe->staff.markSpacingDirty();
            safe->staff.grabKeyboardFocus();
            safe->edited();
        });
    };
    panel->onDone = [this, close] (const std::string& typed) {
        if (editor) editor->setMeterText (typed);
        close();
    };
    panel->onCancel = close;
    auto* field = &panel->field;
    overlay = std::move (panel);
    addAndMakeVisible (*overlay);
    resized();
    field->grabKeyboardFocus();
}

void StaffPaperEditor::showPassesWindow (int now, std::function<void (int)> set)
{
    if (overlay) return;
    auto panel = std::make_unique<PassesPanel> (look, now);
    auto close = [this] {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<StaffPaperEditor> (this)] {
            if (! safe) return;
            safe->overlay.reset();
            safe->staff.grabKeyboardFocus();
        });
    };
    panel->onDone = [set, close] (int n) { set (n); close(); };
    panel->onCancel = close;
    auto* field = &panel->field;
    overlay = std::move (panel);
    addAndMakeVisible (*overlay);
    resized();
    field->grabKeyboardFocus();
}

void StaffPaperEditor::showMoveLayersWindow()
{
    if (! editor || overlay) return;
    const auto& sel = editor->selection();
    if (! sel.active)
    {
        editor->setMessage ("Select some music first, then move its layers");
        repaint();
        return;
    }
    // which layers have notes in the selection
    std::array<bool, kLayers> music {};
    const auto& sc = shownScore();
    for (int st = sel.staffFrom; st <= sel.staffTo && st < (int) sc.staves.size(); ++st)
        for (int m = sc.measureAtTick (sel.start); m < sc.numMeasures() && sc.measureStart (m) < sel.end; ++m)
            for (int l = 0; l < kLayers; ++l)
            {
                Tick t = sc.measureStart (m);
                for (const auto& e : sc.staves[(size_t) st].measures[(size_t) m].layers[(size_t) l])
                {
                    if (t >= sel.start && t < sel.end && ! e.rest) music[(size_t) l] = true;
                    t += e.duration();
                }
            }
    auto panel = std::make_unique<MoveLayersPanel> (look, music);
    auto close = [this] {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<StaffPaperEditor> (this)] {
            if (! safe) return;
            safe->overlay.reset();
            safe->resized();
            safe->staff.markSpacingDirty();
            safe->staff.grabKeyboardFocus();
            safe->edited();
        });
    };
    panel->onDone = [this, close] (std::array<int, kLayers> map, bool copy) {
        if (editor) editor->moveLayers (map, copy);
        close();
    };
    panel->onCancel = close;
    overlay = std::move (panel);
    addAndMakeVisible (*overlay);
    resized();
    overlay->grabKeyboardFocus();
}

void StaffPaperEditor::showOverflowWindow()
{
    if (! editor || ! editor->overflowPending()) return;
    const auto fits = editor->fittingMeter().value_or (shownScore().timeSigAt (std::max (0, editor->overflowMeasure())));
    auto panel = std::make_unique<OverflowPanel> (look, fits, editor->overflowMeasure() + 1);
    panel->onChoice = [this] (Editor::Overflow what, bool always, TimeSig ts) {
        if (always && what != Editor::Overflow::Ask) proc.overflow = (int) what;
        // (the choice may ask again about the next measure: that window replaces this one)
        if (editor)
        {
            editor->overflowPolicy = (Editor::Overflow) proc.overflow;
            if (what == Editor::Overflow::Meter && ts.num > 0) editor->resolveOverflowWithMeter (ts);
            else editor->resolveOverflow (what);
        }
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<StaffPaperEditor> (this)] {
            if (! safe) return;
            if (safe->overlay && safe->editor && ! safe->editor->overflowPending()) safe->overlay.reset();
            safe->resized();
            safe->staff.grabKeyboardFocus();
            safe->edited();
        });
    };
    overlay = std::move (panel);
    addAndMakeVisible (*overlay);
    resized();
    overlay->grabKeyboardFocus();
}

// The clef the clef button and menu act on: a clef picked on the staff, else the one where the
// selection starts or at the insertion bar. On a grand staff, says which staff.
Clef StaffPaperEditor::clefTarget (juce::String& where)
{
    const auto& sc = shownScore();
    const bool grand = sc.isGrandStaff();
    auto staffName = [grand] (int st) { return grand ? juce::String (st == 0 ? " on the upper staff" : " on the lower staff") : juce::String(); };
    int st = 0, l = 0, m = 0, i = -1;
    if (staff.pickedClef (st, l, m, i) && st < (int) sc.staves.size() && m < sc.numMeasures())
    {
        where = "picked" + staffName (st);
        return i < 0 ? sc.clefAt (st, m) : sc.clefAtEntry (st, m, i, l);
    }
    const auto& sel = editor->selection();
    if (sel.active)
    {
        const int sm = juce::jlimit (0, juce::jmax (0, sc.numMeasures() - 1), sc.measureAtTick (sel.start));
        where = "where the selection starts" + (sel.staffFrom != sel.staffTo ? juce::String (" (each staff)") : staffName (sel.staffFrom));
        return sc.clefAt (sel.staffFrom, sm);
    }
    const auto& c = editor->cursor();
    where = "at the insertion bar" + staffName (c.staff);
    return sc.clefAtEntry (c.staff, c.measure, c.entry, c.layer);
}

void StaffPaperEditor::showClefMenu()
{
    if (! editor) return;
    juce::PopupMenu m;
    juce::String where;
    const auto cur = clefTarget (where);
    m.addSectionHeader ("Clef " + where);
    static const char* names[] = { "Treble", "Bass", "Alto", "Tenor", "Treble 8vb", "Treble 8va", "Bass 8vb", "Bass 8va" };
    static const Clef clefs[] = { Clef::Treble, Clef::Bass, Clef::Alto, Clef::Tenor, Clef::Treble8vb, Clef::Treble8va, Clef::Bass8vb, Clef::Bass8va };
    for (int i : { 0, 2, 3, 1, 4, 5, 6, 7 }) // the usual order: treble, alto, tenor, bass, then the octave clefs
    {
        if (i == 4) m.addSeparator();
        const auto keys = keysFor (Command::SetClef, i + 1);
        m.addItem (i + 1, juce::String (names[i]) + (keys.isNotEmpty() ? "      " + keys : juce::String()), true, cur == clefs[i]);
    }
    juce::Component::SafePointer<StaffPaperEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&clefButton).withParentComponent (this), [safe] (int r) {
        if (safe && r > 0) safe->runCommand (Command::SetClef, r);
    });
}

int StaffPaperEditor::keyMeasure() const
{
    if (! editor) return 0;
    const int picked = staff.pickedMeasure (8);
    return picked >= 0 ? picked : editor->targetMeasure();
}

void StaffPaperEditor::applyKeyFromBoxes()
{
    if (! editor || keySync.getToggleState()) return;
    const int root = tonicBox.getSelectedId() - 1, scale = scaleBox.getSelectedId() - 1;
    if (root < 0 || scale < 0) return;
    const int m = keyMeasure();
    if (editor->setKeyAt (m, keyFifthsFor (root, scale), keyCode (root, scale))) staff.markSpacingDirty(); // the editor reports the change
    else refreshToolbar(); // nothing changed: put the menus back
    staff.grabKeyboardFocus();
}

void StaffPaperEditor::showKeyMenu()
{
    if (! editor) return;
    auto& sc = shownScore();
    const int m = editor->targetMeasure();
    juce::PopupMenu menu;
    menu.addSectionHeader ("Key from measure " + juce::String (m + 1));
    juce::Component::SafePointer<StaffPaperEditor> safe (this);
    addKeyChoices (menu, sc.keyAt (m), sc.keyNameAt (m), [safe, m] (int f, int code) {
        if (safe && safe->editor && safe->editor->setKeyAt (m, f, code)) safe->staff.markSpacingDirty();
    });
    menu.addSeparator();
    const bool deletable = m > 0 ? sc.measures[(size_t) m].keyFifths.has_value() : (sc.keyFifths != 0 || sc.keyName > 0);
    if (deletable)
        menu.addItem (m > 0 ? "Delete the key change" : "Delete the key signature (back to C major)", [safe, m] {
            if (! safe || ! safe->editor) return;
            if (safe->editor->removeMark (8, 0, 0, m, 0, m, 0)) safe->staff.markSpacingDirty();
        });
    menu.addItem ("Follow Bitwig's key (Bitwig doesn't send its key to plug-ins yet)", false, false, [] {});
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&tonicButton).withParentComponent (this));
}

void StaffPaperEditor::buildPalettes()
{
    using C = Command;
    using I = Icon;
    auto u = [] (const char* utf8) { return juce::String (juce::CharPointer_UTF8 (utf8)); };
    auto str = [] (std::initializer_list<juce::juce_wchar> cs) {
        juce::String t;
        for (auto c : cs) t << juce::String::charToString (c);
        return t;
    };
    // Every button is a small picture, as in a notation program's tool palettes: a drawn icon, or music
    // glyphs (Bravura), with an optional badge in the corner (an arrow, a lock...). Its name and shortcut
    // show in the hint line at the bottom left when the pointer is over it.
    auto x = [] (PaletteItem it) { it.extra = true; return it; };
    auto pic = [] (C c, int arg, Icon icon, const juce::String& tip, Icon badge = Icon::None) {
        PaletteItem it { c, arg, {}, {}, 0, 0, icon, tip };
        it.badge = badge;
        return it;
    };
    auto sym = [] (C c, int arg, const juce::String& glyphs, float size, const juce::String& tip, Icon badge = Icon::None) {
        PaletteItem it { c, arg, {}, glyphs, size, 0, Icon::None, tip };
        it.badge = badge;
        return it;
    };
    // palette tabs are small words: a tab names its group, and can't look like a button inside it
    auto word = [&] (const juce::String& w) { auto t = pic (C::None, 0, I::None, {}); t.text = w; return t; };

    // Each tool opens its own row of palettes, and each command sits in exactly one palette.
    // The Staff tool's key is the Tonic and Scale menus, grand staff its switch.
    enum : int { entryT = 1, selectT = 2, bothT = entryT | selectT };

    // SMuFL single notes and rests, double whole ... 64th (index = note value 8 ... 1)
    const juce::juce_wchar notes[] = { 0, 0xE1DD, 0xE1DB, 0xE1D9, 0xE1D7, 0xE1D5, 0xE1D3, 0xE1D2, 0xE1D0 };
    const juce::juce_wchar rests[] = { 0, Glyph::rest64th, Glyph::rest32nd, Glyph::rest16th, Glyph::rest8th, Glyph::restQuarter,
                                       Glyph::restHalf, Glyph::restWhole, Glyph::restDoubleWhole };
    const juce::juce_wchar quarter = 0xE1D5, eighth = 0xE1D7, half = 0xE1D3, head = Glyph::noteheadBlack;
    const juce::juce_wchar ottava = 0xE510, ottavaAlta = 0xE511, ottavaBassaVb = 0xE51C, quindicesimaAlta = 0xE515,
                           quindicesimaBassaMb = 0xE51D, tripletDigit = 0xE883;
    static const char* valueNames[] = { "", "64th", "32nd", "16th", "Eighth", "Quarter", "Half", "Whole", "Double whole" };
    std::vector<PaletteItem> noteValues, dynamics;
    for (int v = 8; v >= 1; --v)
    {
        noteValues.push_back (sym (C::EnterValue, v, str ({ notes[v] }), 22, juce::String (valueNames[v]) + " note"));
        noteValues.back().restGlyph = str ({ rests[v] });
    }
    for (int d = 0; d < (int) Dynamic::Count; ++d)
        dynamics.push_back (sym (C::SetDynamic, d + 1, str ({ Glyph::dynamics[d] }), 21,
                                 juce::String (dynamicName ((Dynamic) d)) + " (sets the velocity, see Settings)"));
    auto join = [] (std::vector<PaletteItem> a, std::initializer_list<PaletteItem> b) { a.insert (a.end(), b); return a; };
    const auto sharp = str ({ Glyph::sharp }), flat = str ({ Glyph::flat });

    palettes = {
        // one notes palette (Graham, Dec 8): durations with a rest switch (Dorico-style), dot, ties, tuplets, graces
        { "Notes", word ("notes"), join (noteValues, {
              sym (C::Dot, 0, str ({ Glyph::augmentationDot }), 30, "Dot (add or remove)"),
              [&] { auto it = sym (C::None, 0, str ({ Glyph::restQuarter }), 22, "Rest switch: while on, the duration buttons enter rests (the keys stay as they are)"); it.restSwitch = true; return it; }(),
              pic (C::TieNext, 0, I::Tie, "Tie to the next note", I::ArrowRight),
              pic (C::TiePrevious, 0, I::Tie, "Tie to the previous note", I::ArrowLeft),
              x (sym (C::StartTuplet, 3, str ({ tripletDigit }), 22, "Triplet")),
              [&] { auto it = pic (C::TupletDialog, 0, I::Tuplet, "Tuplet with any ratio (5:4, 7:8...)"); it.text = "x:y"; return it; }(),
              sym (C::GraceNote, 0, str ({ 0xE562 }), 22, "Grace note"),
              sym (C::SlashGraceNote, 0, str ({ 0xE560 }), 22, "Slashed grace note"),
              x (sym (C::ToggleRest, 0, str ({ Glyph::restQuarter }), 22, "Note or rest (turn one into the other)", I::Swap)),
              x (pic (C::ClearToRest, 0, I::Erase, "Turn into a rest of the same length (nothing moves)")) }),
          entryT },
        // Selection's own: edit (with selecting), transpose, rhythm
        { "Edit", word ("edit"), {
              pic (C::Copy, 0, I::Copy, "Copy"),
              pic (C::Cut, 0, I::Cut, "Cut (rests take its place)"),
              pic (C::Paste, 0, I::Paste, "Paste at the insertion bar"),
              pic (C::DeleteMusic, 0, I::Cross, u ("Delete\xe2\x80\xa6 (asks how: rests, close the gap in the measure, or in the clip)")),
              pic (C::SelectAll, 0, I::SelectAll, "Select all"),
              pic (C::SelectPrev, 0, I::SelectBox, "Extend the selection left", I::ArrowLeft),
              pic (C::SelectNext, 0, I::SelectBox, "Extend the selection right", I::ArrowRight),
              pic (C::SelectMeasure, 0, I::SelectMeasure, "Select the measure"),
              pic (C::MoveLayers, 0, I::MoveLayers, u ("Move layers\xe2\x80\xa6 (move or copy the selection's layers to other layers)")),
              x (pic (C::HideEntry, 0, I::Hide, "Hide or show the note or rest")) },
          selectT },
        { "Transpose", word ("transpose"), {
              pic (C::Transpose, 1, I::WholeStep, "Up a step (in the key)", I::ArrowUp),
              pic (C::Transpose, 2, I::WholeStep, "Down a step (in the key)", I::ArrowDown),
              pic (C::Transpose, 3, I::HalfStep, "Up a half step", I::ArrowUp),
              pic (C::Transpose, 4, I::HalfStep, "Down a half step", I::ArrowDown),
              pic (C::Transpose, 5, I::OctaveStep, "Up an octave", I::ArrowUp),
              pic (C::Transpose, 6, I::OctaveStep, "Down an octave", I::ArrowDown),
              x (pic (C::MoveToStaffAbove, 0, I::StaffUp, "Move to the staff above (on into the next track's staff)")),
              x (pic (C::MoveToStaffBelow, 0, I::StaffDown, "Move to the staff below (on into the next track's staff)")) },
          selectT },
        { "Rhythm", word ("rhythm"), {
              pic (C::DoubleDurations, 0, I::Lengthen, "Lengthen by one grid step (pushes or writes over the music after: see Settings)"),
              pic (C::HalveDurations, 0, I::Shorten, "Shorten by one grid step"),
              pic (C::MoveNoteEarlier, 0, I::MoveEarlier, "Move earlier by one grid step"),
              pic (C::MoveNoteLater, 0, I::MoveLater, "Move later by one grid step (pushes or writes over the music after: see Settings)") },
          selectT },
        // shared by Entry and Selection, always in this order
        { "Accidentals", word ("accidentals"), {
              sym (C::SetAccidental, 5, str ({ Glyph::doubleSharp }), 22, "Double sharp (again: back to the key)"),
              sym (C::SetAccidental, 4, sharp, 22, "Sharp (again: back to the key)"),
              sym (C::SetAccidental, 3, str ({ Glyph::natural }), 22, "Natural (again: back to the key)"),
              sym (C::SetAccidental, 2, flat, 22, "Flat (again: back to the key)"),
              sym (C::SetAccidental, 1, str ({ Glyph::doubleFlat }), 22, "Double flat (again: back to the key)"),
              pic (C::Enharmonic, 0, I::Enharmonic, u ("Enharmonic spelling (cycles C\xe2\x99\xaf, D\xe2\x99\xad, B\xf0\x9d\x84\xaa)")) },
          bothT },
        { "Articulations", word ("articulations"), {
              sym (C::Staccato, 0, str ({ Glyph::staccatoAbove }), 26, "Staccato (plays short)"),
              sym (C::Tenuto, 0, str ({ Glyph::tenutoAbove }), 26, "Tenuto (plays full length)"),
              sym (C::Accent, 0, str ({ Glyph::accentAbove }), 26, "Accent (plays louder)") },
          bothT },
        // lines on the music: slurs and octave lines (hairpins later)
        { "Lines", word ("lines"), {
              pic (C::SlurStart, 0, I::SlurStart, "Slur starts here (slurred notes connect)"),
              pic (C::SlurEnd, 0, I::SlurEnd, "Slur ends here (the last note is lifted)"),
              sym (C::OctaveLine, 5, str ({ ottava }), 18, "Automatic octave lines (past 3 ledger lines)", I::Auto),
              sym (C::OctaveLine, 1, str ({ ottavaAlta }), 18, "8va (written an octave lower, sounds where it is)"),
              sym (C::OctaveLine, 2, str ({ ottavaBassaVb }), 18, "8vb (written an octave higher)"),
              sym (C::OctaveLine, 3, str ({ quindicesimaAlta }), 18, "15ma (written two octaves lower)"),
              sym (C::OctaveLine, 4, str ({ quindicesimaBassaMb }), 18, "15mb (written two octaves higher)"),
              x (sym (C::OctaveLine, 0, str ({ ottava }), 18, "No octave line (notes written where they sound)", I::Cross)) },
          bothT },
        { "Dynamics", word ("dynamics"), dynamics, bothT },
        { "Stems & beams", word ("stems & beams"), {
              pic (C::FreezeStem, 0, I::StemFlip, "Flip stem (with the notes beamed to it; the whole selection in Select)"),
              x (pic (C::AutoStem, 0, I::StemFlip, "Automatic stem direction", I::Auto)),
              pic (C::BreakJoinBeam, 0, I::BeamBreak, "Break or join the beam (in Select, beam the selection together)"),
              x (pic (C::ResetBeams, 0, I::Beam, "Reset beams (by the time signature)", I::Auto)),
              pic (C::FlatBeam, 0, I::BeamFlat, "Flat beam") },
          bothT },
        // staff and measure act at the insertion bar, or the selection's first measure.
        // The staff tab shows the clef button, the key menus and grand staff (controls, not palette buttons).
        { "Staff", word ("staff"), {}, bothT },
        { "Measure", word ("measure"), {
              pic (C::MeasureMenu, 0, I::StaffMeasure, u ("Measure\xe2\x80\xa6 (barlines, repeats, endings and every measure setting)"), I::Menu),
              [&] { auto it = pic (C::MeterDialog, 0, I::None, u ("Time signature\xe2\x80\xa6 (type any meter: 7/8, (2+3)/8, 2/8+3/8...)")); it.glyph = str ({ (juce::juce_wchar) 0xE084 }) + "\n" + str ({ (juce::juce_wchar) 0xE088 }); it.staffLine = 0; return it; }(),
              pic (C::DeleteMeasures, 0, I::StaffMeasure, "Delete the measure (the music after it moves up)", I::Minus) },
          bothT },
    };
    staffPalette = 0;
    while (staffPalette < (int) palettes.size() && palettes[(size_t) staffPalette].name != "Staff") ++staffPalette;

    // extras: buttons with a picture that aren't in the basic palettes; Graham adds them to his own tabs
    const std::vector<PaletteItem> spares {
        sym (C::OctaveUp, 0, str ({ ottava }), 18, "Insertion bar up an octave", I::ArrowUp),
        sym (C::OctaveDown, 0, str ({ ottava }), 18, "Insertion bar down an octave", I::ArrowDown),
        sym (C::CursorUp, 0, str ({ head }), 22, "Insertion bar up a step", I::ArrowUp),
        sym (C::CursorDown, 0, str ({ head }), 22, "Insertion bar down a step", I::ArrowDown),
        sym (C::PrevEntry, 0, str ({ quarter }), 22, "Previous note", I::ArrowLeft),
        sym (C::NextEntry, 0, str ({ quarter }), 22, "Next note", I::ArrowRight),
        pic (C::PrevMeasure, 0, I::StaffMeasure, "Previous measure", I::ArrowLeft),
        pic (C::NextMeasure, 0, I::StaffMeasure, "Next measure", I::ArrowRight),
        pic (C::StaffUp, 0, I::Staff, "Insertion bar to the staff above", I::ArrowUp),
        pic (C::StaffDown, 0, I::Staff, "Insertion bar to the staff below", I::ArrowDown),
        pic (C::PrevClip, 0, I::Clip, "Previous clip", I::ArrowLeft),
        pic (C::NextClip, 0, I::Clip, "Next clip", I::ArrowRight),
        pic (C::LoopBrackets, 0, I::Loop, "Loop: show or hide the loop brackets"),
        pic (C::LoopNew, 0, I::Loop, "New loop bracket", I::Plus),
        pic (C::LoopSwitch, 0, I::Loop, "Loop bracket on / off", I::Swap),
        pic (C::LoopMode, 0, I::PlayCustom, "Loop bracket's play mode", I::ArrowRight),
        [&] { auto it = pic (C::LoopPasses, 0, I::None, "Loop bracket's number of passes"); it.text = "(n)"; return it; }(),
        pic (C::LoopDelete, 0, I::Loop, "Delete loop bracket", I::Cross),
        pic (C::RaiseHalfStep, 0, I::HalfStep, "Raise a half step", I::ArrowUp),
        pic (C::LowerHalfStep, 0, I::HalfStep, "Lower a half step", I::ArrowDown),
        sym (C::AddChordNote, 0, str ({ head }), 22, "Add a chord note", I::Plus),
        sym (C::RemoveChordNote, 0, str ({ head }), 22, "Remove a chord note", I::Minus),
        [&] { auto it = pic (C::ToggleFrame, 0, I::None, "Leave the entry frame, or go back into the last measure"); it.text = "esc"; return it; }(),
    };
    catalogue.clear();
    for (int i = 0; i < (int) palettes.size(); ++i)
        for (const auto& it : palettes[(size_t) i].items)
            catalogue.push_back ({ it, it.extra ? -1 : i, it.extra });
    for (const auto& it : spares)
        if (catalogueItem (it.cmd, it.arg) == nullptr)
            catalogue.push_back ({ it, -1, true });
    fixedPalettes = (int) palettes.size();
    loadButtonChoices();

    tabNameEditor.setFont (HouseLook::uiFont (12.0f));
    tabNameEditor.setJustification (juce::Justification::centred);
    tabNameEditor.onReturnKey = [this] { finishTabRename (true); };
    tabNameEditor.onEscapeKey = [this] { finishTabRename (false); };
    tabNameEditor.onFocusLost = [this] { finishTabRename (true); };
    addChildComponent (tabNameEditor);
    rebuildTabs();
    showPalette (firstPaletteFor (proc.tool));
}

// the tabs: the fixed palettes, then one per custom tab (its name, or a star while it has none)
void StaffPaperEditor::rebuildTabs()
{
    palettes.resize ((size_t) fixedPalettes);
    {
        // the custom bar: one palette whose tab names the bar shown (the custom picture while it has no name); a click picks a bar
        const int ci = customIndexOf (fixedPalettes);
        const auto name = ci >= 0 ? customTabs[(size_t) ci].name : juce::String();
        Palette pal { name.isEmpty() ? juce::String ("My tools") : name, {}, {}, 0 };
        pal.tab = PaletteItem { Command::None, 0, name, {}, 0, 0, name.isEmpty() ? Icon::Custom : Icon::None, {} };
        palettes.push_back (pal);
    }
    for (auto& t : paletteTabs) removeChildComponent (t.get());
    paletteTabs.clear();
    for (int i = 0; i < (int) palettes.size(); ++i)
    {
        auto b = makeButton (palettes[(size_t) i].tab);
        b->setRadioGroupId (88);
        b->setWantsKeyboardFocus (false);
        b->setMouseClickGrabsKeyboardFocus (false);
        b->setTooltip (palettes[(size_t) i].name + (i >= fixedPalettes ? " (your own bar: click to pick, add, rename or delete a bar)" : " palette"));
        b->setTitle (palettes[(size_t) i].name);
        b->onClick = [this, i] { tabClicked (i); };
        if (i == customPalette()) b->onRightClick = [this] { showCustomMenu(); };
        addAndMakeVisible (*b);
        paletteTabs.push_back (std::move (b));
    }
    if (openPalette >= (int) palettes.size()) openPalette = 0;
}

void StaffPaperEditor::tabClicked (int index)
{
    if (index == customPalette()) { showPalette (index); showCustomMenu(); return; }
    showPalette (index);
}

void StaffPaperEditor::setCustomShown (bool on)
{
    customShown = on;
    if (on)
    {
        if (customTabs.empty()) { customTabs.push_back ({}); saveButtonChoices(); rebuildTabs(); }
        showPalette (customPalette());
        // an empty bar: straight to the shortcut list, where a click on a picture adds it
        const int ci = customIndexOf (customPalette());
        if (ci >= 0 && customTabs[(size_t) ci].keys.empty() && ! overlay) showCommandsWindow();
    }
    else
    {
        const int last = lastPalette[(size_t) proc.tool];
        showPalette (last >= 0 && last < fixedPalettes && paletteForTool (last) ? last : firstPaletteFor (proc.tool));
    }
    refreshToolbar();
}

// the custom button's menu (also the bar name's): pick a bar, make a new one, rename or delete this one
void StaffPaperEditor::showCustomMenu()
{
    juce::PopupMenu m;
    const int cur = customIndexOf (customPalette());
    for (int ci = 0; ci < (int) customTabs.size(); ++ci)
    {
        const auto& n = customTabs[(size_t) ci].name;
        m.addItem (n.isEmpty() ? juce::String ("Bar ") + juce::String (ci + 1) + " (no name yet)" : n, true, customShown && ci == cur, [this, ci] {
            lastCustom = ci;
            customScroll = 0;
            rebuildTabs();
            setCustomShown (true);
        });
    }
    if (! customTabs.empty()) m.addSeparator();
    m.addItem ("New bar", [this] {
        customTabs.push_back ({});
        lastCustom = (int) customTabs.size() - 1;
        saveButtonChoices();
        rebuildTabs();
        setCustomShown (true);
        startTabRename (lastCustom);
    });
    if (cur >= 0)
    {
        m.addItem ("Rename this bar", [this, cur] { if (! customShown) setCustomShown (true); startTabRename (cur); });
        m.addItem ("Delete this bar", [this, cur] {
            customTabs.erase (customTabs.begin() + cur);
            lastCustom = 0;
            saveButtonChoices();
            rebuildTabs();
            setCustomShown (! customTabs.empty() && customShown);
        });
    }
    m.addItem ("Add buttons... (in the shortcut list, click a picture)", [this] { showCommandsWindow(); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&customButton));
}

void StaffPaperEditor::startTabRename (int ci)
{
    const int index = customPalette();
    if (index >= (int) paletteTabs.size() || ci >= (int) customTabs.size()) return;
    lastCustom = ci;
    renamingTab = ci;
    auto r = paletteTabs[(size_t) index]->getBounds();
    tabNameEditor.setBounds (r.withSizeKeepingCentre (std::max (110, r.getWidth()), r.getHeight()));
    tabNameEditor.setText (customTabs[(size_t) ci].name, false);
    tabNameEditor.setTextToShowWhenEmpty ("Tab name", look.palette().muted);
    tabNameEditor.setVisible (true);
    tabNameEditor.toFront (true);
    tabNameEditor.selectAll();
    tabNameEditor.grabKeyboardFocus();
}

void StaffPaperEditor::finishTabRename (bool keep)
{
    if (renamingTab < 0) return;
    const int ci = renamingTab;
    renamingTab = -1;
    tabNameEditor.setVisible (false);
    if (keep && ci < (int) customTabs.size())
    {
        customTabs[(size_t) ci].name = tabNameEditor.getText().trim().removeCharacters ("\r\n");
        saveButtonChoices();
        rebuildTabs();
        showPalette (customPalette());
    }
    staff.grabKeyboardFocus();
}

void StaffPaperEditor::setGridSize (int g)
{
    proc.grid = juce::jlimit (0, 10, g);
    staff.setGrid (proc.grid >= 10 ? 11 : proc.grid);
    gridButton.setGrid (proc.grid);
    gridButton.setTooltip ("Grid: " + StaffView::gridName (proc.grid)
                           + (proc.grid == 0 ? " (the insertion bar moves from note to note, the classic way)"
                                              : " (the insertion bar steps through empty beats by this value; also what the Selection tool and the playheads snap to, and the step of Lengthen and Shorten)"));
}

void StaffPaperEditor::showGridMenu()
{
    juce::PopupMenu m;
    for (int g = 0; g <= 10; ++g)
    {
        juce::PopupMenu::Item it;
        it.itemID = g + 1;
        it.text = StaffView::gridName (g); // for screen readers; the picture is what shows
        it.customComponent = new GridMenuItem (g, g == proc.grid);
        m.addItem (std::move (it));
    }
    juce::Component::SafePointer<StaffPaperEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&gridButton), [safe] (int r) {
        if (safe == nullptr) return;
        if (r > 0) safe->setGridSize (r - 1);
        safe->staff.grabKeyboardFocus();
    });
}

std::unique_ptr<IconButton> StaffPaperEditor::makeButton (const PaletteItem& it)
{
    auto b = std::make_unique<IconButton> (it.icon, it.text);
    if (it.glyph.isNotEmpty()) b->setGlyph (it.glyph, it.glyphSize, it.glyphY);
    b->setBadge (it.badge);
    if (it.staffLine >= 0) b->setStaffLine (it.staffLine);
    return b;
}

int StaffPaperEditor::firstPaletteFor (int tool) const
{
    for (int i = 0; i < (int) palettes.size(); ++i)
        if (i != customPalette() && (palettes[(size_t) i].tools & (1 << tool)) && paletteHasButtons (i)) return i;
    return 0;
}

bool StaffPaperEditor::paletteForTool (int index) const
{
    if (index < 0 || index >= (int) palettes.size()) return false;
    if (customShown) return index == customPalette();
    return (palettes[(size_t) index].tools & (1 << proc.tool)) != 0 && paletteHasButtons (index);
}

bool StaffPaperEditor::paletteHasButtons (int index) const
{
    if (index == customPalette() || index == staffPalette) return true; // the custom bar shows even while empty
    for (const auto& c : catalogue)
        if (c.home == index && buttonShown (c)) return true;
    return false;
}

juce::String StaffPaperEditor::buttonKey (Command c, int arg)
{
    return juce::String (commandName (c)) + " " + juce::String (arg);
}

const StaffPaperEditor::CatalogueItem* StaffPaperEditor::catalogueItem (Command c, int arg) const
{
    for (const auto& it : catalogue)
        if (it.item.cmd == c && it.item.arg == arg && ! it.item.restSwitch) return &it;
    return nullptr;
}

// lit in the shortcut list: in its own palette, or in any custom tab
bool StaffPaperEditor::buttonShown (const CatalogueItem& c) const
{
    if (c.item.restSwitch) return true;
    const auto k = buttonKey (c.item.cmd, c.item.arg);
    if (c.home >= 0 && buttonsHidden.count (k) == 0) return true;
    for (const auto& ct : customTabs)
        if (std::find (ct.keys.begin(), ct.keys.end(), k) != ct.keys.end()) return true;
    return false;
}

std::vector<int> StaffPaperEditor::pictureArgs (Command c) const
{
    std::vector<int> args;
    for (const auto& it : catalogue)
        if (it.item.cmd == c && ! it.item.restSwitch) args.push_back (it.item.arg);
    return args;
}

std::unique_ptr<IconButton> StaffPaperEditor::pictureFor (Command c, int arg) const
{
    const auto* it = catalogueItem (c, arg);
    if (it == nullptr) return nullptr;
    auto b = makeButton (it->item);
    b->toggleLook = true;
    b->setToggleState (buttonShown (*it), juce::dontSendNotification);
    return b;
}

// a click on a picture in the shortcut list: a basic button goes in or out of its own palette; an extra one
// goes into the custom tab used last (made if there is none), or out of every custom tab
void StaffPaperEditor::toggleButton (Command c, int arg)
{
    const auto* it = catalogueItem (c, arg);
    if (it == nullptr) return;
    const auto k = buttonKey (c, arg);
    if (it->home >= 0)
    {
        if (buttonsHidden.count (k)) buttonsHidden.erase (k);
        else buttonsHidden.insert (k);
    }
    else if (buttonShown (*it))
    {
        for (auto& ct : customTabs) ct.keys.erase (std::remove (ct.keys.begin(), ct.keys.end(), k), ct.keys.end());
    }
    else
    {
        if (customTabs.empty()) { customTabs.push_back ({}); rebuildTabs(); }
        lastCustom = juce::jlimit (0, (int) customTabs.size() - 1, lastCustom);
        customTabs[(size_t) lastCustom].keys.push_back (k);
    }
    saveButtonChoices();
    showPalette (paletteForTool (openPalette) ? openPalette : firstPaletteFor (proc.tool));
}

// a right-click on a picture: choose which tabs it sits in
void StaffPaperEditor::showButtonMenu (Command c, int arg, std::function<void()> done)
{
    const auto* it = catalogueItem (c, arg);
    if (it == nullptr) return;
    const auto k = buttonKey (c, arg);
    juce::PopupMenu m;
    auto after = [this, done] {
        saveButtonChoices();
        rebuildTabs();
        showPalette (paletteForTool (openPalette) ? openPalette : firstPaletteFor (proc.tool));
        if (done) done();
    };
    if (it->home >= 0)
    {
        const bool in = buttonsHidden.count (k) == 0;
        m.addItem ("In " + palettes[(size_t) it->home].name.toLowerCase(), true, in, [this, k, in, after] {
            if (in) buttonsHidden.insert (k); else buttonsHidden.erase (k);
            after();
        });
        m.addSeparator();
    }
    for (int ci = 0; ci < (int) customTabs.size(); ++ci)
    {
        auto& keys = customTabs[(size_t) ci].keys;
        const bool in = std::find (keys.begin(), keys.end(), k) != keys.end();
        const auto name = customTabs[(size_t) ci].name.isEmpty() ? juce::String ("Bar ") + juce::String (ci + 1) + " (no name yet)" : customTabs[(size_t) ci].name;
        m.addItem (name, true, in, [this, ci, k, in, after] {
            auto& ks = customTabs[(size_t) ci].keys;
            if (in) ks.erase (std::remove (ks.begin(), ks.end(), k), ks.end());
            else { ks.push_back (k); lastCustom = ci; }
            after();
        });
    }
    m.addItem ("New bar with this button", [this, k, after] {
        customTabs.push_back ({ {}, { k } });
        lastCustom = (int) customTabs.size() - 1;
        after();
    });
    m.showMenuAsync (juce::PopupMenu::Options());
}

juce::File StaffPaperEditor::buttonsFile() const
{
    return proc.keyMapFile().getSiblingFile ("palette-buttons.txt");
}

// the shared file: "hide <Command> <arg>" for basic buttons taken out; "tab <name>" starts a custom tab,
// "button <Command> <arg>" lines after it are its buttons in order
void StaffPaperEditor::loadButtonChoices()
{
    buttonsHidden.clear();
    customTabs.clear();
    const auto f = buttonsFile();
    buttonsFileTime = f.existsAsFile() ? f.getLastModificationTime().toMilliseconds() : 0;
    if (! f.existsAsFile()) return;
    for (const auto& raw : juce::StringArray::fromLines (f.loadFileAsString()))
    {
        const auto line = raw.trim();
        if (line.startsWith ("tab")) { customTabs.push_back ({ line.fromFirstOccurrenceOf ("tab", false, false).trim(), {} }); continue; }
        const auto t = juce::StringArray::fromTokens (line, " ", "");
        if (t.size() != 3) continue;
        const auto k = t[1] + " " + juce::String (t[2].getIntValue());
        if (t[0] == "hide") buttonsHidden.insert (k);
        else if (t[0] == "button" && ! customTabs.empty()) customTabs.back().keys.push_back (k);
    }
    lastCustom = juce::jlimit (0, std::max (0, (int) customTabs.size() - 1), lastCustom);
}

void StaffPaperEditor::saveButtonChoices()
{
    juce::String out ("# Palette buttons, made in the shortcut list and shared by every instance\n");
    for (const auto& k : buttonsHidden) out << "hide " << k << "\n";
    for (const auto& ct : customTabs)
    {
        out << "tab " << ct.name << "\n";
        for (const auto& k : ct.keys) out << "button " << k << "\n";
    }
    auto f = buttonsFile();
    f.getParentDirectory().createDirectory();
    f.replaceWithText (out);
    buttonsFileTime = f.getLastModificationTime().toMilliseconds();
}

void StaffPaperEditor::showPalette (int index)
{
    openPalette = index;
    if (index != customPalette()) lastPalette[(size_t) proc.tool] = index;
    for (int i = 0; i < (int) paletteTabs.size(); ++i)
        paletteTabs[(size_t) i]->setToggleState (i == index, juce::dontSendNotification);
    paletteButtons.clear();
    std::vector<const CatalogueItem*> items;
    if (const int ci = customIndexOf (index); ci >= 0 && ci < (int) customTabs.size())
    {
        for (const auto& k : customTabs[(size_t) ci].keys)
            for (const auto& e : catalogue)
                if (buttonKey (e.item.cmd, e.item.arg) == k && ! e.item.restSwitch) { items.push_back (&e); break; }
    }
    else
        for (const auto& e : catalogue)
            if (e.home == index && buttonShown (e) && (e.item.restSwitch || buttonsHidden.count (buttonKey (e.item.cmd, e.item.arg)) == 0))
                items.push_back (&e);
    for (const auto* entry : items)
    {
        auto it = entry->item;
        // with the rest switch on, the durations show and enter rests
        if (restEntry && it.restGlyph.isNotEmpty())
        {
            it.cmd = Command::EnterRestValue;
            it.glyph = it.restGlyph;
            it.tip = it.tip.upToLastOccurrenceOf (" note", false, false) + " rest";
        }
        auto b = makeButton (it);
        b->setWantsKeyboardFocus (false);
        b->setMouseClickGrabsKeyboardFocus (false);
        if (it.restSwitch)
        {
            b->toggleLook = true;
            b->setToggleState (restEntry, juce::dontSendNotification);
            b->setTooltip (it.tip);
            b->onClick = [this] { restEntry = ! restEntry; showPalette (openPalette); };
            addAndMakeVisible (*b);
            paletteButtons.push_back (std::move (b));
            continue;
        }
        b->setTooltip (tipFor (it.tip, it.cmd, it.arg));
        const auto cmd = it.cmd;
        const int arg = it.arg;
        b->onClick = [this, cmd, arg] { runCommand (cmd, arg); };
        addAndMakeVisible (*b);
        paletteButtons.push_back (std::move (b));
    }
    resized();
    repaint();
    if (editor) staff.grabKeyboardFocus();
}

void StaffPaperEditor::showCommandsWindow()
{
    if (editor && editor->overflowPending()) return;
    const auto& p = look.palette();
    auto panel = std::make_unique<KeysPanel> (proc, p.panel, p.ink);
    panel->onClose = [this] { overlay.reset(); staff.grabKeyboardFocus(); };
    panel->onKeysChanged = [this] { showPalette (openPalette); refreshToolbar(); };
    panel->pictureFor = [this] (Command c, int a) { return pictureFor (c, a); };
    panel->pictureArgs = [this] (Command c) { return pictureArgs (c); };
    panel->togglePicture = [this] (Command c, int a) { toggleButton (c, a); };
    panel->pictureMenu = [this] (Command c, int a, std::function<void()> done) { showButtonMenu (c, a, std::move (done)); };
    panel->resetPictures = [this] {
        buttonsHidden.clear();
        customTabs.clear();
        saveButtonChoices();
        rebuildTabs();
        showPalette (paletteForTool (openPalette) ? openPalette : firstPaletteFor (proc.tool));
    };
    panel->build();
    auto* searchBox = &panel->search;
    overlay = std::move (panel);
    addAndMakeVisible (*overlay);
    resized();
    searchBox->grabKeyboardFocus();
}

void StaffPaperEditor::showSettings()
{
    if (editor && editor->overflowPending()) return;
    const auto& p = look.palette();
    // the settings of the track shown: this window's own, or the other track being edited here
    auto panel = std::make_unique<SettingsPanel> (proc, p.panel, p.ink,
                                                  remote.active ? "Settings: " + remote.label : juce::String ("Settings"),
                                                  shownScore().playback, shownSettings());
    panel->onClose = [this] { overlay.reset(); staff.grabKeyboardFocus(); };
    panel->onChanged = [this] { edited(); };
    panel->changeTrack = [this] (const std::function<void (TrackSettings&)>& f) { changeShownSettings (f); };
    panel->applyPlayback = [this] (const std::function<void (PlaybackSettings&)>& f, bool all) {
        f (shownScore().playback);
        if (all && ! remote.active)
            for (auto& c : proc.project.clips) f (c.score.playback);
        if (all && remote.active)
            if (auto it = peerProjects.find (remote.uid); it != peerProjects.end() && it->second.ok)
            {
                // the other track's whole clip list, with the clip shown as it is here
                auto& prj = it->second.project;
                for (auto& c : prj.clips) f (c.score.playback);
                if (remote.clip >= 0 && remote.clip < (int) prj.clips.size()) prj.clips[(size_t) remote.clip].score = remote.score;
                proc.sendClipList (remote.uid, prj);
            }
        edited();
    };
    panel->getMidiEntry = [this] { return editor && editor->midiEntry; };
    panel->setMidiEntry = [this] (bool on) { if (editor) editor->midiEntry = on; };
    panel->setOverflow = [this] (int o) {
        proc.overflow = o;
        if (editor) editor->overflowPolicy = (Editor::Overflow) o;
    };
    panel->setNoteSpacing = [this] (float f) {
        proc.noteSpacing = f;
        staff.setNoteSpacing (f);
    };
    panel->setLengthMode = [this] (int m) {
        proc.lengthMode = m;
        if (editor) editor->lengthMode = (Editor::LengthMode) m;
    };
    panel->setDeleteMode = [this] (int d) {
        proc.deleteMode = d;
        if (editor) editor->deletePolicy = (Editor::DeleteMode) d;
    };
    {
        const uint64_t uid = remote.active ? remote.uid : proc.scoreUid;
        auto which = [] (int row) { return row == 0 ? ColourOf::Track : row == 1 ? ColourOf::Playhead : ColourOf::Loop; };
        panel->colourShown = [this, uid, which] (int row) { return shownColour (uid, which (row)); };
        panel->colourPicked = [this, uid, which] (int row) { return pickedColour (uid, which (row)); };
        panel->setColourNumber = [this, uid, which] (int row, int n) { pickColour (uid, which (row), n); };
        panel->colours[0].strip.takenBy = coloursTaken (uid);
        panel->refreshColours (true);
    }
    panel->refreshToggles();
    overlay = std::move (panel);
    addAndMakeVisible (*overlay);
    resized();
}

bool StaffPaperEditor::trackSynced (uint64_t uid) const
{
    if (uid == proc.scoreUid) return proc.project.followHostTempo;
    for (const auto& p : peerList)
        if (p.uid == uid) return p.status.synced;
    return true;
}

void StaffPaperEditor::setTrackSynced (uint64_t uid, bool synced)
{
    if (synced)
        for (auto& p : peerProjects)
            if (p.first == uid) p.second.project.followTrack = 0; // Bitwig leads it now (that track drops its leader too)
    if (uid == proc.scoreUid)
    {
        if (synced) proc.project.followTrack = 0;
        proc.project.followHostTempo = synced;
        if (synced) proc.stopOwnAlone();
        edited();
        return;
    }
    proc.bus.requestSeek (uid, ClipBus::kSetSync - (synced ? 1.0 : 0.0));
    // shown here at once; that track's own status follows
    for (auto& p : peerList)
        if (p.uid == uid) p.status.synced = synced;
}

TrackSettings StaffPaperEditor::settingsOf (uint64_t uid) const
{
    if (uid != proc.scoreUid)
    {
        TrackSettings t;
        if (const auto it = peerProjects.find (uid); it != peerProjects.end() && it->second.ok)
        {
            const auto& p = it->second.project;
            t.cueOnly = p.cueOnly;
            t.followMeter = p.followHostMeter;
            t.midiThru = p.midiThru;
            t.audition = p.audition;
            t.auditionMove = p.auditionMove;
            t.offsetBars = p.offsetBars;
            t.follow = p.followTrack;
        }
        for (const auto& p : peerList)
            if (p.uid == uid) t.tempo = p.status.ownTempo;
        return t;
    }
    return proc.settings();
}

void StaffPaperEditor::changeSettings (uint64_t uid, const std::function<void (TrackSettings&)>& change)
{
    auto t = settingsOf (uid);
    change (t);
    if (uid == proc.scoreUid)
    {
        proc.applySettings (t);
        refreshToolbar();
        return;
    }
    // shown here at once; that track's own project and status follow
    auto it = peerProjects.find (uid);
    if (it == peerProjects.end() || ! it->second.ok) { refreshToolbar(); return; } // not read yet: nothing to change
    {
        auto& p = it->second.project;
        p.cueOnly = t.cueOnly;
        p.followHostMeter = t.followMeter;
        p.midiThru = t.midiThru;
        p.audition = t.audition;
        p.auditionMove = t.auditionMove;
        p.offsetBars = t.offsetBars;
        p.followTrack = t.follow;
    }
    for (auto& p : peerList)
        if (p.uid == uid)
        {
            p.status.ownTempo = t.tempo;
            if (t.follow != 0) p.status.synced = false;
        }
    proc.sendSettings (uid, t);
    refreshToolbar();
}

bool StaffPaperEditor::wouldCircle (uint64_t uid, uint64_t leader) const
{
    // up the chain of leaders from the new one: reaching this track would go round in a circle
    for (int steps = 0; leader != 0 && steps < 64; ++steps)
    {
        if (leader == uid) return true;
        leader = leaderOf (leader);
    }
    return false;
}

void StaffPaperEditor::setLeader (uint64_t uid, uint64_t leader)
{
    if (leader == uid || wouldCircle (uid, leader)) return;
    changeSettings (uid, [leader] (TrackSettings& t) { t.follow = leader; });
}

void StaffPaperEditor::refreshColourButton()
{
    int n = proc.project.colourNumber > 0 ? proc.project.colourNumber : 1;
    if (remote.active)
        for (const auto& p : peerList)
            if (p.uid == remote.uid && NumberedColours::numberOf (p.status.colour) > 0) n = NumberedColours::numberOf (p.status.colour);
    colourButton.setSwatch (NumberedColours::colour (n));
    colourButton.setText (juce::String (n));
}

void StaffPaperEditor::showColourMenu (uint64_t uid, juce::Rectangle<int> screenArea)
{
    if (uid == 0) uid = remote.active ? remote.uid : proc.scoreUid;
    if (screenArea.isEmpty()) screenArea = colourButton.getScreenBounds();
    if (uid != proc.scoreUid)
    {
        refreshPeers();
        if (std::none_of (peerList.begin(), peerList.end(), [uid] (const auto& p) { return p.uid == uid; })) return;
    }
    // two circular strips of numbered swatches: the track's colour (others' colours crossed out) and the selection's
    auto panel = std::make_unique<ColourPanel>();
    panel->track.current = colourNumberOf (uid);
    panel->track.takenBy = coloursTaken (uid);
    panel->selection.current = shownColour (uid, ColourOf::Selection);
    panel->sameAsTrack.setToggleState (pickedColour (uid, ColourOf::Selection) == 0, juce::dontSendNotification);
    juce::Component::SafePointer<StaffPaperEditor> safe (this);
    panel->track.onPick = [safe, uid] (int n) { if (safe) safe->pickColour (uid, ColourOf::Track, n); };
    panel->selection.onPick = [safe, uid, p = panel.get()] (int n) {
        if (! safe) return;
        p->sameAsTrack.setToggleState (false, juce::dontSendNotification);
        safe->pickColour (uid, ColourOf::Selection, n);
    };
    panel->sameAsTrack.onClick = [safe, uid, p = panel.get()] {
        if (! safe) return;
        // automatic, or that same colour kept as it is
        safe->pickColour (uid, ColourOf::Selection, 0);
        const int n = safe->shownColour (uid, ColourOf::Selection);
        if (! p->sameAsTrack.getToggleState()) safe->pickColour (uid, ColourOf::Selection, n);
        p->selection.current = n;
        p->selection.centreOn (n);
    };
    panel->track.centreOn (panel->track.current);
    panel->selection.centreOn (panel->selection.current);
    panel->setSize (ColourPanel::preferredWidth(), ColourPanel::preferredHeight());
    juce::CallOutBox::launchAsynchronously (std::move (panel), screenArea, nullptr);
}

bool StaffPaperEditor::keyPressed (const juce::KeyPress& k)
{
    if (editor && editor->overflowPending() && overlay) return overlay->keyPressed (k);
    if (overlay && k == juce::KeyPress::escapeKey)
    {
        overlay.reset();
        staff.grabKeyboardFocus();
        return true;
    }
    // keys that reach the window itself go to the staff
    if (! overlay) return staff.keyPressed (k);
    return false;
}

namespace
{
constexpr int kHeaderH = 48, kTrackRowH = 20, kLauncherH = 66 + kTrackRowH, kToolbarH = 46, kPaletteH = 46, kStatusH = 24;
}

void StaffPaperEditor::paint (juce::Graphics& g)
{
    const auto& p = look.palette();
    const bool dark = look.isDark();
    g.fillAll (p.page);
    auto r = getLocalBounds();

    // header and toolbars share the panel colour, with hairlines between
    auto header = r.removeFromTop (kHeaderH);
    g.setGradientFill (juce::ColourGradient (p.panel.brighter (dark ? 0.04f : 0.0f), 0, 0, p.panel, 0, (float) kHeaderH, false));
    g.fillRect (header);
    r.removeFromTop (kLauncherH); // the clip strip paints itself
    auto bars = r.removeFromTop (kToolbarH + kPaletteH);
    g.setColour (p.panel);
    g.fillRect (bars);
    g.setColour (p.line);
    g.fillRect (header.removeFromBottom (1));
    g.setColour (p.line.withAlpha (0.6f));
    g.fillRect (bars.getX() + 8, bars.getY() + kToolbarH - 1, bars.getWidth() - 16, 1);
    g.setColour (p.line);
    g.fillRect (bars.removeFromBottom (1));
    // a soft shadow onto the staff paper
    g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (dark ? 0.35f : 0.08f), 0, (float) bars.getBottom() + 1,
                                             juce::Colours::transparentBlack, 0, (float) bars.getBottom() + 7, false));
    g.fillRect (r.getX(), bars.getBottom() + 1, r.getWidth(), 6);

    // group separators and small captions
    g.setColour (p.line);
    for (int x : separators)
        if (x < 0)
            g.fillRect (-x, kHeaderH + kLauncherH + kToolbarH + 10, 1, kPaletteH - 20);
        else
            g.fillRect (x, kHeaderH + kLauncherH + 11, 1, kToolbarH - 22);

    // status bar: the hint line on the left (reserved), messages in the middle, transport on the right
    auto bar = getLocalBounds().removeFromBottom (kStatusH);
    g.setColour (p.panel);
    g.fillRect (bar);
    g.setColour (p.line);
    g.fillRect (bar.removeFromTop (1));
    auto hintArea = bar.reduced (10, 0).removeFromLeft (juce::jmin (440, bar.getWidth() * 2 / 5));
    if (hint.isNotEmpty())
    {
        const auto name = hint.upToFirstOccurrenceOf ("\t", false, false), keys = hint.fromFirstOccurrenceOf ("\t", false, false);
        const auto nameFont = HouseLook::uiFont (11.0f, false), keyFont = HouseLook::uiFont (11.0f);
        auto area = hintArea;
        const int kw = keys.isEmpty() ? 0 : juce::roundToInt (juce::GlyphArrangement::getStringWidth (keyFont, keys)) + 12;
        const int nw = juce::jmin (area.getWidth() - kw, juce::roundToInt (juce::GlyphArrangement::getStringWidth (nameFont, name)) + 2);
        g.setColour (p.ink);
        g.setFont (nameFont);
        g.drawText (name, area.removeFromLeft (nw), juce::Justification::centredLeft, true);
        if (kw > 0)
        {
            g.setColour (look.palette().accentMark());
            g.setFont (keyFont);
            g.drawText (keys, area.withTrimmedLeft (10), juce::Justification::centredLeft, false);
        }
    }
    g.setColour (p.muted);
    g.setFont (HouseLook::uiFont (12.0f, false));
    juce::String status;
    if (lastKey.isNotEmpty())
        status << "Key: " << lastKey << "  " << (lastCommand.isNotEmpty() ? juce::String (juce::CharPointer_UTF8 ("\xe2\x86\x92 ")) + lastCommand : juce::String ("(not a command, passed to Bitwig)"));
    if (editor && ! editor->lastMessage().empty()) status << "    " << juce::String (editor->lastMessage());
    if (editor && editor->midiEntry) status << "    MIDI entry on";
    {
        // following Bitwig's time signature, but this clip has music in another one: it keeps its own
        const auto& sc = shownScore();
        if (shownSettings().followMeter && proc.hostHasMeter.load() && sc.timeSig != TimeSig { proc.hostNum.load(), proc.hostDen.load() }
            && hasWrittenNotes (sc))
            status << "    This clip keeps its own " << juce::String (meterLabel (sc.timeSig)) << " (it has music in it)";
    }
    if (notice.isNotEmpty()) status = notice;
    g.drawText (status, bar.withTrimmedLeft (hintArea.getRight() + 16).withTrimmedRight (260), juce::Justification::centredLeft, true);
    juce::String right;
    if (proc.trackName.isNotEmpty()) right << proc.trackName << "    ";
    if (proc.project.followHostTempo)
        right << "Bitwig " << (proc.hostPlaying.load() ? "playing" : "stopped") << "  " << juce::String (proc.hostTempo.load(), 1) << " BPM";
    else
    {
        juce::String leaderName;
        if (proc.project.followTrack != 0)
            for (const auto& r : scoreRows())
                if (r.key == proc.project.followTrack) leaderName = r.label;
        right << (leaderName.isNotEmpty() ? "Follows " + leaderName + "  " : juce::String ("Own transport  "))
              << (proc.ownPlaying.load() ? "playing" : "stopped") << "  " << juce::String (proc.hostTempo.load(), 1) << " BPM";
    }
    if (proc.hostHasMeter.load()) right << "  " << proc.hostNum.load() << "/" << proc.hostDen.load();
    g.drawText (right, bar.reduced (10, 0), juce::Justification::centredRight);
}

void StaffPaperEditor::resized()
{
    auto r = getLocalBounds();
    separators.clear();
    constexpr int bh = 30; // button height

    auto row = [bh] (juce::Rectangle<int> band) { return band.withSizeKeepingCentre (band.getWidth() - 20, bh); };
    auto placeL = [] (juce::Rectangle<int>& b, juce::Component& c, int w, int gap) {
        c.setBounds (b.removeFromLeft (w));
        b.removeFromLeft (gap);
    };
    auto placeR = [] (juce::Rectangle<int>& b, juce::Component& c, int w, int gap) {
        c.setBounds (b.removeFromRight (w));
        b.removeFromRight (gap);
    };
    auto fit = [] (IconButton& b) { return b.idealWidth(); };

    // header
    {
        auto b = row (r.removeFromTop (kHeaderH));
        placeR (b, colourButton, fit (colourButton), 6);
        placeR (b, themeButton, 32, 6);
        placeR (b, zoomIn, 30, 0);
        placeR (b, zoomOut, 30, 12);
        placeR (b, settingsButton, 34, 6);
        placeR (b, commandsButton, 34, 12);
        placeR (b, dragButton, fit (dragButton), 6);
        placeR (b, exportButton, fit (exportButton), 0);
        placeR (b, importButton, fit (importButton), 12);
        placeR (b, hearMoveButton, fit (hearMoveButton), 0);
        placeR (b, hearButton, fit (hearButton), 12);
        placeR (b, redoButton, 32, 0);
        placeR (b, undoButton, 32, 16);
        auto left = b;
        const int wanted = 44 + juce::roundToInt (juce::GlyphArrangement::getStringWidth (HouseLook::uiFont (17.0f), title.name)) + 12;
        const int titleW = juce::jlimit (120, std::max (120, left.getWidth() - 4 * 36 - 40), wanted);
        title.setBounds (left.removeFromLeft (titleW).withSizeKeepingCentre (titleW, 36));
        left.removeFromLeft (8);
        // Graham's order: New and Delete side by side, a small gap, the three splits (start of the measure,
        // the insertion bar, end of the measure), a small gap, Duplicate (Loop sits in the transport)
        placeL (left, newClip, fit (newClip), 0);
        placeL (left, delClip, 32, 10);
        placeL (left, splitMeasureClip, 32, 0);
        placeL (left, splitClip, 32, 0);
        placeL (left, splitEndClip, 32, 10);
        placeL (left, dupClip, 32, 4);
        left = left.withLeft (dupClip.getRight());
        // transport and sync, centred in the room between the clip buttons and undo: tempo sync, start with
        // Bitwig or cued clips only (when synced), All play and All stop, the tempo, the meter sync (always the
        // same place: buttons that don't apply are greyed). Each clip plays and stops from its own button.
        std::vector<std::pair<juce::Component*, int>> transport { { &tempoSync, fit (tempoSync) }, { &cueButton, 32 },
                                                                  { &playButton, 32 }, { &stopButton, 32 }, { &loopButton, 32 },
                                                                  { &tempoSlider, 96 }, { &meterSync, fit (meterSync) } };
        // All play and All stop touch; the rest sit 6 apart
        auto gapAfter = [&] (size_t i) { return (i + 1 < transport.size() && i != 2) ? 6 : 0; };
        int tw = 0;
        for (size_t i = 0; i < transport.size(); ++i)
            tw += transport[i].second + gapAfter (i);
        auto room = left.withTrimmedLeft (12).withRight (undoButton.getX() - 16);
        // short of room: the clip buttons give way first
        for (auto* c : std::initializer_list<juce::Component*> { &dupClip, &splitEndClip, &splitClip, &splitMeasureClip, &delClip, &newClip })
            if (room.getWidth() < tw && c->getWidth() > 0)
            {
                room.setLeft (c->getX());
                c->setBounds ({});
            }
        const int x0 = room.getX() + std::max (0, (room.getWidth() - tw) / 2);
        auto t = juce::Rectangle<int> (x0, b.getY(), tw, b.getHeight());
        for (size_t i = 0; i < transport.size(); ++i)
            placeL (t, *transport[i].first, transport[i].second, gapAfter (i));
    }

    // launcher row: the clip strip across the whole width
    clips.rightReserve = 0;
    {
        auto band = r.removeFromTop (kLauncherH);
        tracks.setBounds (band.removeFromTop (kTrackRowH));
        clips.setBounds (band);
    }

    // Lay out groups of controls across a row: controls in a group sit `inner`
    // apart, and the free space is shared out evenly between the groups, so the
    // row is filled edge to edge with even margins.
    struct Item { juce::Component* c; int w; int gapAfter; };
    auto layoutRow = [] (juce::Rectangle<int> b, std::vector<std::vector<Item>> groups, std::vector<int>& seps, bool palette) {
        int used = 0;
        for (auto& g : groups)
            for (size_t i = 0; i < g.size(); ++i) used += g[i].w + (i + 1 < g.size() ? g[i].gapAfter : 0);
        const int nGaps = (int) groups.size() - 1;
        const int minGap = 20;
        // too narrow: drop controls from the last group until it fits
        while (! groups.empty() && used + nGaps * minGap > b.getWidth() && ! groups.back().empty())
        {
            auto& last = groups.back();
            last.back().c->setBounds ({});
            used -= last.back().w + (last.size() > 1 ? last[last.size() - 2].gapAfter : 0);
            last.pop_back();
        }
        const int gap = nGaps > 0 ? std::min (std::max (minGap, (b.getWidth() - used) / nGaps), palette ? minGap : 1000) : 0;
        int x = b.getX();
        for (size_t gi = 0; gi < groups.size(); ++gi)
        {
            for (size_t i = 0; i < groups[gi].size(); ++i)
            {
                auto& it = groups[gi][i];
                it.c->setBounds (x, b.getY(), it.w, b.getHeight());
                x += it.w + (i + 1 < groups[gi].size() ? it.gapAfter : 0);
            }
            if (gi + 1 < groups.size())
            {
                seps.push_back (palette ? -(x + gap / 2) : x + gap / 2);
                x += gap;
            }
        }
        return b.getRight() - x; // what is left over
    };

    // main toolbar: tools, layers, staves and clefs, grid
    {
        auto b = row (r.removeFromTop (kToolbarH));
        std::vector<std::vector<Item>> groups;
        // the grid size first, on its own: it serves every tool
        // Graham's layout: the grid, then the tools right next to it on the left; the layers centred in
        // the row; the score button on the right. No dividers.
        juce::ignoreUnused (groups);
        staffUpButton.setVisible (false); // these two live in the Transpose palette
        staffDownButton.setVisible (false);
        auto left = b;
        placeL (left, gridButton, gridButton.idealWidth(), 12);
        placeL (left, entryTool, fit (entryTool), 0);
        placeL (left, selectTool, fit (selectTool), 0);
        staffTool.setVisible (false);
        placeL (left, customButton, fit (customButton), 0);
        const int toolsRight = customButton.getRight();
        auto right = b;
        placeR (right, scoreButton, fit (scoreButton), 0);
        const int layersW = 44 + 6 + kLayers * 34;
        int lx = b.getCentreX() - layersW / 2;
        lx = juce::jlimit (toolsRight + 20, std::max (toolsRight + 20, scoreButton.getX() - 20 - layersW), lx);
        auto lay = juce::Rectangle<int> (lx, b.getY(), layersW, b.getHeight());
        placeL (lay, layerCaption, 44, 6);
        for (int l = 0; l < kLayers; ++l) placeL (lay, layerButtons[l], 34, 0);
    }

    // palette row: tabs, then the open palette's buttons, widened to fill the row
    {
        auto b = row (r.removeFromTop (kPaletteH));
        // the tool's own controls first: Insert for Entry, the grid for Select, clef, key and grand staff for Staff
        std::vector<Item> lead;
        const bool staffTab = openPalette == staffPalette && ! customShown;
        for (juce::Component* c : { (juce::Component*) &clefButton, (juce::Component*) &tonicButton, (juce::Component*) &scaleBox,
                                    (juce::Component*) &grandStaffButton })
            c->setVisible (staffTab);
        if (proc.tool == 0)
        {
            lead.push_back ({ &insertButton, fit (insertButton), 6 });
            lead.push_back ({ &frameButton, fit (frameButton), 0 });
        }
        // then only the palettes this tool uses
        std::vector<Item> tabs;
        std::vector<size_t> shownTabs;
        for (size_t i = 0; i < paletteTabs.size(); ++i)
        {
            const bool on = paletteForTool ((int) i);
            paletteTabs[i]->setVisible (on);
            if (on) shownTabs.push_back (i);
        }
        for (size_t k = 0; k < shownTabs.size(); ++k)
        {
            auto& t = paletteTabs[shownTabs[k]];
            t->setConnectedEdges ((k > 0 ? juce::Button::ConnectedOnLeft : 0) | (k + 1 < shownTabs.size() ? juce::Button::ConnectedOnRight : 0));
            tabs.push_back ({ t.get(), t->idealWidth() + 6, 0 });
        }
        int tabsW = 0;
        for (auto& t : tabs) tabsW += t.w;
        const int gapButtons = 6;
        int buttonsW = 0;
        for (auto& pb : paletteButtons) buttonsW += std::max (38, pb->idealWidth()) + gapButtons;
        buttonsW -= gapButtons;
        int leadW = 0;
        for (size_t i = 0; i < lead.size(); ++i) leadW += lead[i].w + (i + 1 < lead.size() ? lead[i].gapAfter : 0);
        const int room = b.getWidth() - leadW - 20 - tabsW - 20 - buttonsW;
        // share the spare room out over the buttons (up to a sensible size); when short of room, they narrow a little
        const int n = std::max (1, (int) paletteButtons.size());
        const int extra = juce::jlimit (-18, 26, room < 0 ? (room - n + 1) / n : room / n);
        std::vector<Item> buttons;
        for (auto& pb : paletteButtons) buttons.push_back ({ pb.get(), std::max (30, std::max (38, pb->idealWidth()) + extra), gapButtons });
        if (staffTab)
        {
            // the staff tab: grand staff, the clef and the tonic (the same square), the scale menu
            buttons.push_back ({ &grandStaffButton, fit (grandStaffButton), 8 });
            buttons.push_back ({ &clefButton, b.getHeight(), 8 });
            buttons.push_back ({ &tonicButton, b.getHeight(), 4 });
            buttons.push_back ({ &scaleBox, 150, 0 });
        }
        customLock.setVisible (false);
        customDrag.setVisible (false);
        if (customShown && ! paletteButtons.empty())
        {
            // the My tools bar: whole buttons at their own size; what doesn't fit waits beyond the edge
            const int bw = 44;
            customStep = bw + gapButtons;
            int fixedW = leadW + (lead.empty() ? 0 : 20) + tabsW + 20;
            const int all = (int) paletteButtons.size();
            int fits = std::max (1, (b.getWidth() - fixedW + gapButtons) / customStep);
            const bool overflow = fits < all;
            if (overflow) fits = std::max (1, (b.getWidth() - fixedW - 40 - 12 + gapButtons) / customStep);
            customFits = fits;
            customScroll = juce::jlimit (0, std::max (0, all - fits), customScroll);
            if (! overflow) { customScroll = 0; customUnlocked = false; customLock.setIcon (Icon::Lock); customLock.setToggleState (false, juce::dontSendNotification); }
            buttons.clear();
            for (int k = 0; k < all; ++k)
            {
                auto& pb = paletteButtons[(size_t) k];
                const bool in = k >= customScroll && k < customScroll + fits;
                pb->setVisible (in);
                pb->setEnabled (! customUnlocked);
                if (in) buttons.push_back ({ pb.get(), bw, gapButtons });
                else pb->setBounds ({});
            }
            if (lead.empty()) layoutRow (b, { tabs, buttons }, separators, true);
            else layoutRow (b, { lead, tabs, buttons }, separators, true);
            if (overflow)
            {
                customLock.setVisible (true);
                customLock.setBounds (b.getRight() - 40, b.getY(), 40, b.getHeight());
                if (customUnlocked)
                {
                    const auto first = buttons.front().c->getBounds(), last = buttons.back().c->getBounds();
                    customDrag.setBounds (first.getUnion (last));
                    customDrag.setVisible (true);
                    customDrag.toFront (false);
                }
            }
        }
        else if (lead.empty()) layoutRow (b, { tabs, buttons }, separators, true);
        else layoutRow (b, { lead, tabs, buttons }, separators, true);
        separators.clear(); // no divider lines (Graham: they look like mistakes)
    }

    r.removeFromBottom (kStatusH);
    staff.setBounds (r);
    if (overlay) overlay->setBounds (r);
}

double StaffPaperEditor::writtenTickFromPerformance (int clip, double tick) const
{
    if (clip < 0 || clip >= (int) proc.project.clips.size() || tick < 0) return -1;
    return writtenTick (proc.project.clips[(size_t) clip].score, tick);
}

double StaffPaperEditor::performanceTick (const Score& s, double written)
{
    double acc = 0;
    for (int mi : playbackOrder (s))
    {
        const double start = (double) s.measureStart (mi), cap = (double) s.measureCapacity (mi);
        if (written >= start && written < start + cap) return acc + (written - start);
        acc += cap;
    }
    return std::max (0.0, written);
}

const Score* StaffPaperEditor::trackScore (uint64_t key, int clip) const
{
    const Project* prj = nullptr;
    if (key == proc.scoreUid) prj = &proc.project;
    else if (const auto it = peerProjects.find (key); it != peerProjects.end() && it->second.ok) prj = &it->second.project;
    if (prj == nullptr || prj->clips.empty()) return nullptr;
    return &prj->clips[(size_t) juce::jlimit (0, (int) prj->clips.size() - 1, clip)].score;
}

void StaffPaperEditor::updatePlayheads()
{
    // every track in the view: where its playhead is (playing, or waiting while its own transport is stopped),
    // put into this view's measures
    const auto& target = shownScore();
    const uint64_t viewKey = remote.active ? remote.uid : proc.scoreUid;
    std::vector<StaffView::Playhead> out;
    auto add = [&] (uint64_t key, int playClip, double playTick, double stoppedTick, bool synced, juce::Colour colour) {
        StaffView::Playhead ph;
        ph.key = key;
        ph.colour = colour;
        ph.moving = playTick >= 0;
        ph.draggable = ! synced;
        const double perf = playTick >= 0 ? playTick : stoppedTick;
        int clip = 0, shift = 0;
        if (key == viewKey) clip = remote.active ? remote.clip : proc.project.selectedClip;
        else if (const auto it = shownTracks.find (key); it != shownTracks.end()) { clip = it->second.clip; shift = it->second.shift; }
        else return;
        const auto* sc = key == viewKey ? &target : trackScore (key, clip);
        if (sc == nullptr || perf < 0 || playClip != clip) return;
        const double w = writtenTick (*sc, perf);
        if (w < 0) return;
        const int k = sc->measureAtTick ((Tick) w);
        const int m = k - shift;
        if (m < 0 || m >= target.numMeasures()) return;
        ph.tick = (double) target.measureStart (m) + (w - (double) sc->measureStart (k));
        out.push_back (ph);
    };
    const double own = proc.playheadTick.load(), ownStopped = proc.playheadTickStopped.load();
    const int ownClip = (own >= 0 || ownStopped >= 0) ? proc.playheadClip.load() : -1;
    // each playhead in its track's playhead colour (picked in the settings, else the track's number + 12, as green is to red)
    auto headColour = [this] (uint64_t key) { return NumberedColours::colour (shownColour (key, ColourOf::Playhead)); };
    add (proc.scoreUid, ownClip, own, ownStopped, proc.project.followHostTempo, headColour (proc.scoreUid));
    for (const auto& p : peerList)
        add (p.uid, p.status.playClip, p.status.playTick, p.status.playTickStopped, p.status.synced,
             headColour (p.uid));
    staff.setPlayheads (std::move (out));

    // each track's loop bracket, in this view's measures, in its own colour (six before the track's unless picked)
    std::vector<StaffView::LoopBracket> loops;
    std::vector<StaffView::LoopLane> lanes;
    for (const auto& r : scoreRows())
    {
        int shift = 0;
        const auto* sc = loopScore (r.key, shift);
        if (sc == nullptr || ! sc->loopsShown()) continue; // (the loop button is off: its brackets are hidden)
        const auto colour = NumberedColours::colour (shownColour (r.key, ColourOf::Loop));
        lanes.push_back ({ r.key, target.measureStart (juce::jlimit (0, target.numMeasures(), sc->numMeasures() - shift)), colour });
        for (int i = 0; i < (int) sc->loops.size(); ++i)
        {
            const auto& b = sc->loops[(size_t) i];
            StaffView::LoopBracket l;
            l.key = r.key;
            l.index = i;
            l.from = b.from - shift;
            l.to = b.to - shift;
            if (l.to < 0 || l.from >= target.numMeasures()) continue;
            l.fromTick = l.from < 0 ? 0 : b.fromTick;
            l.toTick = l.to >= target.numMeasures() ? 0 : b.toTick;
            l.from = std::max (0, l.from);
            l.to = std::min (target.numMeasures() - 1, l.to);
            // up to the brackets beside it, and its clip's ends
            if (i > 0)
            {
                auto before = sc->loops[(size_t) i - 1];
                before.to -= shift;
                l.minStart = before.to < 0 ? 0 : target.loopEnd (before);
            }
            l.maxEnd = target.measureStart (juce::jlimit (0, target.numMeasures(), sc->numMeasures() - shift));
            if (i + 1 < (int) sc->loops.size())
            {
                auto after = sc->loops[(size_t) i + 1];
                after.from -= shift;
                if (after.from < target.numMeasures()) l.maxEnd = std::min (l.maxEnd, target.loopStart (after));
            }
            l.on = b.on;
            l.direction = b.direction;
            l.passes = b.mode == Score::BracketMode::Custom ? b.custom.passes : b.passes;
            l.mode = b.mode;
            l.colour = colour;
            loops.push_back (l);
        }
    }
    staff.setLoopLanes (std::move (lanes));
    staff.setLoops (std::move (loops));
}

int StaffPaperEditor::colourNumberOf (uint64_t key) const
{
    if (key == proc.scoreUid) return proc.project.colourNumber > 0 ? proc.project.colourNumber : 1;
    for (const auto& p : peerList)
        if (p.uid == key && NumberedColours::numberOf (p.status.colour) > 0) return NumberedColours::numberOf (p.status.colour);
    return 1;
}

int StaffPaperEditor::pickedColour (uint64_t key, ColourOf what) const
{
    const Project* prj = nullptr;
    if (key == proc.scoreUid) prj = &proc.project;
    else if (const auto it = peerProjects.find (key); it != peerProjects.end() && it->second.ok) prj = &it->second.project;
    switch (what)
    {
        case ColourOf::Track:     return colourNumberOf (key);
        case ColourOf::Selection: return prj != nullptr ? prj->selectNumber : 0;
        case ColourOf::Playhead:  return prj != nullptr ? prj->playheadNumber : 0;
        case ColourOf::Loop:      return prj != nullptr ? prj->loopNumber : 0;
    }
    return 0;
}

int StaffPaperEditor::shownColour (uint64_t key, ColourOf what) const
{
    if (const int n = pickedColour (key, what); n > 0) return n;
    return NumberedColours::wrap (colourNumberOf (key) + (what == ColourOf::Loop ? NumberedColours::loopStep : NumberedColours::opposite));
}

void StaffPaperEditor::pickColour (uint64_t key, ColourOf what, int n)
{
    const bool own = key == proc.scoreUid;
    Project* prj = own ? &proc.project : nullptr;
    if (! own)
        if (const auto it = peerProjects.find (key); it != peerProjects.end() && it->second.ok) prj = &it->second.project;
    if (prj != nullptr)
        switch (what)
        {
            case ColourOf::Track:     prj->colourNumber = n; break;
            case ColourOf::Selection: prj->selectNumber = n; break;
            case ColourOf::Playhead:  prj->playheadNumber = n; break;
            case ColourOf::Loop:      prj->loopNumber = n; break;
        }
    if (own)
    {
        applyTheme();
        edited();
    }
    else
    {
        // another track: sent to it (every window then shows it); shown here at once
        if (what == ColourOf::Track)
            for (auto& p : peerList)
                if (p.uid == key) p.status.colour = NumberedColours::colour (n).getARGB();
        const double code = what == ColourOf::Track ? ClipBus::kSetColour : what == ColourOf::Selection ? ClipBus::kSetSelection
                          : what == ColourOf::Playhead ? ClipBus::kSetPlayheadColour : ClipBus::kSetLoopColour;
        proc.bus.requestSeek (key, code - n);
    }
    refreshColourButton();
    updatePlayheads();
}

std::function<juce::String (int)> StaffPaperEditor::coloursTaken (uint64_t key)
{
    std::vector<std::pair<int, juce::String>> used;
    if (key != proc.scoreUid) used.push_back ({ colourNumberOf (proc.scoreUid), ownLabel() });
    for (const auto& p : proc.bus.peers())
        if (const int n = NumberedColours::numberOf (p.status.colour); n > 0 && p.uid != key) used.push_back ({ n, trackLabel (p.uid, p.status.trackName) });
    return [used] (int n) {
        for (const auto& u : used) if (u.first == n) return u.second;
        return juce::String();
    };
}

const Score* StaffPaperEditor::loopScore (uint64_t key, int& shift) const
{
    shift = 0;
    const uint64_t viewKey = remote.active ? remote.uid : proc.scoreUid;
    if (key == viewKey) return remote.active ? &remote.score : &proc.project.current().score;
    if (const auto it = shownTracks.find (key); it != shownTracks.end())
    {
        shift = it->second.shift;
        return trackScore (key, it->second.clip);
    }
    return nullptr;
}

void StaffPaperEditor::changeLoop (uint64_t key, const std::function<void (Score&)>& change)
{
    const uint64_t viewKey = remote.active ? remote.uid : proc.scoreUid;
    if (key == viewKey)
    {
        // the clip shown: as any edit (another track's goes to it)
        change (shownScore());
        edited();
        return;
    }
    const auto it = shownTracks.find (key);
    if (it == shownTracks.end()) return;
    const int clip = it->second.clip;
    if (key == proc.scoreUid)
    {
        if (clip < 0 || clip >= (int) proc.project.clips.size()) return;
        change (proc.project.clips[(size_t) clip].score);
        proc.projectChanged();
    }
    else
    {
        // another track's clip that its staff shows here: its clip list goes to it
        auto pit = peerProjects.find (key);
        if (pit == peerProjects.end() || ! pit->second.ok || clip < 0 || clip >= (int) pit->second.project.clips.size()) return;
        change (pit->second.project.clips[(size_t) clip].score);
        proc.sendClipList (key, pit->second.project);
    }
    refreshOthers (true);
    refreshToolbar();
}

juce::String StaffPaperEditor::loopHint (StaffView::LoopPart part, const StaffView::LoopBracket* b) const
{
    using Part = StaffView::LoopPart;
    using Mode = Score::BracketMode;
    if (part == Part::Room || b == nullptr) return tipFor ("Drag to draw a loop bracket", Command::LoopNew);
    switch (part)
    {
        case Part::Mode:
        {
            juce::String way = b->mode == Mode::Once ? "Once" : b->mode == Mode::Next ? "Next" : b->mode == Mode::Custom ? "Custom loop"
                               : b->direction == PlayDirection::Backwards ? "Loop backwards" : b->direction == PlayDirection::PingPong ? "Loop ping-pong" : "Loop";
            if (b->mode == Mode::Custom || (b->passes > 0 && b->mode != Mode::Once)) way << " " << passesLabel (b->passes);
            return tipFor ("Play mode: " + way + " (click: next; right-click: menu)", Command::LoopMode);
        }
        case Part::Delete: return tipFor ("Delete loop bracket", Command::LoopDelete);
        case Part::End: return tipFor ("Loop bracket's end: drag to stretch (click: on / off)", Command::LoopSwitch);
        default: return tipFor (juce::String ("Loop bracket ") + (b->on ? "on (click: off" : "off (click: on") + "; drag: move)", Command::LoopSwitch);
    }
}

void StaffPaperEditor::runLoopCommand (Command c)
{
    const uint64_t shown = remote.active ? remote.uid : proc.scoreUid;
    auto say = [this] (const char* what) {
        if (editor) editor->setMessage (what);
        repaint();
    };
    if (c == Command::LoopBrackets) { toggleLoop (shown); return; }
    if (c == Command::LoopNew) { addLoop (shown); return; }
    if (c != Command::LoopSwitch && c != Command::LoopMode && c != Command::LoopPasses && c != Command::LoopDelete) return;

    // the bracket under the mouse (on any track), else the one at the insertion bar or the selection's start, else the only one
    uint64_t key = shown;
    int index = -1, shift = 0;
    if (const auto* l = staff.hoveredLoop()) { key = l->key; index = l->index; }
    const auto* sc = loopScore (key, shift);
    if (sc == nullptr || sc->loops.empty()) { say ("This clip has no loop bracket"); return; }
    if (! sc->loopsOn) { say ("The loop brackets are hidden: show them first"); return; }
    if (index < 0 && editor) index = sc->loopAtTick (editor->selection().active ? editor->selection().start : editor->cursorTick());
    if (index < 0 && sc->loops.size() == 1) index = 0;
    if (index < 0 || index >= (int) sc->loops.size()) { say ("Point at a loop bracket, or put the insertion bar in one"); return; }

    if (c == Command::LoopSwitch) staff.onLoopToggled (key, index);
    else if (c == Command::LoopMode) staff.onLoopMode (key, index);
    else if (c == Command::LoopDelete) staff.onLoopDeleted (key, index);
    else
    {
        using Mode = Score::BracketMode;
        const auto b = sc->loops[(size_t) index];
        if (b.mode == Mode::Once) { say ("This loop bracket plays once: pick another play mode for passes"); return; }
        showPassesWindow (b.mode == Mode::Custom ? b.custom.passes : b.passes, [this, key, id = b.id] (int n) {
            changeLoop (key, [id, n] (Score& s) {
                for (auto& l : s.loops)
                    if (l.id == id) (l.mode == Mode::Custom ? l.custom.passes : l.passes) = n;
            });
        });
    }
}

void StaffPaperEditor::toggleLoop (uint64_t key)
{
    int shift = 0;
    const auto* sc = loopScore (key, shift);
    if (sc == nullptr) return;
    // off: the clip's brackets disappear and none plays; on: they come back as they were (a clip without any gets one)
    if (sc->loops.empty()) { addLoop (key); return; }
    changeLoop (key, [] (Score& s) { s.loopsOn = ! s.loopsOn; });
}

void StaffPaperEditor::addLoop (uint64_t key)
{
    int shift = 0;
    const auto* sc = loopScore (key, shift);
    if (sc == nullptr || sc->numMeasures() == 0) return;
    const bool shown = key == (remote.active ? remote.uid : proc.scoreUid);
    const Tick total = sc->measureStart (sc->numMeasures());
    auto fourMeasures = [&] (Tick t) { return sc->measureStart (std::min (sc->numMeasures(), sc->measureAtTick (t) + 4)); };
    Tick start = 0, end = -1;
    if (shown && editor && editor->selection().active)
    {
        // over the selection (it is on the grid)
        const auto& sel = editor->selection();
        start = sel.start;
        end = std::min (total, sel.end);
    }
    else if (shown && editor)
        start = sc->measureStart (editor->cursor().measure);
    start = juce::jlimit<Tick> (0, std::max<Tick> (0, total - 1), start);
    if (end <= start) end = fourMeasures (start);
    // in the free room from there (brackets sit side by side): after a bracket it starts in, up to the next one
    for (const auto& l : sc->loops)
        if (start >= sc->loopStart (l) && start < sc->loopEnd (l)) start = sc->loopEnd (l);
    if (start >= total)
    {
        // no room there: the first free place in the clip
        start = 0;
        for (const auto& l : sc->loops)
            if (start >= sc->loopStart (l) && start < sc->loopEnd (l)) start = sc->loopEnd (l);
        if (start >= total) return;
        end = fourMeasures (start);
    }
    if (end <= start) end = sc->measureStart (sc->measureAtTick (start) + 1);
    for (const auto& l : sc->loops)
        if (sc->loopStart (l) > start) end = std::min (end, sc->loopStart (l));
    changeLoop (key, [start, end] (Score& s) {
        Score::LoopBracket l;
        s.placeLoop (l, start, end);
        s.loops.push_back (l);
        s.loopsOn = true;
        s.tidyLoops();
    });
}

static juce::String directionName (PlayDirection d)
{
    return d == PlayDirection::Backwards ? "Backwards" : d == PlayDirection::PingPong ? "Ping-pong (forwards, then backwards)" : "Forwards";
}

// where a bracket is: whole measures, or bar.beat positions as in Bitwig (bar.beat.16th when it isn't on a beat)
static juce::String bracketPlace (const Score& sc, int index)
{
    const auto& l = sc.loops[(size_t) index];
    if (l.fromTick == 0 && l.toTick == 0)
        return l.from == l.to ? "measure " + juce::String (l.from + 1) : "measures " + juce::String (l.from + 1) + "-" + juce::String (l.to + 1);
    auto position = [&sc] (Tick t) {
        const int measure = t >= sc.measureStart (sc.numMeasures()) ? sc.numMeasures() : sc.measureAtTick (t);
        const Tick rel = t - sc.measureStart (measure);
        const Tick beat = std::max<Tick> (1, 4 * PPQ / std::max (1, sc.timeSigAt (std::min (measure, sc.numMeasures() - 1)).den));
        juce::String p = juce::String (measure + 1) + "." + juce::String ((int) (rel / beat) + 1);
        if (rel % beat != 0) p << "." << juce::String ((int) (rel % beat / (PPQ / 4)) + 1);
        return p;
    };
    return position (sc.loopStart (l)) + " to " + position (sc.loopEnd (l));
}

void StaffPaperEditor::addBracketItems (juce::PopupMenu& m, uint64_t key, int index)
{
    int shift = 0;
    const auto* sc = loopScore (key, shift);
    if (sc == nullptr || index < 0 || index >= (int) sc->loops.size()) return;
    const auto b = sc->loops[(size_t) index];
    auto change = [this, key, index] (std::function<void (Score::LoopBracket&)> f) {
        changeLoop (key, [index, f] (Score& s) {
            if (index < (int) s.loops.size()) f (s.loops[(size_t) index]);
        });
    };
    m.addItem ("On", true, b.on, [change] { change ([] (Score::LoopBracket& l) { l.on = ! l.on; }); });
    m.addSeparator();
    // how it plays and what comes after, as a clip's play mode
    using Mode = Score::BracketMode;
    using L = Score::LoopBracket;
    if (b.mode == Mode::Custom)
    {
        // its custom loop: direction, passes, and what comes after them
        CustomLoopMenu c;
        c.direction = b.direction;
        c.loop = b.custom;
        c.endless = "Until switched off";
        c.usual = L::kGoOn;
        c.askPasses = [this] (int now, std::function<void (int)> set) { showPassesWindow (now, std::move (set)); };
        c.targets.push_back ({ "On past it", L::kGoOn });
        c.targets.push_back ({ "The next bracket", L::kGoNext });
        c.targets.push_back ({ "Stop", L::kGoStop });
        for (int i = 0; i < (int) sc->loops.size(); ++i)
            c.targets.push_back ({ "The bracket at " + bracketPlace (*sc, i) + (i == index ? " (this one again)" : ""), sc->loops[(size_t) i].id, i == 0 });
        c.change = [change] (CustomLoopMenu::Change f) { change ([f] (L& l) { f (l.direction, l.custom); }); };
        c.addTo (m);
        m.addSeparator();
    }
    auto mode = [&] (const char* name, Mode md, PlayDirection d) {
        m.addItem (name, true, b.mode == md && (md != Mode::Loop || b.direction == d), [change, md, d] { change ([md, d] (L& l) { Score::setLoopMode (l, md, d); }); });
    };
    mode ("Loop", Mode::Loop, PlayDirection::Forward);
    mode ("Loop backwards", Mode::Loop, PlayDirection::Backwards);
    mode ("Loop ping-pong (forwards, then backwards)", Mode::Loop, PlayDirection::PingPong);
    mode ("Once (plays, then stops)", Mode::Once, PlayDirection::Forward);
    mode ("Next (goes on to another bracket)", Mode::Next, PlayDirection::Forward);
    m.addItem ("Custom loop (right-click to set it up)", true, b.mode == Mode::Custom, [change] {
        change ([] (L& l) { if (l.mode != Mode::Custom) Score::setLoopMode (l, Mode::Custom, l.custom.direction); });
    });
    if (b.mode != Mode::Custom)
    {
        const bool next = b.mode == Mode::Next; // (Next with no passes given plays it once)
        m.addSubMenu ("Passes", passesMenu (next ? std::max (1, b.passes) : b.passes, next ? "" : "Until switched off",
                                            [change] (int n) { change ([n] (L& l) { l.passes = n; }); },
                                            [this] (int now, std::function<void (int)> set) { showPassesWindow (now, std::move (set)); }),
                      b.mode != Mode::Once);
    }
    if (b.mode != Mode::Custom)
    {
        // where Next goes each time the bracket is done: 1st time, 2nd time... (as a clip's Go to)
        auto nameOf = [this, key] (int i) {
            int sh = 0;
            const auto* score = loopScore (key, sh);
            return score != nullptr && i < (int) score->loops.size() ? "the bracket at " + bracketPlace (*score, i) : juce::String();
        };
        auto ordinal = [] (int k) {
            const int t = k % 100;
            return juce::String (k) + ((t >= 11 && t <= 13) ? "th" : k % 10 == 1 ? "st" : k % 10 == 2 ? "nd" : k % 10 == 3 ? "rd" : "th");
        };
        auto targetName = [&] (uint32_t to) -> juce::String {
            if (to == L::kGoNext) return "the next bracket";
            if (to == L::kGoOn) return "on past it";
            if (to == L::kGoStop) return "Stop";
            for (int i = 0; i < (int) sc->loops.size(); ++i)
                if (sc->loops[(size_t) i].id == to) return nameOf (i);
            return "on past it (that bracket was deleted)";
        };
        auto choices = [&] (int time) {
            juce::PopupMenu list;
            auto add = [&] (const juce::String& name, uint32_t to) {
                list.addItem (name, true, time < (int) b.goTo.size() && b.goTo[(size_t) time] == to, [change, time, to] {
                    change ([time, to] (L& l) {
                        if (time < (int) l.goTo.size()) l.goTo[(size_t) time] = to;
                        else l.goTo.push_back (to);
                        l.mode = Mode::Next;
                        l.direction = PlayDirection::Forward;
                    });
                });
            };
            for (int i = 0; i < (int) sc->loops.size(); ++i) add (nameOf (i) + (i == index ? " (this one again)" : ""), sc->loops[(size_t) i].id);
            list.addSeparator();
            add ("The next bracket", L::kGoNext);
            add ("On past it", L::kGoOn);
            add ("Stop", L::kGoStop);
            return list;
        };
        juce::PopupMenu go;
        go.addItem ("Always the next bracket", true, b.goTo.empty(), [change] { change ([] (L& l) { l.goTo.clear(); l.mode = Mode::Next; l.direction = PlayDirection::Forward; }); });
        if (! b.goTo.empty()) go.addSeparator();
        for (int t = 0; t < (int) b.goTo.size(); ++t)
        {
            auto sub = choices (t);
            sub.addSeparator();
            sub.addItem ("Remove this one", [change, t] { change ([t] (L& l) { if (t < (int) l.goTo.size()) l.goTo.erase (l.goTo.begin() + t); }); });
            go.addSubMenu (ordinal (t + 1) + " time" + (t > 0 && t + 1 == (int) b.goTo.size() ? " and after" : "") + ":  " + targetName (b.goTo[(size_t) t]), sub);
        }
        go.addSeparator();
        go.addSubMenu ("Add (" + ordinal ((int) b.goTo.size() + 1) + " time)", choices ((int) b.goTo.size()));
        m.addSubMenu ("Go to", go);
    }
    m.addSeparator();
    m.addItem ("Delete loop bracket", [this, key, index] {
        changeLoop (key, [index] (Score& s) {
            if (index < (int) s.loops.size()) s.loops.erase (s.loops.begin() + index);
        });
    });
}

void StaffPaperEditor::addLoopItems (juce::PopupMenu& m, uint64_t key)
{
    int shift = 0;
    const auto* sc = loopScore (key, shift);
    if (sc == nullptr) return;
    m.addItem ("Loop brackets shown", ! sc->loops.empty(), sc->loopsShown(), [this, key] { toggleLoop (key); });
    m.addItem ("New loop bracket", [this, key] { addLoop (key); staff.grabKeyboardFocus(); });
    for (int i = 0; i < (int) sc->loops.size(); ++i)
    {
        const auto& l = sc->loops[(size_t) i];
        juce::PopupMenu sub;
        addBracketItems (sub, key, i);
        m.addSubMenu ("Loop bracket, " + bracketPlace (*sc, i) + (l.on ? "" : " (off)"), sub);
    }
    // the whole clip
    juce::PopupMenu whole;
    for (auto d : { PlayDirection::Forward, PlayDirection::Backwards, PlayDirection::PingPong })
        whole.addItem (directionName (d), true, sc->direction == d, [this, key, d] { changeLoop (key, [d] (Score& s) { s.direction = d; }); });
    m.addSubMenu ("Whole clip plays", whole);
}

void StaffPaperEditor::showLoopMenu (uint64_t key, int index, juce::Rectangle<int> screenArea)
{
    juce::PopupMenu m;
    addBracketItems (m, key, index);
    m.addSeparator();
    m.addItem ("New loop bracket", [this, key] { addLoop (key); staff.grabKeyboardFocus(); });
    juce::PopupMenu::Options o;
    m.showMenuAsync (screenArea.isEmpty() ? o : o.withTargetScreenArea (screenArea));
}

void StaffPaperEditor::showLoopMenu (uint64_t key, juce::Rectangle<int> screenArea)
{
    juce::PopupMenu m;
    addLoopItems (m, key);
    juce::PopupMenu::Options o;
    m.showMenuAsync (screenArea.isEmpty() ? o : o.withTargetScreenArea (screenArea));
}

void StaffPaperEditor::movePlayhead (uint64_t key, double viewTick)
{
    // from this view's measures to that track's clip, then to its performance time
    const auto& target = shownScore();
    const uint64_t viewKey = remote.active ? remote.uid : proc.scoreUid;
    int clip = 0, shift = 0;
    if (key == viewKey) clip = remote.active ? remote.clip : proc.project.selectedClip;
    else if (const auto it = shownTracks.find (key); it != shownTracks.end()) { clip = it->second.clip; shift = it->second.shift; }
    else return;
    const auto* sc = key == viewKey ? &target : trackScore (key, clip);
    if (sc == nullptr || target.numMeasures() == 0) return;
    const int m = target.measureAtTick ((Tick) viewTick);
    const int k = juce::jlimit (0, std::max (0, sc->numMeasures() - 1), m + shift);
    const double w = (double) sc->measureStart (k) + (viewTick - (double) target.measureStart (m));
    const double perf = performanceTick (*sc, w);
    if (key == proc.scoreUid) proc.seekTo (perf);
    else proc.bus.requestSeek (key, perf);
}

double StaffPaperEditor::writtenTick (const Score& s, double tick)
{
    if (tick < 0) return -1;
    double acc = 0;
    for (int mi : playbackOrder (s))
    {
        const double cap = (double) s.measureCapacity (mi);
        if (tick < acc + cap) return (double) s.measureStart (mi) + (tick - acc);
        acc += cap;
    }
    return -1;
}

void StaffPaperEditor::updateHint()
{
    // the tooltip of whatever is under the pointer (or its nearest parent that has one), shown in the hint line
    juce::String h;
    for (auto* c = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse(); c != nullptr && c != this;
         c = c->getParentComponent())
        if (auto* t = dynamic_cast<juce::TooltipClient*> (c))
            if (! (h = t->getTooltip()).isEmpty()) break;
    if (h != hint)
    {
        hint = h;
        repaint (getLocalBounds().removeFromBottom (kStatusH));
    }
}

void StaffPaperEditor::updateTrackStrip()
{
    std::vector<TrackStrip::Item> items;
    const uint64_t current = remote.active ? remote.uid : proc.scoreUid;
    int n = 0;
    for (const auto& row : scoreRows())
    {
        if (row.key != proc.scoreUid && proc.hiddenStaves.count (row.key) > 0) continue;
        TrackStrip::Item it;
        it.key = row.key;
        it.number = juce::String (++n);
        it.name = row.label;
        it.current = row.key == current;
        if (row.key == proc.scoreUid) it.colour = accentColour();
        else
            for (const auto& p : peerList)
                if (p.uid == row.key) it.colour = juce::Colour (p.status.colour != 0 ? p.status.colour : NumberedColours::colour (1).getARGB()).withAlpha (1.0f);
        items.push_back (it);
    }
    tracks.setItems (std::move (items));
}

void StaffPaperEditor::timerCallback()
{
    // buttons that open a window light up while it is open
    commandsButton.setToggleState (dynamic_cast<KeysPanel*> (overlay.get()) != nullptr, juce::dontSendNotification);
    settingsButton.setToggleState (dynamic_cast<SettingsPanel*> (overlay.get()) != nullptr, juce::dontSendNotification);
    // another instance changed the palette buttons: follow it
    {
        const auto f = buttonsFile();
        const juce::int64 t = f.existsAsFile() ? f.getLastModificationTime().toMilliseconds() : 0;
        if (t != buttonsFileTime)
        {
            loadButtonChoices();
            rebuildTabs();
            showPalette (paletteForTool (openPalette) ? openPalette : firstPaletteFor (proc.tool));
        }
    }
    updateHint();
    updateTrackStrip();
    // our clips took Bitwig's time signature (the processor follows it, also while this window is closed)
    if (proc.meterChanged.exchange (false) && ! remote.active)
    {
        clips.repaint();
        staff.repaint();
    }
    if (proc.colourChanged) { proc.colourChanged = false; applyTheme(); }
    if (proc.syncChanged.exchange (false)) refreshToolbar(); // another window changed our sync or settings
    if (remote.active && timerTicks % 6 == 0) refreshToolbar(); // the other track's sync can change too
    // the tempo of the track shown: Bitwig's while it is synced, else its own
    if (! tempoSlider.isMouseButtonDown())
    {
        const uint64_t shownUid = remote.active ? remote.uid : proc.scoreUid;
        const double bpm = trackSynced (shownUid) ? proc.hostTempo.load() : shownSettings().tempo;
        if (std::abs (tempoSlider.getValue() - bpm) > 0.05) tempoSlider.setValue (bpm, juce::dontSendNotification);
    }

    const int pc = proc.playheadClip.load();
    const double t = proc.playheadTick.load();
    if (++timerTicks % 3 == 0) refreshPeers();
    if (remote.pending) sendRemote(); // also after leaving the other track, until it arrives
    updatePlayheads();
    double progress = 0;
    const int playingClip = proc.playingClip.load();
    if (playingClip >= 0 && playingClip < (int) proc.project.clips.size() && pc == playingClip && t >= 0)
    {
        const auto& sc = proc.project.clips[(size_t) playingClip].score;
        double len = 0;
        for (int mi : playbackOrder (sc)) len += (double) sc.measureCapacity (mi);
        progress = len > 0 ? t / len : 0;
    }
    updateClipStrip();
    if (timerTicks % 3 == 0) refreshColourButton(); // the track shown may be another one, whose colour can change
    if (clips.showingForeign())
    {
        // the edited track's own launcher state
        for (const auto& p : peerList)
            if (p.uid == remote.uid)
            {
                double prog = 0;
                const auto it = peerProjects.find (p.uid);
                const int lc = p.status.launchedClip;
                if (it != peerProjects.end() && lc >= 0 && lc < (int) it->second.project.clips.size() && p.status.playClip == lc && p.status.playTick >= 0)
                {
                    const auto& sc = it->second.project.clips[(size_t) lc].score;
                    double len = 0;
                    for (int mi : playbackOrder (sc)) len += (double) sc.measureCapacity (mi);
                    prog = len > 0 ? p.status.playTick / len : 0;
                }
                clips.setStatus (lc, p.status.queuedClip, p.status.running, prog);
                if (p.status.queuedClip >= 0) clips.repaint(); // blink
            }
    }
    else
    {
        clips.setStatus (playingClip, proc.queuedClip.load(), proc.hostPlaying.load(), progress);
        if (proc.queuedClip.load() >= 0) clips.repaint(); // blink
    }

    static int tick = 0;
    if (++tick % 10 == 0) repaint (getLocalBounds().removeFromBottom (kStatusH));
}

// --------------------------------------------------------------------------- the full score

Score& StaffPaperEditor::shownScore()
{
    return remote.active ? remote.score : proc.project.current().score;
}

juce::String StaffPaperEditor::ownLabel() const
{
    return trackLabel (proc.scoreUid, proc.trackName);
}

int StaffPaperEditor::shownClipOf (const Project& p, const ClipBus::Status& st)
{
    // the clip that is playing, else the one that follows the song, else the one open in its window
    const int n = (int) p.clips.size();
    if (st.playTick >= 0 && st.playClip >= 0 && st.playClip < n) return st.playClip;
    if (p.songClip >= 0 && p.songClip < n) return p.songClip;
    return juce::jlimit (0, std::max (0, n - 1), p.selectedClip);
}

void StaffPaperEditor::refreshPeers()
{
    peerList = proc.bus.peers();
    std::set<uint64_t> live;
    for (const auto& p : peerList)
    {
        live.insert (p.uid);
        auto& pp = peerProjects[p.uid];
        if (pp.ok && pp.gen == p.gen) continue;
        uint32_t gen = 0;
        std::string text;
        if (proc.bus.readProject (p.uid, gen, text))
        {
            Project prj;
            if (Project::fromText (text, prj))
            {
                pp.project = std::move (prj);
                pp.ok = true;
                pp.gen = gen;
            }
        }
    }
    for (auto it = peerProjects.begin(); it != peerProjects.end();)
        it = live.count (it->first) ? std::next (it) : peerProjects.erase (it);

    if (remote.pending && ! live.count (remote.uid)) remote.pending = false;
    if (remote.active)
    {
        const auto it = peerProjects.find (remote.uid);
        if (it == peerProjects.end())
        {
            editOwnTrack(); // that track's plug-in went away
            lastCommand = "The other track closed";
            return;
        }
        // its own window (or a third one) changed the clip: take the new version,
        // but not while our latest edit may still be on its way
        auto& pp = it->second;
        const bool settled = ! remote.pending && ClipBus::nowMs() - remote.lastSend > 500;
        if (pp.ok && pp.gen != remote.seenGen && settled)
        {
            remote.seenGen = pp.gen;
            if (remote.clip < (int) pp.project.clips.size())
            {
                const auto theirs = scoreToText (pp.project.clips[(size_t) remote.clip].score);
                if (theirs != remote.sent && theirs != scoreToText (remote.score))
                {
                    Score sc;
                    if (scoreFromText (theirs, sc))
                    {
                        remote.score = std::move (sc);
                        remote.sent = theirs;
                        bindEditor();
                        refreshToolbar();
                    }
                }
            }
        }
    }
    refreshOthers();
}

void StaffPaperEditor::updateClipStrip()
{
    // the clip launcher shows the clips of the track being edited here
    const PeerProject* pp = nullptr;
    juce::Colour colour;
    if (remote.active)
        if (const auto it = peerProjects.find (remote.uid); it != peerProjects.end() && it->second.ok && ! it->second.project.clips.empty())
        {
            pp = &it->second;
            colour = NumberedColours::colour (1);
            for (const auto& p : peerList)
                if (p.uid == remote.uid && p.status.colour != 0) colour = juce::Colour (p.status.colour).withAlpha (1.0f);
        }
    const uint64_t uid = pp != nullptr ? remote.uid : 0;
    const uint32_t gen = pp != nullptr ? pp->gen : 0;
    const int clip = pp != nullptr ? remote.clip : -1;
    if (uid == stripUid && gen == stripGen && clip == stripClip && colour == stripColour) return;
    stripUid = uid; stripGen = gen; stripClip = clip; stripColour = colour;
    clips.showForeign (pp != nullptr ? &pp->project : nullptr, clip, colour);
}

void StaffPaperEditor::refreshOthers (bool force)
{
    auto& target = shownScore();
    // song clips line up by where they sit in Bitwig's timeline
    const Project* targetPrj = &proc.project;
    int targetClip = proc.project.selectedClip;
    int64_t targetRank = displayRank (proc.scoreUid, proc.scoreRank);
    if (remote.active)
    {
        const auto it = peerProjects.find (remote.uid);
        targetPrj = it != peerProjects.end() && it->second.ok ? &it->second.project : nullptr;
        targetClip = remote.clip;
        for (const auto& p : peerList)
            if (p.uid == remote.uid) targetRank = displayRank (p.uid, p.rank);
    }
    const bool targetIsSong = targetPrj != nullptr && targetPrj->songClip == targetClip;
    const double targetOffset = targetPrj != nullptr ? targetPrj->offsetBars : 0.0;

    struct Source
    {
        uint64_t key;
        juce::String label;
        int64_t rank;
        const Project* prj;
        int clip;
        juce::int64 version;
        uint32_t colour = 0;
    };
    std::vector<Source> sources;
    if (remote.active && ! proc.project.clips.empty())
        sources.push_back ({ proc.scoreUid, ownLabel(), displayRank (proc.scoreUid, proc.scoreRank), &proc.project, proc.project.selectedClip,
                             juce::String (scoreToText (proc.project.current().score)).hashCode64(), accentColour().getARGB() });
    for (const auto& p : peerList)
    {
        if (remote.active && p.uid == remote.uid) continue;
        if (proc.hiddenStaves.count (p.uid)) continue;
        const auto it = peerProjects.find (p.uid);
        if (it == peerProjects.end() || ! it->second.ok || it->second.project.clips.empty()) continue;
        sources.push_back ({ p.uid, trackLabel (p.uid, p.status.trackName), displayRank (p.uid, p.rank), &it->second.project, shownClipOf (it->second.project, p.status),
                             (juce::int64) it->second.gen, p.status.colour });
    }

    // every track shows in its own numbered colour (instances never share one)
    for (auto& src : sources)
        src.colour = (src.colour != 0 ? juce::Colour (src.colour) : NumberedColours::colour (1)).withAlpha (1.0f).getARGB();
    shownTracks.clear();
    for (const auto& src : sources)
    {
        int shift = 0;
        if (targetIsSong && src.prj->songClip == src.clip) shift = (int) std::lround (targetOffset - src.prj->offsetBars);
        shownTracks[src.key] = { src.clip, shift, juce::Colour (src.colour) };
    }

    juce::String sig;
    sig << target.numMeasures() << "|" << (juce::int64) editorUid << "|" << targetClip << "|" << (juce::int64) targetRank << "|"
        << ownLabel() << "|" << (targetIsSong ? 1 : 0) << "|" << targetOffset;
    for (const auto& src : sources)
        sig << ";" << (juce::int64) src.key << "," << src.label << "," << (juce::int64) src.rank << "," << src.clip << "," << src.version << "," << (juce::int64) src.colour;
    if (! force && sig == othersSignature) return;
    othersSignature = sig;

    std::vector<StaffView::OtherStaves> out;
    const int n = target.numMeasures();
    for (const auto& src : sources)
    {
        const auto& sc = src.prj->clips[(size_t) juce::jlimit (0, (int) src.prj->clips.size() - 1, src.clip)].score;
        int shift = 0; // their measure for our measure m is m + shift
        if (targetIsSong && src.prj->songClip == src.clip) shift = (int) std::lround (targetOffset - src.prj->offsetBars);
        StaffView::OtherStaves o;
        o.key = src.key;
        o.label = src.label.isNotEmpty() ? src.label : juce::String ("Track");
        o.rank = src.rank;
        o.colour = juce::Colour (src.colour);
        for (int s = 0; s < (int) sc.staves.size(); ++s)
        {
            Staff st;
            st.midiChannel = sc.staves[(size_t) s].midiChannel;
            st.clef = sc.numMeasures() > 0 ? sc.clefAt (s, juce::jlimit (0, sc.numMeasures() - 1, shift)) : sc.staves[(size_t) s].clef;
            st.measures.resize ((size_t) n);
            for (int m = 0; m < n; ++m)
            {
                const int k = m + shift;
                if (k >= 0 && k < sc.numMeasures()) st.measures[(size_t) m] = sc.staves[(size_t) s].measures[(size_t) k];
            }
            if (! st.measures.empty()) st.measures.front().clefChange.reset();
            o.staves.push_back (std::move (st));
        }
        out.push_back (std::move (o));
    }
    staff.setOthers (std::move (out), remote.active ? remote.uid : proc.scoreUid, remote.active ? remote.label : ownLabel(), targetRank);
    scoreButton.setText (peerList.empty() ? juce::String() : juce::String ((int) peerList.size() + 1));
}

void StaffPaperEditor::editTrack (uint64_t uid, int clip)
{
    const auto it = peerProjects.find (uid);
    if (it == peerProjects.end() || ! it->second.ok) return;
    const auto& prj = it->second.project;
    if (clip < 0 || clip >= (int) prj.clips.size()) return;
    if (remote.pending) sendRemote();
    remote.active = true;
    remote.uid = uid;
    remote.clip = clip;
    remote.score = prj.clips[(size_t) clip].score;
    remote.sent = scoreToText (remote.score);
    remote.pending = false;
    remote.seenGen = it->second.gen;
    remote.clipName = juce::String (prj.clips[(size_t) clip].name);
    remote.label = "Track";
    for (const auto& p : peerList)
        if (p.uid == uid) remote.label = trackLabel (p.uid, p.status.trackName);
    bindEditor();
    updateClipStrip();
    refreshToolbar();
    staff.grabKeyboardFocus();
}

void StaffPaperEditor::setTool (int tool)
{
    // Entry and Staff work at the insertion bar in the entry frame; Select works on a selection without it
    proc.tool = juce::jlimit (0, 1, tool);
    if (customShown) { customShown = false; showPalette (lastPalette[(size_t) proc.tool] >= 0 && lastPalette[(size_t) proc.tool] < fixedPalettes ? lastPalette[(size_t) proc.tool] : firstPaletteFor (proc.tool)); }
    const bool select = proc.tool == 1;
    staff.setTool (select ? StaffView::Tool::Select : StaffView::Tool::Entry);
    if (editor && editor->frameActive() == select) editor->setFrameActive (! select);
    refreshToolbar(); // also sets the tool buttons
    staff.grabKeyboardFocus();
}

void StaffPaperEditor::moveToNextTrack (bool up)
{
    if (! editor) return;
    // the tracks in score order (top first), hidden ones left out
    struct T { uint64_t uid; int64_t rank; };
    std::vector<T> order { { proc.scoreUid, displayRank (proc.scoreUid, proc.scoreRank) } };
    for (const auto& p : peerList)
    {
        if (proc.hiddenStaves.count (p.uid)) continue;
        const auto it = peerProjects.find (p.uid);
        if (it == peerProjects.end() || ! it->second.ok || it->second.project.clips.empty()) continue;
        order.push_back ({ p.uid, displayRank (p.uid, p.rank) });
    }
    std::stable_sort (order.begin(), order.end(), [] (const T& a, const T& b) { return a.rank < b.rank; });
    const uint64_t now = remote.active ? remote.uid : proc.scoreUid;
    int at = -1;
    for (int i = 0; i < (int) order.size(); ++i)
        if (order[(size_t) i].uid == now) at = i;
    const int to = at + (up ? -1 : 1);
    if (at < 0 || to < 0 || to >= (int) order.size()) return; // the top or bottom of the score

    const auto from = editor->cursor();
    const int fromMiddle = staffpaper::clefMiddleLine (shownScore().clefAtEntry (from.staff, from.measure, from.entry, from.layer));
    const uint64_t uid = order[(size_t) to].uid;
    if (uid == proc.scoreUid) editOwnTrack();
    else
        for (const auto& p : peerList)
            if (p.uid == uid) editTrack (uid, shownClipOf (peerProjects[uid].project, p.status));
    if (! editor) return;
    // arrive on the nearest staff (its bottom one going up, its top one going down), same measure and place on the staff
    const auto& sc = shownScore();
    staffpaper::Cursor c;
    c.staff = up ? (int) sc.staves.size() - 1 : 0;
    c.measure = from.measure; // setCursor keeps it inside the score
    c.layer = 0;
    c.entry = 0;
    c.dia = from.dia - fromMiddle + staffpaper::clefMiddleLine (sc.clefAtEntry (c.staff, c.measure, 0, 0));
    editor->setCursor (c);
    staff.repaint();
    refreshToolbar();
}

std::optional<uint64_t> StaffPaperEditor::neighbourTrack (bool up) const
{
    // the next visible track in score order (top first), past this one's top or bottom staff
    struct T { uint64_t uid; int64_t rank; };
    std::vector<T> order { { proc.scoreUid, displayRank (proc.scoreUid, proc.scoreRank) } };
    for (const auto& p : peerList)
    {
        if (proc.hiddenStaves.count (p.uid)) continue;
        const auto it = peerProjects.find (p.uid);
        if (it == peerProjects.end() || ! it->second.ok || it->second.project.clips.empty()) continue;
        order.push_back ({ p.uid, displayRank (p.uid, p.rank) });
    }
    std::stable_sort (order.begin(), order.end(), [] (const T& a, const T& b) { return a.rank < b.rank; });
    const uint64_t now = remote.active ? remote.uid : proc.scoreUid;
    for (int i = 0; i < (int) order.size(); ++i)
        if (order[(size_t) i].uid == now)
        {
            const int to = i + (up ? -1 : 1);
            if (to < 0 || to >= (int) order.size()) return std::nullopt;
            return order[(size_t) to].uid;
        }
    return std::nullopt;
}

void StaffPaperEditor::moveNotesToNextTrack (bool up)
{
    // "move to the staff above / below" past this track's own staves: the notes go into the next track's clip
    if (! editor) return;
    const auto& view = shownScore();
    const int last = (int) view.staves.size() - 1;
    const auto& sel = editor->selection();
    const bool atEdge = sel.active ? (up ? sel.staffFrom == 0 : sel.staffTo == last)
                                   : (up ? editor->cursor().staff == 0 : editor->cursor().staff == last);
    if (! atEdge) return;
    const auto to = neighbourTrack (up);
    if (! to) return;
    const uint64_t uid = *to;
    const bool own = uid == proc.scoreUid;
    int clip = own ? proc.project.selectedClip : 0, shift = 0;
    if (const auto it = shownTracks.find (uid); it != shownTracks.end()) { clip = it->second.clip; shift = it->second.shift; }
    else if (! own)
        for (const auto& p : peerList)
            if (p.uid == uid) clip = shownClipOf (peerProjects[uid].project, p.status);

    Score target;
    if (own)
    {
        if (clip < 0 || clip >= (int) proc.project.clips.size()) return;
        target = proc.project.clips[(size_t) clip].score;
    }
    else
    {
        auto& prj = peerProjects[uid].project;
        if (clip < 0 || clip >= (int) prj.clips.size()) return;
        target = prj.clips[(size_t) clip].score;
    }

    auto music = editor->liftNotes();
    if (music.empty()) return;
    for (auto& x : music) x.measure = std::max (0, x.measure + shift); // their measure = ours + shift
    Editor drop (target);
    drop.dropNotes (up ? (int) target.staves.size() - 1 : 0, music);

    if (own)
    {
        proc.project.clips[(size_t) clip].score = target;
        proc.projectChanged();
    }
    else
    {
        peerProjects[uid].project.clips[(size_t) clip].score = target; // shown at once; the owner gets it too
        proc.bus.sendEdit (uid, clip, scoreToText (target));
    }
    editor->setMessage (up ? "Moved to the track above" : "Moved to the track below");
    edited();
    staff.markSpacingDirty();
    // carry on in that track, as Shift+Up / Down does
    editor->clearSelection();
    moveToNextTrack (up);
    refreshOthers (true);
}

void StaffPaperEditor::editOwnTrack()
{
    if (! remote.active) return;
    if (remote.pending) sendRemote();
    remote.active = false;
    bindEditor();
    updateClipStrip();
    refreshToolbar();
    staff.grabKeyboardFocus();
}

void StaffPaperEditor::sendRemote()
{
    const auto text = scoreToText (remote.score);
    if (text == remote.sent)
    {
        remote.pending = false;
        return;
    }
    if (proc.sendingClipsTo (remote.uid)) return; // its new clip list goes first, so the clip numbers agree
    if (proc.bus.sendEdit (remote.uid, remote.clip, text))
    {
        remote.sent = text;
        remote.pending = false;
        remote.lastSend = ClipBus::nowMs();
    }
}

std::vector<StaffPaperEditor::Row> StaffPaperEditor::scoreRows() const
{
    std::vector<Row> rows;
    rows.push_back ({ proc.scoreUid, ownLabel(), displayRank (proc.scoreUid, proc.scoreRank) });
    for (const auto& p : peerList)
        rows.push_back ({ p.uid, trackLabel (p.uid, p.status.trackName), displayRank (p.uid, p.rank) });
    std::stable_sort (rows.begin(), rows.end(), [] (const Row& a, const Row& b) { return a.rank < b.rank; });
    return rows;
}

int64_t StaffPaperEditor::displayRank (uint64_t key, int64_t rank) const
{
    // this window's own order first; tracks it hasn't placed yet follow in track order
    const auto& order = proc.staffOrder;
    for (size_t i = 0; i < order.size(); ++i)
        if (order[i] == key) return (int64_t) i;
    return order.empty() ? rank : ((int64_t) 1 << 40) + rank;
}

juce::String StaffPaperEditor::trackLabel (uint64_t key, const juce::String& name) const
{
    if (name.trim().isNotEmpty()) return name.trim();
    // no name from the DAW: "Track n" by track order (the order the tracks were added)
    std::vector<std::pair<int64_t, uint64_t>> all { { proc.scoreRank, proc.scoreUid } };
    for (const auto& p : peerList) all.push_back ({ p.rank, p.uid });
    std::stable_sort (all.begin(), all.end());
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].second == key) return "Track " + juce::String ((int) i + 1);
    return "Track";
}

void StaffPaperEditor::moveStaff (uint64_t key, int dir)
{
    // this window's order only; the other windows keep theirs
    const auto rows = scoreRows();
    std::vector<uint64_t> order;
    for (const auto& r : rows) order.push_back (r.key);
    // step over hidden staves, so a move is always visible
    int i = -1;
    for (int k = 0; k < (int) order.size(); ++k)
        if (order[(size_t) k] == key) i = k;
    if (i < 0) return;
    int j = i + dir;
    while (j >= 0 && j < (int) order.size() && proc.hiddenStaves.count (order[(size_t) j])) j += dir;
    if (j < 0 || j >= (int) order.size()) return;
    std::swap (order[(size_t) i], order[(size_t) j]);
    proc.setStaffOrder (order);
    refreshOthers (true);
}

void StaffPaperEditor::resetStaffOrder()
{
    proc.setStaffOrder ({});
    refreshOthers (true);
}

void StaffPaperEditor::showStaffMenu (uint64_t key, juce::Rectangle<int> area)
{
    const bool own = key == proc.scoreUid;
    const bool shownHere = remote.active ? key == remote.uid : own; // the staff being edited
    juce::PopupMenu m;
    if (! shownHere) m.addItem (1, own ? "Edit this track here" : "Edit this track's clip here");
    m.addItem (2, "Move up");
    m.addItem (3, "Move down");
    if (! own && ! shownHere) m.addItem (4, "Hide this staff");
    m.addItem (5, "Colour...");
    const bool synced = trackSynced (key);
    m.addItem (6, "Follow Bitwig's transport and tempo", true, synced);
    // a leader track: this one takes its tempo and starts and stops with it, apart from Bitwig (its meter stays its own)
    juce::PopupMenu follow;
    const uint64_t leader = leaderOf (key);
    follow.addItem (100, "No track (on its own)", true, leader == 0);
    std::vector<uint64_t> leaders;
    for (const auto& r : scoreRows())
    {
        if (r.key == key) continue;
        const bool circle = wouldCircle (key, r.key);
        leaders.push_back (r.key);
        follow.addItem (100 + (int) leaders.size(), r.label + (circle ? " (it follows this one)" : ""), ! circle, leader == r.key);
    }
    m.addSubMenu ("Follow track (tempo, play and stop)", follow);
    addLoopItems (m, key);
    juce::Component::SafePointer<StaffPaperEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (staff.localAreaToGlobal (area)), [safe, key, own, area, leaders] (int r) {
        if (! safe) return;
        if (r >= 100 && r <= 100 + (int) leaders.size())
        {
            safe->setLeader (key, r == 100 ? 0 : leaders[(size_t) (r - 101)]);
            safe->refreshToolbar();
            safe->staff.grabKeyboardFocus();
            return;
        }
        if (r == 1)
        {
            if (own) safe->editOwnTrack();
            else if (safe->staff.onOtherClicked) safe->staff.onOtherClicked (key);
        }
        if (r == 2 || r == 3) safe->moveStaff (key, r == 2 ? -1 : 1);
        if (r == 5) { safe->showColourMenu (key, safe->staff.localAreaToGlobal (area)); return; }
        if (r == 6) { safe->setTrackSynced (key, ! safe->trackSynced (key)); safe->refreshToolbar(); }
        if (r == 4)
        {
            safe->proc.setStaffHidden (key, true);
            safe->refreshOthers (true);
        }
        safe->staff.grabKeyboardFocus();
    });
}

void StaffPaperEditor::showTracksMenu()
{
    // every track with this plug-in: show or hide it here, move it up or down here
    refreshPeers();
    juce::PopupMenu m;
    m.addSectionHeader ("Staves in this window (top to bottom)");
    const auto rows = scoreRows();
    for (int i = 0; i < (int) rows.size(); ++i)
    {
        const auto& r = rows[(size_t) i];
        const bool own = r.key == proc.scoreUid;
        const bool editing = remote.active && r.key == remote.uid;
        const bool shown = own || editing || ! proc.hiddenStaves.count (r.key);
        juce::PopupMenu sub;
        sub.addItem (100 + i, shown ? "Hide here" : "Show here", ! own && ! editing);
        sub.addItem (200 + i, "Move up", i > 0);
        sub.addItem (300 + i, "Move down", i + 1 < (int) rows.size());
        m.addSubMenu (r.label + (own ? "  (this track)" : editing ? "  (editing)" : "") + (shown ? "" : "  (hidden)"), sub, true, nullptr, shown);
    }
    if (rows.size() <= 1)
        m.addItem (-1, "No other track has this plug-in yet", false, false);
    else
    {
        m.addSeparator();
        m.addItem (1000, "Show all", ! proc.hiddenStaves.empty());
        m.addItem (1001, "Back to track order", ! proc.staffOrder.empty());
    }
    std::vector<uint64_t> keys;
    for (const auto& r : rows) keys.push_back (r.key);
    juce::Component::SafePointer<StaffPaperEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&scoreButton), [safe, keys] (int r) {
        if (! safe) return;
        auto& p = safe->proc;
        const int n = (int) keys.size();
        if (r >= 100 && r < 100 + n)
        {
            const auto k = keys[(size_t) (r - 100)];
            p.setStaffHidden (k, ! p.hiddenStaves.count (k));
        }
        if (r >= 200 && r < 200 + n) safe->moveStaff (keys[(size_t) (r - 200)], -1);
        if (r >= 300 && r < 300 + n) safe->moveStaff (keys[(size_t) (r - 300)], 1);
        if (r == 1000)
            for (auto k : std::set<uint64_t> (p.hiddenStaves)) p.setStaffHidden (k, false);
        if (r == 1001) safe->resetStaffOrder();
        safe->refreshOthers (true);
        safe->staff.grabKeyboardFocus();
    });
}

// --------------------------------------------------------------------------- export

void StaffPaperEditor::exportMusicXml()
{
    // the clip shown, of whichever track
    const auto prj = shownProject();
    const int shown = juce::jlimit (0, juce::jmax (0, (int) prj.clips.size() - 1), shownClip());
    if (prj.clips.empty()) return;
    const auto clip = prj.clips[(size_t) shown];
    auto name = juce::File::createLegalFileName (juce::String (clip.name));
    if (name.isEmpty()) name = "Clip";
    const auto start = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (name + (exportAsMxl ? ".mxl" : ".musicxml"));
    chooser = std::make_unique<juce::FileChooser> ("Export MusicXML", start, exportAsMxl ? "*.mxl" : "*.musicxml;*.xml");
    juce::Component::SafePointer<StaffPaperEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe, c = clip] (const juce::FileChooser& fc) {
                              if (! safe) return;
                              auto f = fc.getResult();
                              if (f == juce::File()) return;
                              if (! f.hasFileExtension ("musicxml;mxl;xml")) f = f.withFileExtension ("musicxml");
                              const auto xml = toMusicXml (c.score, c.name, PLUGIN_DISPLAY_NAME);
                              bool ok = false;
                              if (f.hasFileExtension ("mxl"))
                              {
                                  // compressed MusicXML: a zip with the score and a container file
                                  juce::ZipFile::Builder zip;
                                  const auto now = juce::Time::getCurrentTime();
                                  zip.addEntry (new juce::MemoryInputStream (juce::MemoryBlock ("application/vnd.recordare.musicxml", 34), false), 0, "mimetype", now);
                                  zip.addEntry (new juce::MemoryInputStream (juce::MemoryBlock (musicXmlContainer ("score.musicxml").data(), musicXmlContainer ("score.musicxml").size()), false),
                                                9, "META-INF/container.xml", now);
                                  zip.addEntry (new juce::MemoryInputStream (juce::MemoryBlock (xml.data(), xml.size()), false), 9, "score.musicxml", now);
                                  f.deleteFile();
                                  juce::FileOutputStream os (f);
                                  ok = os.openedOk() && zip.writeToStream (os, nullptr);
                              }
                              else
                                  ok = f.replaceWithText (juce::String::fromUTF8 (xml.data(), (int) xml.size()));
                              safe->lastKey.clear();
                              safe->lastCommand.clear();
                              safe->repaint();
                              juce::AlertWindow::showMessageBoxAsync (ok ? juce::MessageBoxIconType::NoIcon : juce::MessageBoxIconType::WarningIcon,
                                                                     ok ? "Exported" : "Export failed",
                                                                     ok ? "Saved " + f.getFullPathName() : "Could not write " + f.getFullPathName());
                          });
}

// --------------------------------------------------------------------------- MIDI drag out

staffpaper::Project StaffPaperEditor::shownProject() const
{
    if (remote.active)
        if (const auto it = peerProjects.find (remote.uid); it != peerProjects.end() && it->second.ok)
        {
            auto p = it->second.project;
            if (remote.clip >= 0 && remote.clip < (int) p.clips.size()) p.clips[(size_t) remote.clip].score = remote.score;
            return p;
        }
    return proc.project;
}

int StaffPaperEditor::shownClip() const { return remote.active ? remote.clip : proc.project.selectedClip; }

juce::File StaffPaperEditor::writeMidiFile (int clipIndex)
{
    // what the plug-in plays when this clip is launched: a Next clip goes on through its route (Go to passes
    // and Next clips) until a clip stops or loops; repeats and endings in the music are written out too
    const auto prj = shownProject();
    if (clipIndex < 0 || clipIndex >= (int) prj.clips.size()) return {};
    const auto& clip = prj.clips[(size_t) clipIndex];
    const auto route = clip.goesOn() ? prj.route (clipIndex) : std::vector<int> { clipIndex };
    juce::MidiMessageSequence track;
    track.addEvent (juce::MidiMessage::textMetaEvent (3, juce::String (clip.name)), 0);
    track.addEvent (juce::MidiMessage::tempoMetaEvent ((int) (60000000.0 / std::max (1.0, proc.hostTempo.load()))), 0);
    double offset = 0;
    TimeSig meter { 0, 0, {} };
    int key = 1000;
    // a custom loop's passes are written out (ping-pong: each way is a pass)
    std::vector<Score> played;
    for (const int ci : route)
    {
        const auto& c = prj.clips[(size_t) ci];
        int passes = std::max (1, c.passes());
        const bool both = c.score.direction == PlayDirection::PingPong;
        if (both && c.mode != PlayMode::Custom) passes = 2;
        for (int p = 0; p < passes; p += both ? 2 : 1)
        {
            played.push_back (c.score);
            if (both && p + 1 == passes && c.mode == PlayMode::Custom && c.custom.passes > 0) played.back().direction = PlayDirection::Forward;
        }
    }
    for (const auto& sc : played)
    {
        const auto seq = performedSequence (sc); // loop brackets written out, the clip's direction applied
        // meter and key in the played order (a jump back can return to an earlier one); only changes are written
        const auto order = playbackOrder (sc);
        double at = offset;
        for (const int m : order)
        {
            auto mMeter = sc.timeSig;
            int mKey = sc.keyFifths;
            for (int j = 0; j <= m; ++j)
            {
                const auto& mj = sc.measures[(size_t) j];
                if (mj.timeSig) mMeter = *mj.timeSig;
                if (mj.keyFifths) mKey = *mj.keyFifths;
            }
            if (mMeter.num != meter.num || mMeter.den != meter.den)
                track.addEvent (juce::MidiMessage::timeSignatureMetaEvent (mMeter.num, mMeter.den), at);
            if (mKey != key) track.addEvent (juce::MidiMessage::keySignatureMetaEvent (mKey, false), at);
            meter = mMeter;
            key = mKey;
            at += (double) sc.measureCapacity (m);
        }
        for (const auto& e : seq.events)
        {
            track.addEvent (juce::MidiMessage::noteOn (e.channel, e.note, (juce::uint8) e.velocity), offset + (double) e.start);
            track.addEvent (juce::MidiMessage::noteOff (e.channel, e.note), offset + (double) (e.start + e.length));
        }
        offset += (double) seq.length;
    }
    track.addEvent (juce::MidiMessage::endOfTrack(), offset);
    track.updateMatchedPairs();
    juce::MidiFile mf;
    mf.setTicksPerQuarterNote ((int) PPQ);
    mf.addTrack (track);

    auto name = juce::File::createLegalFileName (juce::String (clip.name));
    if (name.isEmpty()) name = "Clip";
    auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (PLUGIN_DISPLAY_NAME).getChildFile (name + ".mid");
    f.getParentDirectory().createDirectory();
    f.deleteFile();
    juce::FileOutputStream os (f);
    if (os.openedOk()) mf.writeTo (os);
    return f;
}

void StaffPaperEditor::startMidiDrag (int clipIndex)
{
    const auto f = writeMidiFile (clipIndex);
    if (! f.existsAsFile()) return;
    juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
}

// ---------------------------------------------------------------- MIDI files in

static bool isMidiFileName (const juce::String& path)
{
    return path.endsWithIgnoreCase (".mid") || path.endsWithIgnoreCase (".midi") || path.endsWithIgnoreCase (".smf");
}

static bool isMusicXmlFileName (const juce::String& path)
{
    return path.endsWithIgnoreCase (".musicxml") || path.endsWithIgnoreCase (".mxl") || path.endsWithIgnoreCase (".xml");
}

bool StaffPaperEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (isMidiFileName (f) || isMusicXmlFileName (f)) return true;
    return false;
}

void StaffPaperEditor::fileDragEnter (const juce::StringArray&, int, int)
{
    dropHover = true;
    repaint();
}

void StaffPaperEditor::fileDragExit (const juce::StringArray&)
{
    dropHover = false;
    repaint();
}

void StaffPaperEditor::paintOverChildren (juce::Graphics& g)
{
    if (! dropHover) return;
    const auto& p = look.palette();
    auto r = getLocalBounds().toFloat().reduced (6.0f);
    g.setColour (p.page.withAlpha (0.72f));
    g.fillRoundedRectangle (r, 10.0f);
    g.setColour (p.accentMark());
    g.drawRoundedRectangle (r, 10.0f, 2.0f);
    g.setFont (HouseLook::uiFont (20.0f, true));
    g.drawText ("Drop MIDI or MusicXML to add it as new clips", r, juce::Justification::centred);
}

int StaffPaperEditor::importMidiFile (const juce::File& file)
{
    juce::FileInputStream in (file);
    juce::MidiFile mf;
    if (! in.openedOk() || ! mf.readFrom (in, true)) return 0;

    const int tf = mf.getTimeFormat();
    double toPpq = 1.0;
    if (tf > 0)
        toPpq = (double) PPQ / tf;
    else
    {
        // timecode files: seconds at 120 BPM
        mf.convertTimestampTicksToSeconds();
        toPpq = 2.0 * (double) PPQ;
    }
    auto ticks = [toPpq] (double t) { return (Tick) std::llround (t * toPpq); };

    ImportOptions opt;
    bool haveKey = false;
    struct TrackNotes { juce::String name; std::vector<ImportNote> notes; int channel = 0; };
    std::vector<TrackNotes> tracks;
    for (int t = 0; t < mf.getNumTracks(); ++t)
    {
        auto seq = *mf.getTrack (t);
        seq.updateMatchedPairs();
        TrackNotes tn;
        for (int i = 0; i < seq.getNumEvents(); ++i)
        {
            const auto* ev = seq.getEventPointer (i);
            const auto& m = ev->message;
            if (m.isTrackNameEvent() && tn.name.isEmpty())
                tn.name = m.getTextFromTextMetaEvent().trim();
            else if (m.isTimeSignatureMetaEvent())
            {
                int num = 4, den = 4;
                m.getTimeSignatureInfo (num, den);
                if (num > 0 && den > 0) opt.meters.push_back ({ ticks (m.getTimeStamp()), { num, den } });
            }
            else if (m.isKeySignatureMetaEvent() && ! haveKey)
            {
                opt.keyFifths = juce::jlimit (-7, 7, m.getKeySignatureNumberOfSharpsOrFlats());
                haveKey = true;
            }
            else if (m.isNoteOn())
            {
                const double on = m.getTimeStamp();
                const double off = ev->noteOffObject ? ev->noteOffObject->message.getTimeStamp() : on + (tf > 0 ? tf : 0.5);
                tn.notes.push_back ({ ticks (on), std::max<Tick> (1, ticks (off) - ticks (on)), m.getNoteNumber(), m.getVelocity() });
                if (tn.channel == 0) tn.channel = m.getChannel();
            }
        }
        if (! tn.notes.empty()) tracks.push_back (std::move (tn));
    }
    if (tracks.empty()) return 0;

    auto& prj = proc.project;
    const auto& like = prj.clips.empty() ? Score {} : prj.current().score;
    std::vector<Clip> incoming;
    for (auto& tn : tracks)
    {
        Clip c;
        c.name = (tracks.size() > 1 && tn.name.isNotEmpty() ? tn.name : file.getFileNameWithoutExtension()).toStdString();
        c.score = scoreFromMidiNotes (std::move (tn.notes), opt);
        c.score.playback = like.playback;
        for (auto& st : c.score.staves)
            st.midiChannel = like.staves.empty() ? 1 : like.staves.front().midiChannel;
        incoming.push_back (std::move (c));
    }
    return addImportedClips (std::move (incoming));
}

void StaffPaperEditor::filesDropped (const juce::StringArray& files, int, int)
{
    dropHover = false;
    int added = 0, failed = 0;
    for (const auto& path : files)
    {
        int n = -1;
        if (isMidiFileName (path)) n = importMidiFile (juce::File (path));
        else if (isMusicXmlFileName (path)) n = importMusicXmlFile (juce::File (path));
        if (n < 0) continue;
        added += n;
        if (n == 0) ++failed;
    }
    reportImport (added, failed);
}

void StaffPaperEditor::reportImport (int added, int failed, const juce::String& extra)
{
    lastKey.clear();
    lastCommand.clear();
    notice.clear();
    if (added > 0) notice << "Added " << added << (added == 1 ? " clip" : " clips");
    if (failed > 0) notice << (notice.isEmpty() ? "" : "    ") << "Couldn't read " << failed << (failed == 1 ? " file" : " files");
    if (extra.isNotEmpty()) notice << (notice.isEmpty() ? "" : "    ") << extra;
    if (importNote.isNotEmpty()) notice << (notice.isEmpty() ? "" : ": ") << importNote;
    importNote.clear();
    edited();
    repaint();
}

// ---------------------------------------------------------------- split clip

void StaffPaperEditor::splitCurrentClip (int measureEdge)
{
    if (! editor) return;
    if (remote.active)
    {
        // another track's clip: split here and sent to that track as its new clip list
        const auto it = peerProjects.find (remote.uid);
        if (it == peerProjects.end() || remote.clip >= (int) it->second.project.clips.size()) return;
        Project p = it->second.project;
        const int i = remote.clip;
        Score head, tail;
        std::string why;
        if (! splitScore (remote.score, editor->splitPoint (measureEdge), head, tail, why))
        {
            notice = juce::String (why);
            repaint();
            return;
        }
        Clip c = p.clips[(size_t) i];
        c.score = std::move (tail);
        c.id = 0;
        const bool ownName = ClipView::nameOf (p, i) != "Clip " + juce::String (i + 1);
        c.name = ownName ? c.name + " 2" : "Clip " + std::to_string (i + 2);
        p.clips[(size_t) i].score = std::move (head);
        p.clips.insert (p.clips.begin() + i + 1, std::move (c));
        if (p.songClip > i) p.songClip++;
        p.fixIds();
        p.selectedClip = i;
        remote.pending = false;
        remote.sent = scoreToText (p.clips[(size_t) i].score);
        clips.showForeign (&p, i, stripColour);
        if (clips.onForeignEdited) clips.onForeignEdited (p);
        editTrack (remote.uid, i);
        notice = "Split into two clips";
        repaint();
        return;
    }
    auto& prj = proc.project;
    const int i = prj.selectedClip;
    Score head, tail;
    std::string why;
    const Tick at = editor->splitPoint (measureEdge);
    lastKey.clear();
    lastCommand.clear();
    notice.clear();
    if (! splitScore (prj.clips[(size_t) i].score, at, head, tail, why))
    {
        notice = juce::String (why);
        repaint();
        return;
    }
    Clip c = prj.clips[(size_t) i];
    c.score = std::move (tail);
    c.name = clips.hasOwnName (i) ? c.name + " 2" : "Clip " + std::to_string (i + 2);
    prj.clips.insert (prj.clips.begin() + i + 1, std::move (c));
    if (prj.songClip > i) prj.songClip++;
    bindEditor(); // the clip list moved: the editor follows this clip again
    editor->checkpoint(); // Undo brings the first half's music back (the new clip stays; delete it if you like)
    prj.clips[(size_t) i].score = std::move (head);
    {
        // the insertion bar goes to the end of the first half
        auto& hs = prj.clips[(size_t) i].score;
        Cursor cc = editor->cursor();
        cc.staff = juce::jlimit (0, (int) hs.staves.size() - 1, cc.staff);
        cc.measure = hs.numMeasures() - 1;
        cc.entry = (int) hs.staves[(size_t) cc.staff].measures[(size_t) cc.measure].layers[(size_t) cc.layer].size();
        editor->setCursor (cc);
        if (proc.tool == 1) editor->setFrameActive (false);
    }
    notice = "Split into two clips";
    proc.projectChanged();
    clips.repaint();
    edited();
    repaint();
}

// ---------------------------------------------------------------- import / export menu

void StaffPaperEditor::showFileMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Export this clip as");
    m.addItem (2, "MusicXML (.musicxml)...");
    m.addItem (3, "Compressed MusicXML (.mxl)...");
    m.addItem (4, "MIDI file (.mid)...");
    juce::Component::SafePointer<StaffPaperEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&exportButton), [safe] (int r) {
        if (! safe) return;
        if (r == 2 || r == 3) { safe->exportAsMxl = r == 3; safe->exportMusicXml(); }
        else if (r == 4) safe->exportMidi();
    });
}

void StaffPaperEditor::chooseImport()
{
    chooser = std::make_unique<juce::FileChooser> ("Import MusicXML or MIDI", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
                                                   "*.musicxml;*.mxl;*.xml;*.mid;*.midi");
    juce::Component::SafePointer<StaffPaperEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe] (const juce::FileChooser& fc) {
        if (! safe) return;
        const auto f = fc.getResult();
        if (f == juce::File()) return;
        const juce::String path = f.getFullPathName();
        const int n = isMidiFileName (path) ? safe->importMidiFile (f) : safe->importMusicXmlFile (f);
        safe->reportImport (n, n == 0 ? 1 : 0);
    });
}

int StaffPaperEditor::importMusicXmlFile (const juce::File& file)
{
    std::string text;
    if (file.hasFileExtension ("mxl"))
    {
        // compressed MusicXML: a zip whose container file names the score
        juce::ZipFile zip (file);
        auto readEntry = [&zip] (const juce::String& name) -> std::string {
            const int i = zip.getIndexOfFileName (name);
            if (i < 0) return {};
            std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i));
            if (! in) return {};
            juce::MemoryBlock mb;
            in->readIntoMemoryBlock (mb);
            return std::string ((const char*) mb.getData(), mb.getSize());
        };
        auto root = musicXmlRootFile (readEntry ("META-INF/container.xml"));
        if (root.empty())
            for (int i = 0; i < zip.getNumEntries(); ++i)
                if (const auto* e = zip.getEntry (i); e && ! e->filename.startsWith ("META-INF") && isMusicXmlFileName (e->filename))
                    { root = e->filename.toStdString(); break; }
        text = readEntry (root);
    }
    else
    {
        juce::MemoryBlock mb;
        if (file.loadFileAsData (mb)) text.assign ((const char*) mb.getData(), mb.getSize());
    }
    const auto xf = fromMusicXml (text);
    if (! xf.error.empty() || xf.parts.empty()) return 0;

    auto& prj = proc.project;
    const auto playback = prj.clips.empty() ? PlaybackSettings {} : prj.current().score.playback;
    std::vector<Clip> incoming;
    const auto baseName = xf.title.empty() ? file.getFileNameWithoutExtension().toStdString() : xf.title;
    for (const auto& part : xf.parts)
    {
        Clip c;
        c.name = xf.parts.size() > 1 && ! part.name.empty() ? part.name : baseName;
        c.score = part.score;
        c.score.playback = playback;
        c.score.title = c.name;
        incoming.push_back (std::move (c));
    }
    if (xf.tempo > 0 && ! prj.followHostTempo) proc.ownTempo = juce::jlimit (20.0, 400.0, xf.tempo);
    return addImportedClips (std::move (incoming));
}

int StaffPaperEditor::addImportedClips (std::vector<Clip> incoming)
{
    auto& prj = proc.project;
    const int count = (int) incoming.size();
    if (count == 0) return 0;
    if (remote.active)
    {
        // into the track shown: the clips go to that track, at the end of its list
        for (const auto& c : incoming) proc.sendClip (remote.uid, c);
        if (count > 1) importNote = "each part is a clip on " + remote.label + " (right-click a clip to move it to another track)";
        clips.repaint();
        return count;
    }
    // several parts: each one is a clip here; a right-click on a clip moves or copies it to another track
    if (count > 1) importNote = "each part is a clip here (right-click a clip to move it to another track)";
    const int first = (int) prj.clips.size();
    for (auto& c : incoming) prj.clips.push_back (std::move (c));
    selectClip (first);
    proc.projectChanged();
    clips.repaint();
    return (int) incoming.size();
}

void StaffPaperEditor::sendClipTo (int i, uint64_t uid, bool move)
{
    if (clips.showingForeign())
    {
        // a clip of the track being edited here, to another track (or to this window's own)
        const auto it = peerProjects.find (remote.uid);
        if (it == peerProjects.end() || i < 0 || i >= (int) it->second.project.clips.size()) return;
        auto c = it->second.project.clips[(size_t) i];
        if (uid == proc.scoreUid)
        {
            c.id = 0;
            c.links.clear();
            proc.project.clips.push_back (std::move (c));
            proc.projectChanged();
        }
        else proc.sendClip (uid, c);
        if (move) clips.deleteClip (i); // its last clip stays: a track always has one
        return;
    }
    auto& prj = proc.project;
    if (i < 0 || i >= (int) prj.clips.size()) return;
    proc.sendClip (uid, prj.clips[(size_t) i]);
    if (move)
    {
        if (prj.clips.size() > 1) clips.deleteClip (i);
        else
        {
            // the last clip: an empty one stays, as a track always has one
            auto& c = prj.clips[(size_t) i];
            c.score = Score::makeEmpty (8);
            c.name = "Clip 1";
            bindEditor();
            edited();
        }
    }
}

void StaffPaperEditor::exportMidi()
{
    const auto shown = shownProject();
    const int ci = juce::jlimit (0, (int) shown.clips.size() - 1, shownClip());
    const auto& clip = shown.clips[(size_t) ci];
    auto name = juce::File::createLegalFileName (juce::String (clip.name));
    if (name.isEmpty()) name = "Clip";
    const auto start = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (name + ".mid");
    chooser = std::make_unique<juce::FileChooser> ("Export MIDI", start, "*.mid");
    juce::Component::SafePointer<StaffPaperEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe] (const juce::FileChooser& fc) {
                              if (! safe) return;
                              auto f = fc.getResult();
                              if (f == juce::File()) return;
                              if (! f.hasFileExtension ("mid;midi")) f = f.withFileExtension ("mid");
                              const auto tmp = safe->writeMidiFile (safe->shownClip());
                              const bool ok = tmp.existsAsFile() && tmp.copyFileTo (f);
                              safe->reportImport (0, 0, ok ? "Saved " + f.getFileName() : "Could not write " + f.getFileName());
                          });
}
