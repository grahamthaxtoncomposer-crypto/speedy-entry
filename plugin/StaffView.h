// The staff view: draws a clip's score in a horizontal scroll view, with an
// enlarged entry frame around the measure being edited, a velocity lane under
// the staves, and turns key presses and mouse gestures into editor commands.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "staffpaper/Editor.h"
#include "staffpaper/KeyMap.h"
#include "staffpaper/Playback.h"
#include "staffpaper/Score.h"

#include "Widgets.h"

#include <array>
#include <functional>
#include <limits>
#include <map>
#include <vector>

// Bitwig-style key menu: twelve roots, each a submenu of the 23 scales, the current key ticked.
// onPick gets (fifths, keyCode) for the chosen root and scale. Without allScales (key not synced to Bitwig)
// only major, minor and the church modes are offered; Bitwig's other scales stay known in the background.
void addKeyChoices (juce::PopupMenu& menu, int curFifths, int curCode, std::function<void (int, int)> onPick, bool allScales = false);

class StaffView : public juce::Component, public juce::TooltipClient
{
public:
    StaffView();

    void setScore (staffpaper::Score* score, staffpaper::Editor* editor);
    void setKeyMap (const staffpaper::KeyMap* km) { keyMap = km; }
    // The playheads: one per track shown (the edited one and the others in the full score), each over its own
    // staves. A track with its own transport (tempo not synced) has a handle on top to drag it; the drop snaps
    // to the grid (Alt or a free grid: exactly where it is dropped) and goes to onPlayheadMoved.
    struct Playhead
    {
        uint64_t key = 0;      // the track (ownKey for the staves being edited)
        double tick = -1;      // written tick in this view, < 0 hidden
        bool moving = false;   // playing; a stopped one is drawn faint
        bool draggable = false;
        juce::Colour colour;
    };
    void setPlayheads (std::vector<Playhead>);
    std::function<void (uint64_t key, double writtenTick)> onPlayheadMoved;
    // a click on a playhead's handle without moving it: start or stop that track alone
    std::function<void (uint64_t key)> onPlayheadClicked;
    // The loop brackets: any number per track, side by side, over its staves, in this view's measures. Each end
    // has a handle to drag (snapping to the grid; with the free grid it goes anywhere; stopping at the next bracket); the middle moves the whole
    // bracket. A click without moving switches it on or off (one that is off is drawn as an outline). The small
    // button above its start shows its mode, as a clip's does; a click goes on to the next one (onLoopMode). The result
    // goes to onLoopChanged / onLoopToggled; a right-click gives its menu.
    struct LoopBracket
    {
        uint64_t key = 0;
        int index = 0;        // which of that clip's brackets
        int from = 0, to = 0; // measures in this view, both included
        staffpaper::Tick fromTick = 0, toTick = 0; // where in them it starts and ends (toTick 0 = the measure's end)
        staffpaper::Tick minStart = 0, maxEnd = std::numeric_limits<staffpaper::Tick>::max(); // where the brackets beside it are (written ticks)
        bool on = true;
        staffpaper::PlayDirection direction = staffpaper::PlayDirection::Forward;
        int passes = 0;
        staffpaper::Score::BracketMode mode = staffpaper::Score::BracketMode::Loop;
        juce::Colour colour;
    };
    void setLoops (std::vector<LoopBracket> l) { if (dragLoop < 0) { loops = std::move (l); hoverLoops(); repaint(); } }
    std::function<void (const LoopBracket&)> onLoopChanged;
    std::function<void (uint64_t key, int index)> onLoopToggled;
    std::function<void (uint64_t key, int index)> onLoopMode; // its button: the next mode
    std::function<void (uint64_t key, int index)> onLoopDeleted; // the small x above its end
    // The tracks whose brackets are shown: dragging along the free room beside their brackets draws a new one there
    // (onLoopAdded; a click without moving goes to the music under it, as if the lane weren't there).
    struct LoopLane
    {
        uint64_t key = 0;
        staffpaper::Tick end = 0; // where that track's clip ends (written ticks in this view)
        juce::Colour colour;
    };
    void setLoopLanes (std::vector<LoopLane> l) { loopLanes = std::move (l); }
    std::function<void (const LoopBracket&)> onLoopAdded;
    std::function<void (uint64_t key, int index, juce::Rectangle<int> screenArea)> onLoopMenu; // a right-click on a bracket
    // what the mouse is over there, for the hint line (its name, a tab, its keys)
    enum class LoopPart { Mode, Delete, Body, End, Room };
    std::function<juce::String (LoopPart, const LoopBracket*)> loopHint; // (Room: no bracket)
    juce::String getTooltip() override;
    const LoopBracket* hoveredLoop() const; // the bracket under the mouse (or one of its buttons), else null
    void setStaffSpace (float s);
    float getStaffSpace() const { return space; }
    // How far apart the notes are, as a factor of the normal spacing (kMinSpacing tight ... kMaxSpacing wide).
    // Option + mouse wheel changes it too; onNoteSpacingChanged reports that.
    static constexpr float kMinSpacing = 0.3f, kMaxSpacing = 3.0f;
    void setNoteSpacing (float factor);
    float getNoteSpacing() const { return noteSpacing; }
    std::function<void (float)> onNoteSpacingChanged;

    enum class Tool
    {
        Entry,  // click places the insertion bar and opens the entry frame
        Select  // click and drag select music
    };
    void setTool (Tool t);
    Tool getTool() const { return tool; }

    // Selection grid: 0 = free, 1..10 = 128th ... double whole, 11 = measure.
    void setGrid (int g);
    int getGrid() const { return grid; }
    static juce::String gridName (int g);

    void setShowVelocityLane (bool on) { showLane = on; resized(); repaint(); }
    // The velocity lane's tools, as in Bitwig: pick and drag, draw freehand, a straight line, a curve.
    enum class LaneTool { Select, Draw, Line, Curve };
    void setLaneTool (LaneTool t);
    void markSpacingDirty() { spacingDirty = true; repaint(); }

    // Other tracks' staves, drawn with this score like a full score. Their
    // measures line up with this score's; they can't be edited here.
    struct OtherStaves
    {
        uint64_t key = 0;
        juce::String label;
        std::vector<staffpaper::Staff> staves;
        int64_t rank = 0; // lower is higher up
        juce::Colour colour;  // that track's colour, so its staves are told apart
    };
    void setOthers (std::vector<OtherStaves> others, uint64_t ownKey, const juce::String& ownLabel, int64_t ownRank);
    // A click on another track's staff (to edit it here).
    std::function<void (uint64_t key)> onOtherClicked;
    // A click on a staff's name (screen area of the name).
    std::function<void (uint64_t key, juce::Rectangle<int>)> onStaffLabel;

    struct Theme
    {
        juce::Colour paper, ink, hidden, panel, line, muted, accent, playhead;
        juce::Colour select; // selected notes and picked marks; transparent = the accent
        static Theme light (juce::Colour accent);
        static Theme dark (juce::Colour accent);
        // The accent as a mark on the paper (dark enough to read on light paper).
        juce::Colour mark() const;
        juce::Colour selection() const; // `select` made readable on the paper, else mark()
    };
    void setTheme (const Theme& t);
    const Theme& getTheme() const { return theme; }

    // Called for every key press: (key description, command name or empty).
    std::function<void (const juce::String&, const juce::String&)> onKey;
    // Called after a menu or the mouse changed the score.
    std::function<void()> onScoreEdited;
    // a mark was picked or let go on the staff; double-clicking a key or time signature asks to edit it (kind 7 or 8)
    std::function<void()> onPickChanged;
    std::function<void (int kind)> onEditSignature;
    // the measure of a picked mark of this kind (7 time signature, 8 key signature), -1 if none is picked
    int pickedMeasure (int kind) const { return picked.active && picked.kind == kind ? picked.span.m0 : -1; }
    // the picked clef, if one is picked: its staff, layer, measure and entry (-1 = at the start of the measure)
    bool pickedClef (int& staff, int& layer, int& measure, int& entry) const
    {
        if (! (picked.active && picked.kind == 6)) return false;
        staff = picked.staff; layer = picked.layer; measure = picked.span.m0; entry = picked.span.i0;
        return true;
    }
    // Called for commands the window handles (show commands).
    std::function<void (staffpaper::Command)> onWindowCommand;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    // Run a command as if its key was pressed (used by the toolbar buttons).
    bool runCommand (staffpaper::Command cmd, int arg = 0);

    void showMeasureMenu (int measure, juce::Rectangle<int> area);
    void showDynamicsMenu();
    void showTupletDialog();

    // Exposed for the render check.
    static std::vector<staffpaper::KeyStroke> keyCandidates (const juce::KeyPress&);

private:
    staffpaper::Score* score = nullptr;
    staffpaper::Editor* editor = nullptr;

    // the full score: others' staves sit after ours in score->staves while laying out and painting
    std::vector<OtherStaves> others;
    uint64_t ownKey = 0;
    juce::String ownLabel;
    int64_t ownRank = 0;
    int ownCount = 1;            // our staves (the first ownCount in score->staves)
    std::vector<int> rows;       // staff indices, top to bottom
    std::vector<int> groupOf;    // per staff index: -1 ours, else the index in `others`
    struct LabelHit { uint64_t key; juce::Rectangle<float> area; };
    std::vector<LabelHit> labelHits;
    float labelWidth = 0;
    bool othersIn = false;
    struct OthersIn;
    bool isOther (int s) const { return s >= ownCount; }
    int otherAt (juce::Point<float> p) const; // group index of another track's staff under p, or -1
    float rowTop() const { return middleY.empty() ? 0.0f : mid (rows.empty() ? 0 : rows.front()); }
    float rowBottom() const { return middleY.empty() ? 0.0f : mid (rows.empty() ? (int) middleY.size() - 1 : rows.back()); }
    float ownTop() const;
    float ownBottom() const;
    juce::Colour staffInk (int s) const;
    juce::Colour otherInk (int s) const; // another track's colour, readable on the paper
    void drawLabels (juce::Graphics&);
    void computeLayoutInner();
    const staffpaper::KeyMap* keyMap = nullptr;
    Theme theme = Theme::light (juce::Colour (0xffccff66));
    float space = 9.0f;
    float noteSpacing = 1.0f;
    // horizontal spreading to fill the view: music spreads a little, empty measures take the rest
    float stretch = 1.0f, springs = 0, stretchEmpty = 1.0f, springsEmpty = 0;
    float scrollX = 0, scrollY = 0;
    std::vector<Playhead> playheads;
    std::vector<LoopBracket> loops;
    int dragLoop = -1, dragLoopPart = 0; // the loop dragged: 0 its start, 1 its end, 2 the whole
    double dragLoopGrab = 0;               // where the mouse took it (written ticks)
    LoopBracket dragLoopWas;               // and where it was then
    staffpaper::Tick snapLoopTick (double tick) const;
    void dragLoopTo (LoopBracket&, double mouseTick) const;
    bool dragLoopMoved = false;
    juce::Rectangle<float> loopBand (const LoopBracket&) const; // content coordinates, empty if not shown
    juce::Rectangle<float> loopModeButton (const LoopBracket&) const; // the button above its start, empty if not shown
    int loopModeAt (juce::Point<float> contentPos) const;             // the bracket whose button is there, else -1
    juce::Rectangle<float> loopDeleteButton (const LoopBracket&) const; // the x above its end
    int loopDeleteAt (juce::Point<float> contentPos) const;
    // what the mouse is over: a bracket's mode button, its x, or the free room of a lane (an unplaced new bracket with that room)
    int hoverLoopMode = -1, hoverLoopDelete = -1;
    std::optional<LoopBracket> hoverLoopRoom;
    int hoverLoopBody = -1;     // the bracket itself
    bool hoverLoopEnd = false;  // one of its ends
    std::optional<juce::Point<float>> hoverPos; // where the mouse last was in the staff view
    void hoverLoops();          // works out the hover from there (also when the brackets change under the mouse)
    void setHoverLoops (int mode, int del, std::optional<LoopBracket> room);
    std::vector<LoopLane> loopLanes;
    std::optional<LoopBracket> loopRoomAt (juce::Point<float> contentPos) const;
    std::optional<LoopBracket> newLoop; // being drawn
    bool newLoopPlaced = false, loopLaneClick = false;
    void dragNewLoopTo (double mouseTick);
    void drawLoops (juce::Graphics&);
    void drawLoop (juce::Graphics&, const LoopBracket&, bool hoverMode, bool hoverDelete);
    int draggedPlayhead = -1;
    double draggedPlayheadTick = -1;
    juce::Rectangle<float> playheadSpan (const Playhead&) const; // content coordinates, empty if not shown
    float playheadX (double tick) const;
    double snapToGrid (double tick) const;
    bool followCursor = true;
    Tool tool = Tool::Entry;
    int grid = 0;
    bool showLane = true;

    // vertical spacing is worked out again only when the frame moves or closes
    bool spacingDirty = true;
    int spacingMeasure = -1;
    bool spacingFrame = true;
    std::vector<float> middleY; // per staff
    float stavesBottom = 0;

    struct EntryGeom
    {
        float x = 0;       // notehead left edge
        bool stemUp = true;
        float stemX = 0, stemEndY = 0;
        bool beamed = false;
    };
    using LayerGeoms = std::array<std::vector<EntryGeom>, staffpaper::kLayers>;
    struct MeasureGeom
    {
        float x = 0, width = 0;
        float firstNoteX = 0;
        bool frame = false;
        bool systemStart = false;
        std::vector<LayerGeoms> entries; // [staff][layer][entry]
        std::vector<std::pair<staffpaper::Tick, float>> tickX; // onset -> x (relative ticks)
    };
    struct Geometry
    {
        std::vector<MeasureGeom> measures;
        float totalWidth = 0, totalHeight = 0;
    } geo;
    staffpaper::VelocityTable velocities;

    // mouse
    enum class Drag { None, Select, Velocity, LineEnd, VelocityShape, Playhead, Loop, NewLoop } drag = Drag::None;

    // octave lines, worked out while laying out (notes are lent to the drawing at their written octave)
    std::vector<std::array<std::vector<staffpaper::OctaveSpan>, staffpaper::kLayers>> octSpans;
    std::vector<std::array<std::vector<std::vector<int>>, staffpaper::kLayers>> octShifts;
    // a mark that can be picked: 0 octave line, 1 slur, 2 dynamic, 3 staccato, 4 tenuto, 5 accent,
    // 6 clef change, 7 time signature, 8 key signature (measure m0, entry i0 or -1), 9 tie (note i1)
    struct LineHit
    {
        int kind;
        int staff, layer;
        staffpaper::OctaveSpan span;
        juce::Rectangle<float> area; // content coordinates
        juce::Point<float> startNote, endNote, startLine, endLine;
        bool twoEnds; // attached to a first and a last note (else to one note)
    };
    std::vector<LineHit> lineHits;
    struct PickedLine
    {
        bool active = false;
        int kind = 0;
        int staff = 0, layer = 0;
        staffpaper::OctaveSpan span {};
    } picked;
    int draggedEnd = 0; // 0 the first note, 1 the last
    void drawOctaveLines (juce::Graphics&);
    void drawPicked (juce::Graphics&);
    bool isPicked (int kind, int s, int l, int m, int i) const
    {
        return picked.active && picked.kind == kind && picked.staff == s && picked.layer == l && picked.span.m0 == m && picked.span.i0 == i;
    }
    void addHit (int kind, int s, int l, int m0, int i0, int m1, int i1, juce::Rectangle<float> area, juce::Point<float> note0,
                 juce::Point<float> note1, juce::Point<float> line0, juce::Point<float> line1, bool twoEnds);
    const LineHit* pickedHit() const;
    juce::Point<float> dragStart, dragNow;
    struct VelDrag { int staff, measure, layer, entry, from, raw; float x; };
    std::vector<VelDrag> velDrag;
    // velocity lane tools
    LaneTool laneTool = LaneTool::Select;
    std::array<IconButton, 4> laneButtons { IconButton { Icon::Arrow }, IconButton { Icon::Pencil },
                                            IconButton { Icon::LineTool }, IconButton { Icon::CurveTool } };
    IconButton copyVelButton { Icon::Copy }, pasteVelButton { Icon::Paste }; // velocities only, note by note
    static constexpr float kLaneHeaderH = 26.0f;
    juce::Rectangle<float> laneInner() const; // where 0 ... 127 is drawn
    int velocityAt (float y) const;
    void collectLaneNotes();
    struct LaneNode { int staff, measure, layer, entry; float x; }; // x in content coordinates (before scrolling)
    std::vector<LaneNode> laneNodes; // laid out while painting, with the other tracks' staves in place
    void layoutLaneNodes();
    const LaneNode* laneNodeOf (int staff, int measure, int layer, int entry) const;
    juce::Slider spreadSlider;                  // the editable notes (selected ones only, when there is a selection) into velDrag
    void shapeVelocities (juce::Point<float> from, juce::Point<float> to, bool freehand);
    float curveBendBase = 2.5f, curveBend = 2.5f;
    static constexpr float kMaxCurveBend = 16.0f;
    bool bendingCurve = false; // Option held while drawing a curve: the ends stay and the curve bends through the mouse
    juce::Point<float> curveEnd;
    float bendAt = 0.5f, bendY = 0;  // while bending: where the bend sits (0..1 from start to end) and its height there
    // Option+Shift while bending: a resonance bump at the bend, like an EQ band. Amount -1..1 (up = louder,
    // down = softer, as a share of the lane's height), width as a share of the curve's length (narrow = high Q).
    float resAmount = 0, resWidth = 0.1f;
    bool adjustingRes = false;
    juce::Point<float> resAnchor;
    float resAmountAtAnchor = 0, resWidthAtAnchor = 0.1f;
    float curveY (float t, float fromY, float toY) const; // the line's or curve's height at t (0..1) from start to end
    juce::Point<float> lastDraw; // the curve tool's shape: > 1 starts slow, < 1 starts fast (Shift flips it)
    staffpaper::Selection selBeforeDrag;

    void computeLayout();
    void computeSpacing();
    MeasureGeom layoutMeasure (int m, float x, bool systemStart);
    float mid (int staff) const { return middleY[(size_t) staff]; }
    float yForPos (int staff, int pos) const { return mid (staff) - pos * space * 0.5f; }
    float headWidth() const { return space * 1.18f; }
    float laneHeight() const { return showLane ? 120.0f : 0.0f; }
    juce::Rectangle<float> laneArea() const;
    void computeStems (int staff, int m, int layer);
    bool separateLayers (int staff, int m);
    void ensureCursorVisible();
    bool layerDimmed (int layer) const;

    void drawMeasure (juce::Graphics&, int m);
    void drawStaffLines (juce::Graphics&, float x0, float x1);
    void drawClef (juce::Graphics&, staffpaper::Clef, int staff, float x, bool small);
    void drawKeySig (juce::Graphics&, int fifths, staffpaper::Clef, int staff, float x);
    void drawTimeSig (juce::Graphics&, const staffpaper::TimeSig&, int staff, float x);
    float timeSigWidth (const staffpaper::TimeSig&) const;
    void drawBarline (juce::Graphics&, int m, float x);
    void drawEntry (juce::Graphics&, int staff, int m, int layer, int i);
    void drawBeams (juce::Graphics&, int staff, int m, int layer);
    void drawTiesAndSlurs (juce::Graphics&);
    void drawTuplets (juce::Graphics&, int staff, int m, int layer);
    void drawCursor (juce::Graphics&);
    int cursorOctave() const;
    void drawPlayhead (juce::Graphics&);
    void drawLane (juce::Graphics&);
    void glyph (juce::Graphics&, juce::juce_wchar, float x, float y, float scale = 1.0f);
    juce::Colour entryColour (int staff, int m, int layer, int i, const staffpaper::Entry& e, bool forMarks = false) const;

    float clefWidth() const { return space * 3.6f; }

    // positions and hit testing
    bool hitTest (juce::Point<float> p, int& staff, int& measure, int& entry, int& dia) const;
    int measureAtX (float contentX) const;
    double tickAtX (float contentX) const;            // absolute written tick
    float xForTick (int m, staffpaper::Tick rel) const; // content x
    staffpaper::Tick gridTicks (int measure) const;   // 0 = free
    void selectRange (juce::Point<float> a, juce::Point<float> b, bool extend);
    bool laneHit (juce::Point<float> p, int& staff, int& measure, int& layer, int& entry) const;
};

// A time signature exactly as the score draws it: x is its left edge, middleLineY the staff's middle line.
float timeSignatureWidth (const staffpaper::TimeSig&, float space);
void drawTimeSignature (juce::Graphics&, const staffpaper::TimeSig&, float space, float x, float middleLineY);
