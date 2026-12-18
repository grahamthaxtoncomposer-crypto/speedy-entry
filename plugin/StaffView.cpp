#include <cstring>
#include "CustomLoopMenu.h"
#include "StaffView.h"

#include "Glyphs.h"
#include "HouseLook.h"
#include "staffpaper/Layout.h"

#include <cmath>
#include <limits>
#include <set>
#include <tuple>

using namespace staffpaper;

namespace
{

int beamCount (int value) { return value <= 4 ? 5 - value : 0; } // 4 = eighth -> 1 beam ... 1 = 64th -> 4

juce::juce_wchar restGlyph (int value)
{
    switch (value)
    {
        case 8: return Glyph::restDoubleWhole;
        case 7: return Glyph::restWhole;
        case 6: return Glyph::restHalf;
        case 5: return Glyph::restQuarter;
        case 4: return Glyph::rest8th;
        case 3: return Glyph::rest16th;
        case 2: return Glyph::rest32nd;
        default: return Glyph::rest64th;
    }
}

juce::juce_wchar headGlyph (int value)
{
    if (value >= 8) return Glyph::noteheadDoubleWhole;
    if (value == 7) return Glyph::noteheadWhole;
    if (value == 6) return Glyph::noteheadHalf;
    return Glyph::noteheadBlack;
}

juce::juce_wchar accidentalGlyph (int alter)
{
    switch (alter)
    {
        case -2: return Glyph::doubleFlat;
        case -1: return Glyph::flat;
        case 1: return Glyph::sharp;
        case 2: return Glyph::doubleSharp;
        default: return Glyph::natural;
    }
}

// Staff position (relative to the middle line) of the clef's reference line.
int clefRefPos (Clef c)
{
    switch (c)
    {
        case Clef::Treble: case Clef::Treble8vb: case Clef::Treble8va: return -2;
        case Clef::Bass: case Clef::Bass8vb: case Clef::Bass8va: return 2;
        case Clef::Alto: return 0;
        case Clef::Tenor: return 2;
        case Clef::Soprano: return -4;
        case Clef::MezzoSoprano: return -2;
        case Clef::Baritone: return 4;
        case Clef::Percussion: return 0;
        default: return 0;
    }
}

juce::juce_wchar clefGlyph (Clef c)
{
    switch (c)
    {
        case Clef::Treble: return Glyph::gClef;
        case Clef::Treble8vb: return Glyph::gClef8vb;
        case Clef::Treble8va: return Glyph::gClef8va;
        case Clef::Bass: return Glyph::fClef;
        case Clef::Bass8vb: return Glyph::fClef8vb;
        case Clef::Bass8va: return Glyph::fClef8va;
        case Clef::Percussion: return Glyph::percussionClef;
        default: return Glyph::cClef;
    }
}

} // namespace


StaffView::StaffView()
{
    setWantsKeyboardFocus (true);
    setMouseClickGrabsKeyboardFocus (true);
    setOpaque (true);
    static const char* tips[4] = {
        "Velocity: pick and drag (selected notes move together; double-click goes back to the dynamic)",
        "Velocity: draw freehand across the notes",
        "Velocity: straight line (drag from the first velocity to the last)",
        "Velocity: curve (drag; hold Option and the curve bends through the mouse: left and right move the bend, up and down set its depth; add Shift for a resonance bump: up and down its height, left and right its width)" };
    for (int k = 0; k < 4; ++k)
    {
        auto& b = laneButtons[(size_t) k];
        b.setRadioGroupId (991);
        b.setTooltip (tips[k]);
        b.setWantsKeyboardFocus (false);
        b.setMouseClickGrabsKeyboardFocus (false);
        b.setConnectedEdges ((k > 0 ? juce::Button::ConnectedOnLeft : 0) | (k < 3 ? juce::Button::ConnectedOnRight : 0));
        b.onClick = [this, k] { setLaneTool ((LaneTool) k); };
        addAndMakeVisible (b);
    }
    laneButtons[0].setToggleState (true, juce::dontSendNotification);
    copyVelButton.setBadge (Icon::Velocity);
    pasteVelButton.setBadge (Icon::Velocity);
    copyVelButton.setTooltip (juce::String (juce::CharPointer_UTF8 ("Copy velocities (of the selected notes)\t\xe2\x8c\xa5\xe2\x8c\x98" "C")));
    pasteVelButton.setTooltip (juce::String (juce::CharPointer_UTF8 ("Paste velocities (onto the selected notes, note by note; the pattern repeats)\t\xe2\x8c\xa5\xe2\x8c\x98" "V")));
    copyVelButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    pasteVelButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    copyVelButton.onClick = [this] { runCommand (Command::CopyVelocities); };
    pasteVelButton.onClick = [this] { runCommand (Command::PasteVelocities); };
    for (auto* b : { &copyVelButton, &pasteVelButton })
    {
        b->setWantsKeyboardFocus (false);
        b->setMouseClickGrabsKeyboardFocus (false);
        addAndMakeVisible (*b);
    }

    // spread: how far apart the nodes that share a position are drawn (kept with the clip, seen by every track)
    spreadSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    spreadSlider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    spreadSlider.setRange (0, Score::kSpreadSteps, 1);
    spreadSlider.setVelocityBasedMode (false);
    spreadSlider.setMouseDragSensitivity (Score::kSpreadSteps * 2); // fine: half a step per pixel; Shift is finer still
    spreadSlider.setVelocityModeParameters (0.2, 1, 0.0, true, juce::ModifierKeys::shiftModifier);
    spreadSlider.setDoubleClickReturnValue (true, 0);
    spreadSlider.setWantsKeyboardFocus (false);
    spreadSlider.setTooltip ("Spread velocities that share a position (this clip, seen by every track; Shift is finer, double-click resets)");
    spreadSlider.onDragStart = [this] { if (editor) editor->checkpoint(); };
    spreadSlider.onValueChange = [this] {
        if (! score) return;
        score->velocitySpread = (int) spreadSlider.getValue();
        if (onScoreEdited) onScoreEdited();
        repaint();
    };
    spreadSlider.onDragEnd = [this] { if (editor) editor->edited(); };
    addAndMakeVisible (spreadSlider);
}

void StaffView::resized()
{
    spacingDirty = true;
    const auto header = laneArea().removeFromTop (kLaneHeaderH).reduced (0, 3).toNearestInt();
    int x = 84;
    for (auto& b : laneButtons)
    {
        b.setVisible (showLane);
        b.setBounds (x, header.getY(), 30, header.getHeight());
        x += 30;
    }
    x += 10;
    for (auto* b : { &copyVelButton, &pasteVelButton })
    {
        b->setVisible (showLane);
        b->setBounds (x, header.getY(), 36, header.getHeight());
        x += 36;
    }
    spreadSlider.setVisible (showLane);
    spreadSlider.setBounds (header.withLeft (getWidth() - 10 - 150).withWidth (150));
}

void StaffView::setLaneTool (LaneTool t)
{
    laneTool = t;
    for (int k = 0; k < 4; ++k)
        laneButtons[(size_t) k].setToggleState (k == (int) t, juce::dontSendNotification);
    setMouseCursor (juce::MouseCursor::NormalCursor);
    repaint();
}

// ---------------------------------------------------------------- theme

StaffView::Theme StaffView::Theme::light (juce::Colour accent)
{
    return { juce::Colour (0xfff6f5f0), juce::Colour (0xff171916), juce::Colour (0xffb3b2aa), juce::Colour (0xffecebe4),
             juce::Colour (0xffd3d1c8), juce::Colour (0xff6b6d64), accent, juce::Colour (0xff4067d6) };
}

StaffView::Theme StaffView::Theme::dark (juce::Colour accent)
{
    return { juce::Colour (0xff171916), juce::Colour (0xfff2f0e9), juce::Colour (0xff5d6058), juce::Colour (0xff20231f),
             juce::Colour (0xff41443d), juce::Colour (0xffa4a69c), accent, juce::Colour (0xff6d8cf0) };
}

static juce::Colour readableOn (juce::Colour c, juce::Colour paper)
{
    if (paper.getPerceivedBrightness() > 0.5f)
        for (int i = 0; i < 6 && c.getPerceivedBrightness() > 0.55f; ++i) c = c.darker (0.35f);
    else
        for (int i = 0; i < 6 && c.getPerceivedBrightness() < 0.45f; ++i) c = c.brighter (0.35f);
    return c;
}

juce::Colour StaffView::Theme::selection() const
{
    return select.getAlpha() == 0 ? mark() : readableOn (select.withAlpha (1.0f), paper);
}

juce::Colour StaffView::Theme::mark() const
{
    // a light accent (like lime) would vanish on light paper: darken it until it reads
    juce::Colour c = accent;
    if (paper.getPerceivedBrightness() > 0.5f)
        for (int i = 0; i < 6 && c.getPerceivedBrightness() > 0.55f; ++i) c = c.darker (0.35f);
    else
        for (int i = 0; i < 6 && c.getPerceivedBrightness() < 0.45f; ++i) c = c.brighter (0.35f);
    return c;
}

void StaffView::setTheme (const Theme& t)
{
    theme = t;
    repaint();
}

void StaffView::setScore (Score* s, Editor* e)
{
    score = s;
    editor = e;
    setGrid (grid);
    spacingDirty = true;
    repaint();
}

void StaffView::setGrid (int g)
{
    grid = juce::jlimit (0, 11, g);
    // the insertion bar follows the grid through the empty part of a measure (free: the classic way)
    if (editor) editor->setCursorGrid (grid <= 0 ? 0 : grid >= 10 ? -1 : gridTicks (0));
    spacingDirty = true;
    repaint();
}

// Lends the other tracks' staves to the score while laying out and painting,
// and works out the order of the rows.
struct StaffView::OthersIn
{
    StaffView& v;
    size_t own = 0;
    bool active = false;

    explicit OthersIn (StaffView& view) : v (view)
    {
        if (v.othersIn || ! v.score) return;
        active = true;
        v.othersIn = true;
        auto& staves = v.score->staves;
        own = staves.size();
        v.ownCount = (int) own;
        v.groupOf.assign (own, -1);
        for (size_t g = 0; g < v.others.size(); ++g)
            for (auto& st : v.others[g].staves)
            {
                st.measures.resize ((size_t) v.score->numMeasures()); // the score may have grown since
                staves.push_back (std::move (st));
                v.groupOf.push_back ((int) g);
            }
        // rows: whole groups by rank (oldest track on top), staves in order within a group
        std::vector<int> order;
        order.push_back (-1);
        for (int g = 0; g < (int) v.others.size(); ++g) order.push_back (g);
        auto rankOf = [&] (int g) { return g < 0 ? v.ownRank : v.others[(size_t) g].rank; };
        std::stable_sort (order.begin(), order.end(), [&] (int a, int b) { return rankOf (a) < rankOf (b); });
        v.rows.clear();
        for (int g : order)
            for (int s = 0; s < (int) v.groupOf.size(); ++s)
                if (v.groupOf[(size_t) s] == g) v.rows.push_back (s);

        // octave lines: work them out, then lend the notes to the drawing at their written octave
        v.octSpans.assign (staves.size(), {});
        v.octShifts.assign (staves.size(), {});
        for (int s = 0; s < (int) staves.size(); ++s)
            for (int l = 0; l < kLayers; ++l)
            {
                v.octSpans[(size_t) s][(size_t) l] = octaveSpans (*v.score, s, l);
                if (v.octSpans[(size_t) s][(size_t) l].empty()) continue;
                v.octShifts[(size_t) s][(size_t) l] = octaveShifts (*v.score, s, l);
                transpose (s, l, -1);
            }
    }

    void transpose (int s, int l, int sign)
    {
        const auto& shifts = v.octShifts[(size_t) s][(size_t) l];
        auto& ms = v.score->staves[(size_t) s].measures;
        for (size_t m = 0; m < shifts.size() && m < ms.size(); ++m)
        {
            auto& es = ms[m].layers[(size_t) l];
            for (size_t i = 0; i < shifts[m].size() && i < es.size(); ++i)
                if (shifts[m][i] != 0)
                    for (auto& n : es[i].notes) n.pitch.dia += sign * 7 * shifts[m][i];
        }
    }

    ~OthersIn()
    {
        if (! active) return;
        for (int s = 0; s < (int) v.octShifts.size() && s < (int) v.score->staves.size(); ++s)
            for (int l = 0; l < kLayers; ++l)
                if (! v.octShifts[(size_t) s][(size_t) l].empty()) transpose (s, l, +1);
        auto& staves = v.score->staves;
        size_t k = own;
        for (auto& o : v.others)
            for (auto& st : o.staves)
                if (k < staves.size()) st = std::move (staves[k++]);
        staves.resize (own);
        v.othersIn = false;
    }
};

void StaffView::setOthers (std::vector<OtherStaves> o, uint64_t key, const juce::String& label, int64_t rank)
{
    jassert (! othersIn);
    size_t before = 0, after = 0;
    for (auto& x : others) before += x.staves.size();
    for (auto& x : o) after += x.staves.size();
    bool orderChanged = rank != ownRank || o.size() != others.size();
    for (size_t i = 0; ! orderChanged && i < o.size(); ++i)
        orderChanged = o[i].key != others[i].key || o[i].rank != others[i].rank;
    others = std::move (o);
    ownKey = key;
    ownLabel = label;
    ownRank = rank;
    if (before != after || orderChanged) spacingDirty = true;
    repaint();
}

float StaffView::ownTop() const
{
    float y = 1e9f;
    for (int s = 0; s < std::min (ownCount, (int) middleY.size()); ++s) y = std::min (y, mid (s));
    return y < 1e8f ? y : 0.0f;
}

float StaffView::ownBottom() const
{
    float y = -1e9f;
    for (int s = 0; s < std::min (ownCount, (int) middleY.size()); ++s) y = std::max (y, mid (s));
    return y > -1e8f ? y : 0.0f;
}

juce::Colour StaffView::otherInk (int s) const
{
    const int g = s >= 0 && s < (int) groupOf.size() ? groupOf[(size_t) s] : -1;
    if (g < 0 || g >= (int) others.size() || others[(size_t) g].colour.getAlpha() == 0) return theme.ink.withAlpha (0.45f);
    return readableOn (others[(size_t) g].colour.withAlpha (1.0f), theme.paper).withAlpha (0.8f);
}

juce::Colour StaffView::staffInk (int s) const
{
    return isOther (s) ? otherInk (s) : theme.ink;
}

int StaffView::otherAt (juce::Point<float> p) const
{
    const float y = p.y + scrollY;
    int best = -1;
    float bestD = space * 5.5f;
    for (int s = 0; s < (int) middleY.size() && s < (int) groupOf.size(); ++s)
        if (std::abs (y - mid (s)) < bestD) { bestD = std::abs (y - mid (s)); best = s; }
    if (best < 0 || groupOf[(size_t) best] < 0) return -1;
    return groupOf[(size_t) best];
}

void StaffView::setPlayheads (std::vector<Playhead> p)
{
    bool same = p.size() == playheads.size();
    for (size_t i = 0; same && i < p.size(); ++i)
        same = p[i].key == playheads[i].key && std::abs (p[i].tick - playheads[i].tick) < 1.0 && p[i].moving == playheads[i].moving
               && p[i].draggable == playheads[i].draggable && p[i].colour == playheads[i].colour;
    if (same) return;
    playheads = std::move (p);
    repaint();
}

void StaffView::setStaffSpace (float s)
{
    space = juce::jlimit (5.0f, 20.0f, s);
    spacingDirty = true;
    repaint();
}

void StaffView::setNoteSpacing (float f)
{
    noteSpacing = juce::jlimit (kMinSpacing, kMaxSpacing, f);
    repaint();
}

void StaffView::setTool (Tool t)
{
    tool = t;
    setMouseCursor (t == Tool::Select ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

juce::String StaffView::gridName (int g)
{
    static const char* names[] = { "Free", "128th", "64th", "32nd", "16th", "8th", "Quarter", "Half", "Whole", "Double whole", "Measure" };
    if (g >= 0 && g <= 10) return names[g];
    return "Measure";
}

Tick StaffView::gridTicks (int measure) const
{
    if (grid <= 0) return 0;
    if (grid >= 10) return score->measureCapacity (measure);
    return (PPQ / 32) << (grid - 1); // 1 = 128th
}

bool StaffView::layerDimmed (int layer) const
{
    // like the classic programs: while entering, the other layers are greyed
    return editor && editor->frameActive() && layer != editor->cursor().layer;
}

juce::Rectangle<float> StaffView::laneArea() const
{
    return getLocalBounds().toFloat().removeFromBottom (laneHeight());
}

juce::Rectangle<float> StaffView::laneInner() const
{
    return laneArea().withTrimmedTop (kLaneHeaderH + 4.0f).withTrimmedBottom (8.0f);
}

int StaffView::velocityAt (float y) const
{
    const auto in = laneInner();
    return juce::jlimit (1, 127, juce::roundToInt ((in.getBottom() - y) / std::max (1.0f, in.getHeight()) * 127.0f));
}

// ---------------------------------------------------------------- layout

StaffView::MeasureGeom StaffView::layoutMeasure (int m, float x, bool sysStart)
{
    const int nStaves = (int) score->staves.size();
    const Cursor cur = editor ? editor->cursor() : Cursor {};
    MeasureGeom mg;
    mg.x = x;
    mg.systemStart = sysStart;
    mg.frame = (editor != nullptr && editor->frameActive() && m == cur.measure);
    const float scale = mg.frame ? 1.7f : 1.0f;
    const auto& info = score->measures[(size_t) m];

    // ---- header: clef, key, time
    float hx = space * 0.8f;
    bool clefHere = sysStart;
    for (int s = 0; s < nStaves; ++s)
        if (score->staves[(size_t) s].measures[(size_t) m].clefChange) clefHere = true;
    if (clefHere) hx += (sysStart ? clefWidth() : space * 2.8f);
    const bool keyHere = (sysStart && score->keyAt (m) != 0) || info.keyFifths.has_value();
    if (keyHere) hx += (float) std::abs (score->keyAt (m)) * space * 1.0f + (score->keyAt (m) != 0 ? space * 0.6f : 0.0f);
    const bool timeHere = (m == 0) || info.timeSig.has_value();
    if (timeHere) hx += timeSigWidth (score->timeSigAt (m));
    if (info.repeatStart) hx += space * 1.4f;
    hx += space * 1.0f;

    // ---- columns across staves and layers
    struct Key
    {
        Tick tick;
        int order;
        bool operator< (const Key& o) const { return tick != o.tick ? tick < o.tick : order < o.order; }
    };
    std::map<Key, float> pre, post, spacing;
    std::vector<std::array<std::vector<Key>, kLayers>> entryKeys ((size_t) nStaves);
    const Tick cap = score->measureCapacity (m);

    for (int s = 0; s < nStaves; ++s)
        for (int l = 0; l < kLayers; ++l)
        {
            const auto& es = score->staves[(size_t) s].measures[(size_t) m].layers[(size_t) l];
            const auto onsets = entryOnsets (es);
            const int n = (int) es.size();
            for (int i = 0; i < n; ++i)
            {
                const auto& e = es[(size_t) i];
                int order = 0;
                if (e.grace)
                {
                    int remaining = 0;
                    for (int j = i; j < n && es[(size_t) j].grace; ++j) ++remaining;
                    order = -remaining;
                }
                Key k { onsets[(size_t) i], order };
                entryKeys[(size_t) s][(size_t) l].push_back (k);
                // accidentals: one column, more when they stack within a sixth (as drawn)
                float pr = 0;
                {
                    int col = 0, lastPos = 1000;
                    const Clef clef = score->clefAtEntry (s, m, i, l);
                    for (int ni = (int) e.notes.size() - 1; ni >= 0; --ni)
                        if (score->displayedAccidental (s, m, i, ni, l))
                        {
                            const int pos = staffPosition (e.notes[(size_t) ni].pitch.dia, clef);
                            if (lastPos - pos < 6) ++col; else col = 0;
                            lastPos = pos;
                            pr = std::max (pr, space * ((e.notes[(size_t) ni].parentheses ? 2.2f : 1.4f) + 1.1f * (float) col));
                        }
                }
                // a second in a chord puts a head on the left of a down stem
                bool second = false;
                for (size_t ni = 1; ni < e.notes.size(); ++ni)
                    if (e.notes[ni].pitch.dia - e.notes[ni - 1].pitch.dia == 1) second = true;
                if (second) pr += headWidth() * 0.5f;
                if (e.clefBefore) pr += space * 3.0f;
                pre[k] = std::max (pre[k], pr);
                post[k] = std::max (post[k], (float) e.dots * space * 0.7f + (second ? headWidth() * 0.5f : 0.0f));
                float w;
                if (e.grace)
                    w = space * 1.7f;
                else
                {
                    const double d = (double) std::max<Tick> (e.duration(), PPQ / 16);
                    w = space * (1.1f + 2.0f * (float) std::sqrt (d / (double) PPQ)) * scale * stretch * noteSpacing;
                    // never closer than a head, a flag and a gap, or a dynamic's width
                    float least = headWidth() + space * (e.value <= 4 && ! e.rest ? 1.0f : 0.5f);
                    if (e.dynamic) least = std::max (least, space * (0.9f + 0.85f * (float) std::strlen (dynamicName (*e.dynamic))));
                    w = std::max (w, least);
                }
                auto it = spacing.find (k);
                spacing[k] = (it == spacing.end()) ? w : std::min (it->second, w);
            }
        }

    // Grid cursor: in the entry frame the empty part of the measure gets a column on each grid line,
    // so the insertion bar has somewhere to stand on every step
    if (mg.frame && editor != nullptr)
    {
        const Tick step = editor->cursorStep (m);
        const Tick have = score->contentLength (cur.staff, m, cur.layer);
        if (step > 0 && step < cap && have < cap)
        {
            Tick shown = step;
            while ((cap - have) / shown > 32) shown *= 2;
            const double d = (double) std::max<Tick> (shown, PPQ / 16);
            const float w = std::max (space * 1.7f, space * (0.9f + 1.3f * (float) std::sqrt (d / (double) PPQ)) * scale * stretch * noteSpacing);
            for (Tick t = have; t < cap; t = (t / shown + 1) * shown)
            {
                const Key k { t, 0 };
                auto it = spacing.find (k);
                spacing[k] = (it == spacing.end()) ? w : std::min (it->second, w);
            }
        }
    }

    float cx = x + hx;
    mg.firstNoteX = cx;
    std::map<Key, float> colX;
    for (auto& [k, w] : spacing)
    {
        cx += pre[k];
        colX[k] = cx;
        if (k.order == 0) mg.tickX.push_back ({ k.tick, cx });
        cx += w + post[k];
        springs += w / stretch;
    }
    if (spacing.empty())
    {
        cx += space * 5.0f * scale * stretchEmpty;
        springsEmpty += space * 5.0f * scale;
    }
    cx += space * 0.6f;
    if (info.repeatEnd) cx += space * 1.4f;
    mg.width = std::max (cx - x, space * 6.0f);
    if (mg.tickX.empty() || mg.tickX.front().first > 0) mg.tickX.insert (mg.tickX.begin(), { 0, mg.firstNoteX });
    mg.tickX.push_back ({ cap, x + mg.width });

    mg.entries.resize ((size_t) nStaves);
    for (int s = 0; s < nStaves; ++s)
        for (int l = 0; l < kLayers; ++l)
            for (const auto& k : entryKeys[(size_t) s][(size_t) l])
            {
                EntryGeom eg;
                eg.x = colX[k];
                mg.entries[(size_t) s][(size_t) l].push_back (eg);
            }
    return mg;
}

void StaffView::computeSpacing()
{
    // How far music reaches above and below each staff, in staff steps from the middle line.
    const int nStaves = (int) score->staves.size();
    std::vector<int> above ((size_t) nStaves, 4), below ((size_t) nStaves, 4);
    std::vector<bool> dyn ((size_t) nStaves, false);
    for (int s = 0; s < nStaves; ++s)
        for (int m = 0; m < score->numMeasures(); ++m)
            for (int l = 0; l < kLayers; ++l)
            {
                const auto& es = score->staves[(size_t) s].measures[(size_t) m].layers[(size_t) l];
                for (int i = 0; i < (int) es.size(); ++i)
                {
                    const auto& e = es[(size_t) i];
                    if (e.dynamic) dyn[(size_t) s] = true;
                    if (e.rest || e.notes.empty()) continue;
                    const Clef c = score->clefAtEntry (s, m, i, l);
                    const int hi = staffPosition (e.notes.back().pitch.dia, c);
                    const int lo = staffPosition (e.notes.front().pitch.dia, c);
                    const bool up = autoStemUp (e, c, layerStemRule (score->staves[(size_t) s].measures[(size_t) m], l));
                    const int stem = e.value <= 6 ? 7 : 0;
                    const int marks = 2 * ((e.staccato ? 1 : 0) + (e.tenuto ? 1 : 0) + (e.accent ? 1 : 0));
                    above[(size_t) s] = std::max (above[(size_t) s], hi + (up ? stem : marks) + 1);
                    below[(size_t) s] = std::max (below[(size_t) s], -lo + (up ? marks : stem) + 1);
                }
            }
    for (int s = 0; s < nStaves && s < (int) octSpans.size(); ++s)
        for (const auto& lay : octSpans[(size_t) s])
            for (const auto& sp : lay)
            {
                if (sp.shift > 0) above[(size_t) s] += 4;
                else below[(size_t) s] += 4;
                break;
            }
    if (editor && editor->frameActive())
    {
        // leave room for the crossbar where it is
        const auto c = editor->cursor();
        const int pos = staffPosition (c.dia - 7 * cursorOctave(), score->clefAtEntry (c.staff, c.measure, c.entry, c.layer));
        above[(size_t) c.staff] = std::max (above[(size_t) c.staff], pos + 2);
        below[(size_t) c.staff] = std::max (below[(size_t) c.staff], -pos + 2);
    }

    // rows top to bottom (others' staves are ordered by rank; see OthersIn)
    std::vector<int> order = rows;
    if ((int) order.size() != nStaves)
    {
        order.clear();
        for (int s = 0; s < nStaves; ++s) order.push_back (s);
    }
    const int first = order.front(), lastRow = order.back();
    middleY.assign ((size_t) nStaves, 0.0f);
    const float top = space * 4.0f + std::max (8.0f, (float) above[(size_t) first] * 0.5f + 2.0f) * space * 0.5f + space * 2.5f;
    middleY[(size_t) first] = top;
    for (size_t k = 1; k < order.size(); ++k)
    {
        const int s = order[k], p = order[k - 1];
        const float need = ((float) below[(size_t) p] + (float) above[(size_t) s]) * 0.5f * space + space * (dyn[(size_t) p] ? 5.0f : 3.0f);
        middleY[(size_t) s] = middleY[(size_t) p] + std::max (space * 13.0f, need);
    }
    stavesBottom = middleY[(size_t) lastRow] + std::max (space * 6.0f, (float) below[(size_t) lastRow] * 0.5f * space + space * (dyn[(size_t) lastRow] ? 5.5f : 3.0f));
    // centre the staves in the room above the velocity lane, so the margins match
    const float room = (float) getHeight() - laneHeight();
    const float topInk = middleY[(size_t) first] - std::max (8.0f, (float) above[(size_t) first] * 0.5f + 2.0f) * space * 0.5f - space * 2.5f;
    const float shift = (room - (stavesBottom - topInk)) * 0.5f - topInk;
    if (shift > 0)
    {
        for (auto& y : middleY) y += shift;
        stavesBottom += shift;
    }
    spacingDirty = false;
    spacingMeasure = editor ? editor->cursor().measure : -1;
    spacingFrame = editor ? editor->frameActive() : false;
}

void StaffView::computeLayout()
{
    OthersIn in (*this);
    computeLayoutInner();
}

void StaffView::computeLayoutInner()
{
    geo = {};
    if (! score) return;
    const int nStaves = (int) score->staves.size();
    // Staves move apart only when the entry frame moves on or closes, so they
    // stay still while you type.
    const bool frameNow = editor ? editor->frameActive() : false;
    const int measureNow = editor ? editor->cursor().measure : -1;
    if (spacingDirty || (int) middleY.size() != nStaves || measureNow != spacingMeasure || frameNow != spacingFrame)
        computeSpacing();

    // staff names on the left when there is more than one track
    labelWidth = 0;
    if (! others.empty())
    {
        const juce::Font f (juce::FontOptions (12.0f, juce::Font::bold));
        auto w = [&] (const juce::String& t) { return juce::GlyphArrangement::getStringWidth (f, t); };
        labelWidth = w (ownLabel);
        for (auto& o : others) labelWidth = std::max (labelWidth, w (o.label));
        labelWidth = juce::jlimit (40.0f, 150.0f, labelWidth + 16.0f);
    }
    const float left = labelWidth + space * (nStaves > 1 ? 3.0f : 1.5f);
    // Short music is spread out to fill the width, with the same margin on both sides.
    float x = left;
    for (int pass = 0; pass < 2; ++pass)
    {
        if (pass == 0) stretch = stretchEmpty = 1.0f;
        springs = springsEmpty = 0;
        geo.measures.clear();
        x = left;
        for (int m = 0; m < score->numMeasures(); ++m)
        {
            auto mg = layoutMeasure (m, x, m == 0);
            x += mg.width;
            geo.measures.push_back (std::move (mg));
        }
        const float room = (float) getWidth() - left - x;
        if (pass > 0 || room <= 1.0f || springs + springsEmpty <= 0) break;
        // spread evenly up to a little; past that only empty measures widen, so notes stay close together
        constexpr float maxMusic = 1.35f;
        const float even = 1.0f + room / (springs + springsEmpty);
        if (even <= maxMusic || springsEmpty <= 0)
            stretch = stretchEmpty = juce::jmin (maxMusic, even);
        else
        {
            stretch = maxMusic;
            stretchEmpty = juce::jmin (12.0f, 1.0f + (room - (maxMusic - 1.0f) * springs) / springsEmpty);
        }
    }
    geo.totalWidth = x + left;
    geo.totalHeight = stavesBottom;

    velocities = computeVelocities (*score);
    for (int m = 0; m < (int) geo.measures.size(); ++m)
        for (int s = 0; s < nStaves; ++s)
        {
            for (int l = 0; l < kLayers; ++l)
                computeStems (s, m, l);
            // layers that meet on one note or a step apart: the stem-up note moves to the right
            if (separateLayers (s, m))
                for (int l = 0; l < kLayers; ++l)
                    computeStems (s, m, l);
        }
}

// Notes of two layers at the same time on one staff, the classical way: a unison of the same notehead
// (and dots) shares one head with a stem each way; a unison of different noteheads or dots, a whole-note
// unison, a second, or voices that cross put the stem-up note just to the right. True if anything moved.
bool StaffView::separateLayers (int s, int m)
{
    const auto& sm = score->staves[(size_t) s].measures[(size_t) m];
    if (! sm.multiLayer()) return false;
    auto& egs = geo.measures[(size_t) m].entries[(size_t) s];
    const float hw = headWidth();
    bool moved = false;
    for (int a = 0; a < kLayers; ++a)
        for (int b = 0; b < kLayers; ++b)
        {
            if (a == b) continue;
            const auto& ea = sm.layers[(size_t) a];
            const auto& eb = sm.layers[(size_t) b];
            Tick ta = 0;
            for (int i = 0; i < (int) ea.size(); ta += ea[(size_t) i].duration(), ++i)
            {
                const auto& up = ea[(size_t) i];
                auto& gu = egs[(size_t) a][(size_t) i];
                if (up.rest || up.grace || up.notes.empty() || ! gu.stemUp) continue;
                Tick tb = 0;
                for (int j = 0; j < (int) eb.size(); tb += eb[(size_t) j].duration(), ++j)
                {
                    if (tb < ta) continue;
                    if (tb > ta) break;
                    const auto& dn = eb[(size_t) j];
                    const auto& gd = egs[(size_t) b][(size_t) j];
                    if (dn.rest || dn.grace || dn.notes.empty() || gd.stemUp || std::abs (gd.x - gu.x) > 0.5f) continue;
                    const auto& low = up.notes.front().pitch;  // the stem-up note nearest the other layer
                    const auto& high = dn.notes.back().pitch;  // and the stem-down one
                    const int gap = low.dia - high.dia;
                    if (gap > 1) continue; // a third or more apart: no clash
                    const bool shareHead = gap == 0 && low.alter == high.alter && up.value < 7 && dn.value < 7
                                           && headGlyph (up.value) == headGlyph (dn.value) && up.dots == dn.dots
                                           && up.notes.size() == 1 && dn.notes.size() == 1;
                    if (shareHead) continue;
                    gu.x += hw * (gap == 0 && (up.value >= 7 || dn.value >= 7) ? 1.05f : 1.0f);
                    moved = true;
                }
            }
        }
    return moved;
}

void StaffView::computeStems (int s, int m, int l)
{
    auto& mg = geo.measures[(size_t) m];
    const auto& sm = score->staves[(size_t) s].measures[(size_t) m];
    const auto& es = sm.layers[(size_t) l];
    auto& egs = mg.entries[(size_t) s][(size_t) l];
    const float hw = headWidth();
    const int rule = layerStemRule (sm, l);

    auto noteY = [&] (const Entry& e, int idx, int entryIndex) {
        const Clef c = score->clefAtEntry (s, m, entryIndex, l);
        return yForPos (s, staffPosition (e.notes[(size_t) idx].pitch.dia, c));
    };

    for (int i = 0; i < (int) es.size(); ++i)
    {
        const auto& e = es[(size_t) i];
        auto& eg = egs[(size_t) i];
        if (e.rest || e.notes.empty()) continue;
        const float scale = e.grace ? 0.65f : 1.0f;
        eg.stemUp = autoStemUp (e, score->clefAtEntry (s, m, i, l), rule);
        eg.stemX = eg.stemUp ? eg.x + hw * scale - space * 0.06f : eg.x + space * 0.06f;
        const float top = noteY (e, (int) e.notes.size() - 1, i);
        const float bot = noteY (e, 0, i);
        const float len = space * 3.5f * scale;
        eg.stemEndY = eg.stemUp ? top - len : bot + len;
        // stems reach the middle line when notes are far away (one layer only)
        const float midY = mid (s);
        if (rule == 0 && eg.stemUp && eg.stemEndY > midY && ! e.grace) eg.stemEndY = midY;
        if (rule == 0 && ! eg.stemUp && eg.stemEndY < midY && ! e.grace) eg.stemEndY = midY;
    }

    for (const auto& group : beamGroups (*score, s, m, l))
    {
        const bool up = groupStemUp (es, group, score->clefAtEntry (s, m, group.front(), l), rule);
        const int maxBeams = [&] { int b = 1; for (int i : group) b = std::max (b, beamCount (es[(size_t) i].value)); return b; }();
        const float minLen = space * (2.5f + 0.75f * (float) (maxBeams - 1));
        std::vector<float> ext; // furthest notehead in stem direction
        bool flat = false;
        for (int i : group)
        {
            const auto& e = es[(size_t) i];
            auto& eg = egs[(size_t) i];
            eg.stemUp = up;
            eg.beamed = true;
            eg.stemX = up ? eg.x + hw - space * 0.06f : eg.x + space * 0.06f;
            ext.push_back (up ? noteY (e, (int) e.notes.size() - 1, i) : noteY (e, 0, i));
            flat = flat || e.flatBeam;
        }
        const auto& first = egs[(size_t) group.front()];
        const auto& last = egs[(size_t) group.back()];
        const float dx = std::max (1.0f, last.stemX - first.stemX);
        float slope = flat ? 0.0f : (ext.back() - ext.front()) / dx;
        slope = juce::jlimit (-space * 1.0f / dx, space * 1.0f / dx, slope);
        float offset = up ? 1e9f : -1e9f;
        for (size_t k = 0; k < group.size(); ++k)
        {
            const float sx = egs[(size_t) group[k]].stemX;
            const float lineY = slope * (sx - first.stemX);
            const float need = up ? ext[k] - minLen - lineY : ext[k] + minLen - lineY;
            offset = up ? std::min (offset, need) : std::max (offset, need);
        }
        for (int i : group)
        {
            auto& eg = egs[(size_t) i];
            eg.stemEndY = offset + slope * (eg.stemX - first.stemX);
        }
    }
}

void StaffView::ensureCursorVisible()
{
    if (! editor || geo.measures.empty()) return;
    const auto& mg = geo.measures[(size_t) juce::jlimit (0, (int) geo.measures.size() - 1, editor->cursor().measure)];
    const float w = (float) getWidth();
    if (mg.x - scrollX < space * 2)
        scrollX = std::max (0.0f, mg.x - space * 4);
    else if (mg.x + mg.width - scrollX > w - space * 2)
        scrollX = std::max (0.0f, std::min (mg.x - space * 4, mg.x + mg.width - w + space * 6));
    // never past the end of the music (a shorter clip, e.g. after a split, comes back into view)
    scrollX = juce::jlimit (0.0f, std::max (0.0f, geo.totalWidth - w), scrollX);
    // keep the cursor staff on screen vertically
    const float visibleH = (float) getHeight() - laneHeight();
    const float y = mid (editor->cursor().staff);
    if (y - space * 8 - scrollY < 0) scrollY = std::max (0.0f, y - space * 8);
    else if (y + space * 8 - scrollY > visibleH) scrollY = std::max (0.0f, y + space * 8 - visibleH);
    scrollY = juce::jlimit (0.0f, std::max (0.0f, geo.totalHeight - visibleH), scrollY);
}

// ---------------------------------------------------------------- painting

void StaffView::glyph (juce::Graphics& g, juce::juce_wchar c, float x, float y, float scale)
{
    g.setFont (MusicFont::forStaffSpace (space * scale));
    g.drawSingleLineText (juce::String::charToString (c), juce::roundToInt (x), juce::roundToInt (y));
}

void StaffView::paint (juce::Graphics& g)
{
    g.fillAll (theme.paper);
    if (! score) return;
    OthersIn in (*this);
    computeLayout();
    if (followCursor) ensureCursorVisible();

    g.saveState();
    g.reduceClipRegion (getLocalBounds().withTrimmedBottom ((int) laneHeight()));
    g.addTransform (juce::AffineTransform::translation (-scrollX, -scrollY));

    // frame behind everything
    if (editor && editor->frameActive())
    {
        const int cm = editor->cursor().measure;
        const auto& mg = geo.measures[(size_t) cm];
        const float top = ownTop() - space * 6.0f;
        const float bottom = ownBottom() + space * 6.0f;
        g.setColour (theme.mark().withAlpha (0.07f));
        g.fillRoundedRectangle (juce::Rectangle<float> (mg.x, top, mg.width, bottom - top), space * 0.6f);
        g.setColour (theme.mark());
        g.drawRoundedRectangle (juce::Rectangle<float> (mg.x, top, mg.width, bottom - top), space * 0.6f, 1.5f);
    }
    lineHits.clear();

    const juce::Rectangle<float> visible (scrollX - space * 20, scrollY - space * 20, (float) getWidth() + space * 40, (float) getHeight() + space * 40);
    if (! geo.measures.empty())
    {
        const float x0 = geo.measures.front().x, x1 = geo.measures.back().x + geo.measures.back().width;
        drawStaffLines (g, x0, x1);
        g.setColour (theme.ink);
        const float top = rowTop() - space * 2.0f;
        const float bottom = rowBottom() + space * 2.0f;
        g.fillRect (juce::Rectangle<float> (x0 - space * 0.08f, top, space * 0.16f, bottom - top));
        // a brace for each track that has more than one staff
        for (int grp = -1; grp < (int) others.size(); ++grp)
        {
            float bt = 1e9f, bb = -1e9f;
            int count = 0;
            for (int s = 0; s < (int) groupOf.size() && s < (int) middleY.size(); ++s)
                if (groupOf[(size_t) s] == grp) { bt = std::min (bt, mid (s)); bb = std::max (bb, mid (s)); ++count; }
            if (count < 2) continue;
            bt -= space * 2.0f;
            bb += space * 2.0f;
            // the brace glyph is one staff tall: stretch it vertically to span the staves
            const float k = (bb - bt) / (space * 4.0f);
            const float bx = x0 - space * 1.3f;
            int braceStaff = -1;
            for (int s = 0; s < (int) groupOf.size() && braceStaff < 0; ++s)
                if (groupOf[(size_t) s] == grp) braceStaff = s;
            g.setColour (grp < 0 ? theme.ink : otherInk (braceStaff));
            g.saveState();
            g.addTransform (juce::AffineTransform::scale (0.6f + 0.4f * k, k, bx + space, bb));
            glyph (g, Glyph::brace, bx, bb);
            g.restoreState();
        }
        g.setColour (theme.ink);
        for (int m = 0; m < (int) geo.measures.size(); ++m)
        {
            const auto& mg = geo.measures[(size_t) m];
            if (mg.x + mg.width < visible.getX() || mg.x > visible.getRight()) continue;
            drawMeasure (g, m);
        }
    }
    drawTiesAndSlurs (g);
    drawOctaveLines (g);
    drawPicked (g);
    drawCursor (g);
    drawLoops (g);
    drawPlayhead (g);

    if (drag == Drag::Select)
    {
        const auto r = juce::Rectangle<float> (dragStart, dragNow).translated (scrollX, scrollY);
        // while dragging, only a faint dotted outline of the area (the music turns the selection colour as it's caught)
        juce::Path p, d;
        p.addRectangle (r);
        const float dash[] = { 1.0f, 3.0f };
        juce::PathStrokeType (1.0f).createDashedStroke (d, p, dash, 2);
        g.setColour (theme.selection().withAlpha (0.6f));
        g.fillPath (d);
    }
    g.restoreState();
    drawLabels (g);

    if (! (editor && editor->frameActive()))
    {
        g.setColour (theme.muted);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (tool == Tool::Select ? "Select: click or drag over music; Delete asks how" : "Click a measure or press Esc to enter notes",
                    getLocalBounds().withTrimmedBottom ((int) laneHeight()).reduced (10, 6), juce::Justification::topRight);
    }
    drawLane (g);
}

void StaffView::drawStaffLines (juce::Graphics& g, float x0, float x1)
{
    const float t = std::max (1.0f, space * 0.11f);
    for (size_t s = 0; s < middleY.size(); ++s)
        for (int l = -2; l <= 2; ++l)
        {
            g.setColour (staffInk ((int) s));
            const float y = mid ((int) s) - (float) l * space;
            g.fillRect (juce::Rectangle<float> (x0, y - t * 0.5f, x1 - x0, t));
        }
}

void StaffView::drawClef (juce::Graphics& g, Clef c, int staff, float x, bool small)
{
    glyph (g, clefGlyph (c), x, yForPos (staff, clefRefPos (c)), small ? 0.75f : 1.0f);
}

void StaffView::drawKeySig (juce::Graphics& g, int fifths, Clef c, int staff, float x)
{
    if (fifths == 0 || c == Clef::Percussion) return;
    static const int sharps[7] = { 3, 0, 4, 1, 5, 2, 6 };
    static const int flats[7] = { 6, 2, 5, 1, 4, 0, 3 };
    const int middle = clefMiddleLine (c);
    const int lo = fifths > 0 ? -1 : -3;
    for (int i = 0; i < std::min (7, std::abs (fifths)); ++i)
    {
        const int step = fifths > 0 ? sharps[i] : flats[i];
        int pos = ((step - middle) % 7 + 7) % 7; // 0..6
        while (pos > lo + 6) pos -= 7;
        while (pos < lo) pos += 7;
        glyph (g, fifths > 0 ? Glyph::sharp : Glyph::flat, x + (float) i * space * 1.0f, yForPos (staff, pos));
    }
}

// A time signature as pieces drawn side by side: stacked fractions ("2+3" over "8"), and signs or
// whole terms between them on the middle line ("+", "×", "2"). A plain meter is one fraction.
namespace
{
struct MeterPiece
{
    std::string top, bottom; // a fraction
    std::string middle;      // or this on the middle line
};

std::vector<MeterPiece> meterPieces (const TimeSig& t)
{
    if (t.text.empty()) return { { std::to_string (t.num), std::to_string (t.den), {} } };
    std::vector<MeterPiece> out;
    auto strip = [] (std::string x) {
        while (x.size() > 2 && x.front() == '(' && x.back() == ')')
        {
            int depth = 0;
            bool wraps = true;
            for (size_t k = 0; k + 1 < x.size(); ++k)
            {
                depth += x[k] == '(' ? 1 : x[k] == ')' ? -1 : 0;
                if (depth == 0) { wraps = false; break; }
            }
            if (! wraps) break;
            x = x.substr (1, x.size() - 2);
        }
        return x;
    };
    auto addTerm = [&] (const std::string& term) {
        // one fraction bar outside brackets: a stacked fraction
        int depth = 0, bars = 0;
        size_t at = 0;
        const auto inner = strip (term);
        for (size_t k = 0; k < inner.size(); ++k)
        {
            depth += inner[k] == '(' ? 1 : inner[k] == ')' ? -1 : 0;
            if (depth == 0 && inner[k] == '/') { ++bars; at = k; }
        }
        if (bars == 1) out.push_back ({ strip (inner.substr (0, at)), strip (inner.substr (at + 1)), {} });
        else out.push_back ({ {}, {}, term });
    };
    int depth = 0;
    size_t start = 0;
    const auto& x = t.text;
    for (size_t k = 0; k < x.size(); ++k)
    {
        depth += x[k] == '(' ? 1 : x[k] == ')' ? -1 : 0;
        if (depth == 0 && k > start && (x[k] == '+' || x[k] == '-' || x[k] == '*' || x[k] == ':'))
        {
            addTerm (x.substr (start, k - start));
            out.push_back ({ {}, {}, std::string (1, x[k]) });
            start = k + 1;
        }
    }
    addTerm (x.substr (start));
    return out;
}

juce::String meterGlyphs (const std::string& x)
{
    juce::String g;
    for (char c : x)
    {
        juce::juce_wchar w = 0;
        if (c >= '0' && c <= '9') w = (juce::juce_wchar) (Glyph::timeSig0 + (c - '0'));
        else if (c == '+') w = 0xE08C;
        else if (c == '-') w = 0xE090;
        else if (c == '*') w = 0xE091;
        else if (c == '/') w = 0xE08E;
        else if (c == '(') w = 0xE094;
        else if (c == ')') w = 0xE095;
        else if (c == ':') w = 0xF7; // ÷ (from the text font, below)
        if (w) g << juce::String::charToString (w);
    }
    return g;
}
} // namespace

float timeSignatureWidth (const TimeSig& t, float space)
{
    if (t.text.empty() && t.num < 10 && t.den < 10) return space * 2.8f; // as before for the usual meters
    const auto font = MusicFont::forStaffSpace (space);
    float w = 0;
    for (const auto& p : meterPieces (t))
    {
        if (! p.middle.empty())
            w += juce::GlyphArrangement::getStringWidth (font, meterGlyphs (p.middle)) + space * 0.4f;
        else
            w += std::max (juce::GlyphArrangement::getStringWidth (font, meterGlyphs (p.top)),
                           juce::GlyphArrangement::getStringWidth (font, meterGlyphs (p.bottom))) + space * 0.4f;
    }
    return w + space * 0.8f;
}

void drawTimeSignature (juce::Graphics& g, const TimeSig& t, float space, float x, float middleLineY)
{
    const auto font = MusicFont::forStaffSpace (space);
    auto draw = [&] (const juce::String& glyphs, float cx, float y) {
        // The division sign is not a music glyph: draw that one sign in the text font, the rest in the music font
        float w = juce::GlyphArrangement::getStringWidth (font, glyphs);
        float dx = cx - w * 0.5f;
        for (auto ch : glyphs)
        {
            const auto one = juce::String::charToString (ch);
            if (ch == 0xF7)
            {
                g.setFont (juce::Font (juce::FontOptions (space * 2.4f)));
                const float cw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), one);
                g.drawSingleLineText (one, juce::roundToInt (dx), juce::roundToInt (y + space * 0.8f));
                dx += cw;
                continue;
            }
            g.setFont (font);
            g.drawSingleLineText (one, juce::roundToInt (dx), juce::roundToInt (y));
            dx += juce::GlyphArrangement::getStringWidth (font, one);
        }
    };
    const float topY = middleLineY - space, bottomY = middleLineY + space, midY = middleLineY;
    if (t.text.empty() && t.num < 10 && t.den < 10)
    {
        draw (meterGlyphs (std::to_string (t.num)), x + space * 1.1f, topY);
        draw (meterGlyphs (std::to_string (t.den)), x + space * 1.1f, bottomY);
        return;
    }
    float px = x + space * 0.2f;
    for (const auto& p : meterPieces (t))
    {
        if (! p.middle.empty())
        {
            const auto gl = meterGlyphs (p.middle);
            const float w = juce::GlyphArrangement::getStringWidth (font, gl) + space * 0.4f;
            draw (gl, px + w * 0.5f, midY);
            px += w;
            continue;
        }
        const auto top = meterGlyphs (p.top), bottom = meterGlyphs (p.bottom);
        const float w = std::max (juce::GlyphArrangement::getStringWidth (font, top), juce::GlyphArrangement::getStringWidth (font, bottom)) + space * 0.4f;
        draw (top, px + w * 0.5f, topY);
        draw (bottom, px + w * 0.5f, bottomY);
        px += w;
    }
}

float StaffView::timeSigWidth (const TimeSig& t) const
{
    return timeSignatureWidth (t, space);
}

void StaffView::drawTimeSig (juce::Graphics& g, const TimeSig& t, int staff, float x)
{
    drawTimeSignature (g, t, space, x, yForPos (staff, 0));
}

void StaffView::drawBarline (juce::Graphics& g, int m, float x)
{
    const auto& info = score->measures[(size_t) m];
    const float top = rowTop() - space * 2.0f;
    const float bottom = rowBottom() + space * 2.0f;
    const float thin = std::max (1.0f, space * 0.16f), thick = space * 0.5f;

    auto line = [&] (float lx, float w) { g.fillRect (juce::Rectangle<float> (lx - w, top, w, bottom - top)); };
    auto dots = [&] (float dx) {
        for (size_t s = 0; s < middleY.size(); ++s)
            for (int p : { 1, -1 })
                g.fillEllipse (dx - space * 0.25f, yForPos ((int) s, p) - space * 0.25f, space * 0.5f, space * 0.5f);
    };

    if (info.repeatEnd)
    {
        line (x, thick);
        line (x - thick - space * 0.4f, thin);
        dots (x - thick - space * 1.0f);
        return;
    }
    switch (info.barline)
    {
        case Barline::Single: line (x, thin); break;
        case Barline::Double: line (x, thin); line (x - space * 0.5f, thin); break;
        case Barline::Final: line (x, thick); line (x - thick - space * 0.4f, thin); break;
        case Barline::Thick: line (x, thick); break;
        case Barline::Dashed:
            for (float y = top; y < bottom; y += space * 0.8f)
                g.fillRect (juce::Rectangle<float> (x - thin, y, thin, std::min (space * 0.5f, bottom - y)));
            break;
        case Barline::Dotted:
            for (float y = top + space * 0.5f; y < bottom; y += space)
                g.fillEllipse (x - space * 0.15f, y - space * 0.1f, space * 0.25f, space * 0.25f);
            break;
        case Barline::Invisible:
        default: break;
    }
}

void StaffView::drawMeasure (juce::Graphics& g, int m)
{
    const auto& mg = geo.measures[(size_t) m];
    const auto& info = score->measures[(size_t) m];
    const int nStaves = (int) score->staves.size();

    // measure number
    g.setColour (theme.muted);
    g.setFont (juce::FontOptions (space * 1.2f));
    g.drawText (juce::String (m + 1), juce::Rectangle<float> (mg.x + 2, rowTop() - space * 5.0f, space * 4, space * 1.5f),
                juce::Justification::centredLeft);
    g.setColour (theme.ink);

    // header
    const bool sysStart = mg.systemStart;
    float hx = mg.x + space * 0.8f;
    bool clefHere = sysStart;
    for (int s = 0; s < nStaves; ++s)
        if (score->staves[(size_t) s].measures[(size_t) m].clefChange) clefHere = true;
    // clef changes, key and time signatures can be picked (and deleted); the opening clefs can be picked to change them
    auto staffBox = [this] (int s, float x, float w) {
        return juce::Rectangle<float> (x - space * 0.3f, yForPos (s, 4) - space * 1.2f, w + space * 0.6f, space * 6.4f);
    };
    auto headerHit = [&] (int kind, int s, juce::Rectangle<float> box) {
        const auto c = box.getCentre();
        addHit (kind, s, 0, m, -1, m, -1, box, c, c, c, c, false);
    };
    if (clefHere)
    {
        const float w = sysStart ? clefWidth() : space * 2.8f;
        for (int s = 0; s < nStaves; ++s)
            if (sysStart || score->staves[(size_t) s].measures[(size_t) m].clefChange)
            {
                const bool change = score->staves[(size_t) s].measures[(size_t) m].clefChange.has_value();
                // the opening clef of each staff can be picked too (to change it, not to delete it)
                const bool pickable = (change && m > 0) || m == 0;
                g.setColour (pickable && isPicked (6, s, 0, m, -1) ? theme.selection() : staffInk (s));
                drawClef (g, score->clefAt (s, m), s, hx, ! sysStart);
                if (pickable) headerHit (6, s, staffBox (s, hx, w - space * 0.6f));
            }
        hx += w;
    }
    if ((sysStart && score->keyAt (m) != 0) || info.keyFifths)
    {
        const int k = score->keyAt (m);
        const float w = (float) std::abs (k) * space * 1.0f + (k != 0 ? space * 0.6f : 0.0f);
        // a key change, or the opening key if it isn't C major (deleting that one goes back to C major)
        const bool pickable = m > 0 ? info.keyFifths.has_value() : (score->keyFifths != 0 || score->keyName > 0);
        for (int s = 0; s < nStaves; ++s)
        {
            g.setColour (pickable && isPicked (8, s, 0, m, -1) ? theme.selection() : staffInk (s));
            drawKeySig (g, k, score->clefAt (s, m), s, hx);
            if (pickable && (m > 0 || sysStart)) headerHit (8, s, staffBox (s, hx, std::max (w, space * 1.6f) - space * 0.4f));
        }
        hx += w;
    }
    if ((m == 0) || info.timeSig)
    {
        for (int s = 0; s < nStaves; ++s)
        {
            g.setColour (m > 0 && isPicked (7, s, 0, m, -1) ? theme.selection() : staffInk (s));
            drawTimeSig (g, score->timeSigAt (m), s, hx);
            if (m > 0) headerHit (7, s, staffBox (s, hx, timeSigWidth (score->timeSigAt (m)) - space * 0.6f));
        }
        hx += timeSigWidth (score->timeSigAt (m));
    }
    g.setColour (theme.ink);
    if (info.repeatStart)
    {
        const float top = rowTop() - space * 2.0f, bottom = rowBottom() + space * 2.0f;
        g.fillRect (juce::Rectangle<float> (hx - space * 0.6f, top, space * 0.5f, bottom - top));
        g.fillRect (juce::Rectangle<float> (hx + space * 0.2f, top, std::max (1.0f, space * 0.16f), bottom - top));
        for (int s = 0; s < nStaves; ++s)
            for (int p : { 1, -1 })
                g.fillEllipse (hx + space * 0.7f, yForPos (s, p) - space * 0.25f, space * 0.5f, space * 0.5f);
    }

    // ending bracket
    if (info.endingMask != 0)
    {
        const float y = rowTop() - space * 6.5f;
        juce::String label;
        for (int b = 0; b < 8; ++b)
            if (info.endingMask & (1u << b)) label << (label.isEmpty() ? "" : ", ") << (b + 1);
        g.drawLine (mg.x + space * 0.3f, y, mg.x + mg.width - space * 0.3f, y, std::max (1.0f, space * 0.13f));
        const bool startsHere = m == 0 || score->measures[(size_t) m - 1].endingMask != info.endingMask;
        if (startsHere)
        {
            g.drawLine (mg.x + space * 0.3f, y, mg.x + space * 0.3f, y + space * 2.0f, std::max (1.0f, space * 0.13f));
            g.setFont (juce::FontOptions (space * 1.4f));
            g.drawText (label + ".", juce::Rectangle<float> (mg.x + space * 0.7f, y, space * 6, space * 1.8f), juce::Justification::centredLeft);
        }
    }

    for (int s = 0; s < nStaves; ++s)
        for (int l = kLayers - 1; l >= 0; --l)
        {
            for (int i = 0; i < (int) score->staves[(size_t) s].measures[(size_t) m].layers[(size_t) l].size(); ++i)
                drawEntry (g, s, m, l, i);
            drawBeams (g, s, m, l);
            drawTuplets (g, s, m, l);
        }

    // overfull measure warning
    for (int s = 0; s < std::min (nStaves, ownCount); ++s)
        for (int l = 0; l < kLayers; ++l)
            if (score->contentLength (s, m, l) > score->measureCapacity (m))
            {
                g.setColour (juce::Colour (0xffd23c3c).withAlpha (0.2f));
                g.fillRect (juce::Rectangle<float> (mg.x, mid (s) - space * 2, mg.width, space * 4));
            }

    g.setColour (theme.ink);
    drawBarline (g, m, mg.x + mg.width);
}

juce::Colour StaffView::entryColour (int s, int m, int l, int i, const Entry& e, bool forMarks) const
{
    if (isOther (s)) return e.hidden ? theme.hidden.withAlpha (0.4f) : otherInk (s);
    // the note(s) a picked mark belongs to take the selection colour
    if (! forMarks && picked.active && picked.kind <= 9 && picked.staff == s && picked.layer == l
        && ((m == picked.span.m0 && i == picked.span.i0) || (picked.kind <= 5 && m == picked.span.m1 && i == picked.span.i1)))
        return theme.selection();
    if (editor && editor->selection().active)
    {
        const Tick t = score->measureStart (m) + score->onsetOf (s, m, l, i);
        if (editor->selection().contains (s, t)) return theme.selection();
    }
    if (e.hidden) return theme.hidden;
    if (layerDimmed (l)) return theme.ink.withAlpha (0.42f);
    return theme.ink;
}

void StaffView::drawEntry (juce::Graphics& g, int s, int m, int l, int i)
{
    const auto& sm = score->staves[(size_t) s].measures[(size_t) m];
    const auto& e = sm.layers[(size_t) l][(size_t) i];
    const auto& eg = geo.measures[(size_t) m].entries[(size_t) s][(size_t) l][(size_t) i];
    const Clef clef = score->clefAtEntry (s, m, i, l);
    const float sc = e.grace ? 0.65f : 1.0f;
    const float hw = headWidth() * sc;
    const int rule = layerStemRule (sm, l);
    // the notes take the selection colour when a picked mark belongs to them; the marks themselves don't
    const auto noteCol = entryColour (s, m, l, i, e);
    const auto markCol = entryColour (s, m, l, i, e, true);
    g.setColour (markCol);

    if (e.clefBefore)
    {
        // pre-space includes the clef; draw it just left of any accidentals
        float clefX = eg.x - space * 3.0f;
        for (int ni = 0; ni < (int) e.notes.size(); ++ni)
            if (score->displayedAccidental (s, m, i, ni, l)) { clefX -= space * 1.4f; break; }
        if (isPicked (6, s, l, m, i)) g.setColour (theme.selection());
        drawClef (g, *e.clefBefore, s, clefX, true);
        const auto box = juce::Rectangle<float> (clefX - space * 0.3f, yForPos (s, 4) - space * 1.2f, space * 2.6f, space * 6.4f);
        addHit (6, s, l, m, i, m, i, box, box.getCentre(), box.getCentre(), box.getCentre(), box.getCentre(), false);
        g.setColour (markCol);
    }

    if (e.dynamic)
    {
        // under the staff, or under the lowest note when it hangs below
        float y = mid (s) + space * 4.6f;
        if (! e.rest && ! e.notes.empty())
            y = std::max (y, yForPos (s, staffPosition (e.notes.front().pitch.dia, clef)) + space * 3.2f);
        const bool sel = isPicked (2, s, l, m, i);
        if (sel) g.setColour (theme.selection());
        glyph (g, Glyph::dynamics[(int) *e.dynamic], eg.x - space * 0.4f, y);
        g.setColour (markCol);
        if (! e.rest && ! e.notes.empty())
        {
            const juce::Point<float> head (eg.x + hw * 0.5f, yForPos (s, staffPosition (e.notes.front().pitch.dia, clef)));
            addHit (2, s, l, m, i, m, i, juce::Rectangle<float> (eg.x - space * 0.6f, y - space * 1.8f, space * 3.4f, space * 2.4f), head, head,
                    { eg.x + space * 0.8f, y - space * 1.6f }, {}, false);
        }
    }
    g.setColour (noteCol);

    if (e.rest)
    {
        int pos = 0;
        if (e.value == 7) pos = 2;
        if (rule > 0) pos += 4;
        if (rule < 0) pos -= 4;
        const bool wholeMeasureRest = sm.layers[(size_t) l].size() == 1 && e.value == 7;
        float rx = eg.x;
        if (wholeMeasureRest)
        {
            const auto& mg = geo.measures[(size_t) m];
            rx = (mg.firstNoteX + mg.x + mg.width) * 0.5f - hw * 0.5f;
        }
        glyph (g, restGlyph (e.value), rx, yForPos (s, pos), sc);
        for (int d = 0; d < e.dots; ++d)
            g.fillEllipse (rx + space * (1.6f + 0.6f * (float) d), yForPos (s, pos + 1) - space * 0.2f, space * 0.4f, space * 0.4f);
        return;
    }

    // noteheads, seconds displaced to the other side of the stem
    std::vector<float> headX (e.notes.size(), eg.x);
    if (eg.stemUp)
    {
        for (size_t k = 1; k < e.notes.size(); ++k)
            if (e.notes[k].pitch.dia - e.notes[k - 1].pitch.dia == 1 && headX[k - 1] == eg.x) headX[k] = eg.x + hw;
    }
    else
    {
        for (int k = (int) e.notes.size() - 2; k >= 0; --k)
            if (e.notes[(size_t) k + 1].pitch.dia - e.notes[(size_t) k].pitch.dia == 1 && headX[(size_t) k + 1] == eg.x)
                headX[(size_t) k] = eg.x - hw;
    }

    int accCol = 0, lastAccPos = 1000;
    for (int k = (int) e.notes.size() - 1; k >= 0; --k)
    {
        const auto& n = e.notes[(size_t) k];
        const int pos = staffPosition (n.pitch.dia, clef);
        const float y = yForPos (s, pos);
        glyph (g, headGlyph (e.value), headX[(size_t) k], y, sc);

        // ledger lines
        const float lw = std::max (1.0f, space * 0.16f);
        for (int ll = 6; ll <= pos; ll += 2)
            g.fillRect (juce::Rectangle<float> (headX[(size_t) k] - space * 0.4f, yForPos (s, ll) - lw * 0.5f, hw + space * 0.8f, lw));
        for (int ll = -6; ll >= pos; ll -= 2)
            g.fillRect (juce::Rectangle<float> (headX[(size_t) k] - space * 0.4f, yForPos (s, ll) - lw * 0.5f, hw + space * 0.8f, lw));

        if (auto acc = score->displayedAccidental (s, m, i, k, l))
        {
            if (lastAccPos - pos < 6) ++accCol; else accCol = 0;
            lastAccPos = pos;
            float ax = std::min (eg.x, headX[(size_t) k]) - space * (1.3f + 1.1f * (float) accCol) * sc;
            if (n.parentheses)
            {
                glyph (g, Glyph::parenRight, ax + space * 0.9f * sc, y, sc);
                glyph (g, accidentalGlyph (*acc), ax, y, sc);
                glyph (g, Glyph::parenLeft, ax - space * 0.6f * sc, y, sc);
            }
            else
                glyph (g, accidentalGlyph (*acc), ax, y, sc);
        }

        // dots sit in a space
        const int dotPos = (pos % 2 == 0) ? pos + 1 : pos;
        float dx = std::max (eg.x, headX[(size_t) k]) + hw + space * 0.45f;
        if (eg.stemUp && e.value <= 4 && ! eg.beamed) dx += space * 0.8f; // clear the flag
        for (int d = 0; d < e.dots; ++d)
            g.fillEllipse (dx + space * 0.6f * (float) d, yForPos (s, dotPos) - space * 0.2f, space * 0.4f, space * 0.4f);
    }

    // stem and flag
    if (e.value <= 6)
    {
        const float yTop = yForPos (s, staffPosition (e.notes.back().pitch.dia, clef));
        const float yBot = yForPos (s, staffPosition (e.notes.front().pitch.dia, clef));
        const float stemW = std::max (1.0f, space * 0.12f);
        if (eg.stemUp)
            g.fillRect (juce::Rectangle<float> (eg.stemX - stemW, eg.stemEndY, stemW, yBot - eg.stemEndY));
        else
            g.fillRect (juce::Rectangle<float> (eg.stemX, yTop, stemW, eg.stemEndY - yTop));
        const int beams = beamCount (e.value);
        if (beams > 0 && ! eg.beamed)
            glyph (g, eg.stemUp ? Glyph::flagUp[beams - 1] : Glyph::flagDown[beams - 1],
                   eg.stemUp ? eg.stemX - stemW : eg.stemX, eg.stemEndY, sc);
        if (e.grace && e.graceSlash)
        {
            // slash through the stem
            const float sy = eg.stemUp ? eg.stemEndY + space * 1.2f : eg.stemEndY - space * 1.2f;
            g.drawLine (eg.stemX - space * 0.7f, sy + space * 0.6f, eg.stemX + space * 0.9f, sy - space * 0.6f, stemW);
        }
    }

    // articulations on the notehead side, away from the stem
    {
        const bool above = ! eg.stemUp;
        const int endPos = staffPosition ((above ? e.notes.back() : e.notes.front()).pitch.dia, clef);
        int pos = above ? endPos + 2 : endPos - 2;
        if (pos % 2 == 0) pos += above ? 1 : -1; // in a space
        const float cx = eg.x + hw * 0.5f - space * 0.5f;
        const juce::Point<float> head (eg.x + hw * 0.5f, yForPos (s, endPos));
        auto place = [&] (int kind, juce::juce_wchar up, juce::juce_wchar down) {
            const float gy = yForPos (s, pos);
            g.setColour (isPicked (kind, s, l, m, i) ? theme.selection() : markCol);
            glyph (g, above ? up : down, cx, gy, sc);
            g.setColour (noteCol);
            const auto box = juce::Rectangle<float> (cx - space * 0.2f, gy - space * 0.9f, space * 1.4f, space * 1.8f);
            addHit (kind, s, l, m, i, m, i, box, head, head, { box.getCentreX(), above ? box.getBottom() - space * 0.3f : box.getY() + space * 0.3f }, {}, false);
            pos += above ? 2 : -2;
        };
        if (e.staccato) place (3, Glyph::staccatoAbove, Glyph::staccatoBelow);
        if (e.tenuto) place (4, Glyph::tenutoAbove, Glyph::tenutoBelow);
        if (e.accent) place (5, Glyph::accentAbove, Glyph::accentBelow);
    }
}

void StaffView::drawBeams (juce::Graphics& g, int s, int m, int l)
{
    const auto& es = score->staves[(size_t) s].measures[(size_t) m].layers[(size_t) l];
    const auto& egs = geo.measures[(size_t) m].entries[(size_t) s][(size_t) l];
    for (const auto& group : beamGroups (*score, s, m, l))
    {
        const bool up = egs[(size_t) group.front()].stemUp;
        const float thick = space * 0.5f, gap = space * 0.75f;
        const float sw = std::max (1.0f, space * 0.12f);
        // a beam from note a to note b. Like a flag, each note owns the beam to its right, from its stem to the
        // midpoint towards the next note; the half after that midpoint is shared, so it only takes a colour
        // both notes have (a lone selected note never colours the beam to its left)
        auto beamAt = [&] (size_t a, size_t b, int level) {
            const auto& ea = egs[(size_t) group[a]];
            const auto& eb = egs[(size_t) group[b]];
            const float off = (float) level * gap * (up ? 1.0f : -1.0f);
            const float xa = up ? ea.stemX - sw : ea.stemX, xb = up ? eb.stemX : eb.stemX + sw;
            const float ya = ea.stemEndY + off, yb = eb.stemEndY + off;
            const float t = up ? thick : -thick;
            auto yAt = [&] (float x) { return xb > xa ? ya + (yb - ya) * (x - xa) / (xb - xa) : ya; };
            // pieces of one colour are drawn as one shape (no hairline seams between them)
            std::vector<std::tuple<float, float, juce::Colour>> runs;
            auto piece = [&] (float x0, float x1, juce::Colour c) {
                if (x1 <= x0) return;
                if (! runs.empty() && std::get<2> (runs.back()) == c) std::get<1> (runs.back()) = x1;
                else runs.emplace_back (x0, x1, c);
            };
            for (size_t k = a; k < b; ++k)
            {
                const float from = k == a ? xa : egs[(size_t) group[k]].stemX;
                const float to = k + 1 == b ? xb : egs[(size_t) group[k + 1]].stemX;
                const float half = (egs[(size_t) group[k]].stemX + egs[(size_t) group[k + 1]].stemX) * 0.5f;
                const auto mine = entryColour (s, m, l, group[k], es[(size_t) group[k]]);
                const auto next = entryColour (s, m, l, group[k + 1], es[(size_t) group[k + 1]]);
                const auto sel = theme.selection();
                piece (from, half, mine);
                piece (half, to, mine == next ? mine : (mine == sel ? next : mine));
            }
            for (const auto& [x0, x1, c] : runs)
            {
                juce::Path p;
                p.startNewSubPath (x0, yAt (x0));
                p.lineTo (x1, yAt (x1));
                p.lineTo (x1, yAt (x1) + t);
                p.lineTo (x0, yAt (x0) + t);
                p.closeSubPath();
                g.setColour (c);
                g.fillPath (p);
            }
        };
        beamAt (0, group.size() - 1, 0);
        for (int level = 1; level < 4; ++level)
        {
            for (size_t k = 0; k < group.size(); ++k)
            {
                const bool here = beamCount (es[(size_t) group[k]].value) > level;
                if (! here) continue;
                const bool next = k + 1 < group.size() && beamCount (es[(size_t) group[k + 1]].value) > level;
                const bool prev = k > 0 && beamCount (es[(size_t) group[k - 1]].value) > level;
                if (next) beamAt (k, k + 1, level);
                else if (! prev)
                {
                    // partial beam (stub)
                    const auto& ea = egs[(size_t) group[k]];
                    const float dir = (k + 1 < group.size()) ? 1.0f : -1.0f;
                    const float off = (float) level * gap * (up ? 1.0f : -1.0f);
                    const float x = up ? ea.stemX - sw : ea.stemX;
                    const float len = space * 1.1f * dir;
                    g.setColour (entryColour (s, m, l, group[k], es[(size_t) group[k]]));
                    g.fillRect (juce::Rectangle<float> (std::min (x, x + len), ea.stemEndY + off + (up ? 0 : -thick), std::abs (len), thick));
                }
            }
        }
    }
}

void StaffView::drawTuplets (juce::Graphics& g, int s, int m, int l)
{
    const auto& es = score->staves[(size_t) s].measures[(size_t) m].layers[(size_t) l];
    const auto& egs = geo.measures[(size_t) m].entries[(size_t) s][(size_t) l];
    for (int i = 0; i < (int) es.size(); ++i)
    {
        const auto& e = es[(size_t) i];
        if (! e.tupletStart || ! e.tuplet.active()) continue;
        int j = i;
        while (j + 1 < (int) es.size() && es[(size_t) j + 1].tuplet.active() && ! es[(size_t) j + 1].tupletStart
               && j - i + 1 < e.tuplet.actual)
            ++j;
        // the bracket goes on the stem side; for rests use the layer's side
        bool up = egs[(size_t) i].stemUp;
        for (int k = i; k <= j; ++k)
            if (! es[(size_t) k].rest) { up = egs[(size_t) k].stemUp; break; }
        float y = up ? mid (s) - space * 2.5f : mid (s) + space * 2.5f;
        for (int k = i; k <= j; ++k)
        {
            const auto& eg = egs[(size_t) k];
            const auto& ek = es[(size_t) k];
            if (ek.rest || ek.value >= 7) continue;
            const Clef c = score->clefAtEntry (s, m, k, l);
            const float headY = yForPos (s, staffPosition ((up ? ek.notes.back() : ek.notes.front()).pitch.dia, c));
            const float ext = ek.value <= 6 ? eg.stemEndY : headY;
            y = up ? std::min (y, std::min (ext, headY - space)) : std::max (y, std::max (ext, headY + space));
        }
        y += up ? -space * 1.2f : space * 1.2f;
        const float xa = egs[(size_t) i].x - space * 0.3f;
        const float xb = egs[(size_t) j].x + headWidth() + space * 0.3f;
        const float lw = std::max (1.0f, space * 0.12f);
        const float midX = (xa + xb) * 0.5f;
        const float hook = up ? space * 0.8f : -space * 0.8f;
        g.setColour (layerDimmed (l) ? theme.ink.withAlpha (0.42f) : theme.ink);
        g.drawLine (xa, y + hook, xa, y, lw);
        g.drawLine (xa, y, midX - space * 1.0f, y, lw);
        g.drawLine (midX + space * 1.0f, y, xb, y, lw);
        g.drawLine (xb, y, xb, y + hook, lw);
        glyph (g, (juce::juce_wchar) (Glyph::tuplet0 + juce::jlimit (0, 9, e.tuplet.actual)), midX - space * 0.45f, y + space * 0.75f, 0.9f);
    }
}

void StaffView::drawTiesAndSlurs (juce::Graphics& g)
{
    const float lw = std::max (1.0f, space * 0.12f);
    auto curve = [&] (float xa, float ya, float xb, float yb, bool above, float height) {
        juce::Path p;
        const float h = above ? -height : height;
        const float mx = (xa + xb) * 0.5f, my = (ya + yb) * 0.5f;
        p.startNewSubPath (xa, ya);
        p.quadraticTo (mx, my + h * 2.0f, xb, yb);
        p.quadraticTo (mx, my + h * 2.0f - (above ? -lw * 1.6f : lw * 1.6f), xa, ya);
        p.closeSubPath();
        g.fillPath (p);
    };

    for (int s = 0; s < (int) score->staves.size(); ++s)
        for (int l = 0; l < kLayers; ++l)
        {
            // flatten the layer's entries in written order
            struct Ref { int m, i; };
            std::vector<Ref> refs;
            for (int m = 0; m < (int) geo.measures.size(); ++m)
                for (int i = 0; i < (int) score->staves[(size_t) s].measures[(size_t) m].layers[(size_t) l].size(); ++i)
                    refs.push_back ({ m, i });
            auto entryAt = [&] (const Ref& r) -> const Entry& { return score->staves[(size_t) s].measures[(size_t) r.m].layers[(size_t) l][(size_t) r.i]; };
            auto geomAt = [&] (const Ref& r) -> const EntryGeom& { return geo.measures[(size_t) r.m].entries[(size_t) s][(size_t) l][(size_t) r.i]; };

            int slurFrom = -1;
            for (size_t r = 0; r < refs.size(); ++r)
            {
                const auto& e = entryAt (refs[r]);
                const auto& eg = geomAt (refs[r]);
                const Clef clef = score->clefAtEntry (s, refs[r].m, refs[r].i, l);
                g.setColour (entryColour (s, refs[r].m, l, refs[r].i, e, true));

                // ties to the next entry with the same pitch
                if (! e.rest && r + 1 < refs.size())
                {
                    const auto& n2 = entryAt (refs[r + 1]);
                    const auto& eg2 = geomAt (refs[r + 1]);
                    for (int ni = 0; ni < (int) e.notes.size(); ++ni)
                    {
                        const auto& n = e.notes[(size_t) ni];
                        if (! n.tieToNext || n2.rest) continue;
                        bool match = false;
                        for (const auto& m2 : n2.notes) match = match || m2.pitch.midi() == n.pitch.midi();
                        if (! match) continue;
                        const int pos = staffPosition (n.pitch.dia, clef);
                        const bool above = ! eg.stemUp;
                        const float y = yForPos (s, pos) + (above ? -space * 0.5f : space * 0.5f);
                        const float x0 = eg.x + headWidth() + space * 0.2f, x1 = eg2.x - space * 0.2f;
                        const bool tiePicked = isPicked (9, s, l, refs[r].m, refs[r].i) && picked.span.i1 == ni;
                        if (tiePicked) g.setColour (theme.selection());
                        curve (x0, y, x1, y, above, space * 0.5f);
                        if (tiePicked) g.setColour (entryColour (s, refs[r].m, l, refs[r].i, e, true));
                        // the tie's middle picks it (the ends belong to the notes)
                        const float mx0 = x0 + (x1 - x0) * 0.2f, mx1 = x1 - (x1 - x0) * 0.2f;
                        const auto box = juce::Rectangle<float> (mx0, above ? y - space * 0.9f : y - space * 0.1f, std::max (space, mx1 - mx0), space);
                        addHit (9, s, l, refs[r].m, refs[r].i, refs[r].m, ni, box, box.getCentre(), box.getCentre(), box.getCentre(),
                                box.getCentre(), false);
                    }
                }

                if (e.slurStart && ! e.rest) slurFrom = (int) r;
                if (e.slurEnd && slurFrom >= 0 && ! e.rest)
                {
                    const auto& a = refs[(size_t) slurFrom];
                    const auto& ea = entryAt (a);
                    const auto& ega = geomAt (a);
                    const bool above = ! ega.stemUp;
                    const Clef ca = score->clefAtEntry (s, a.m, a.i, l);
                    const auto& na = above ? ea.notes.back() : ea.notes.front();
                    const auto& nb = above ? e.notes.back() : e.notes.front();
                    const float yb = yForPos (s, staffPosition (nb.pitch.dia, clef)) + (above ? -space * 1.2f : space * 1.2f);
                    const float ya = yForPos (s, staffPosition (na.pitch.dia, ca)) + (above ? -space * 1.2f : space * 1.2f);
                    const float span = eg.x - ega.x;
                    const float bend = juce::jlimit (space * 0.8f, space * 2.0f, span * 0.08f);
                    const float xa = ega.x + headWidth() * 0.5f, xb = eg.x + headWidth() * 0.5f;
                    const bool sel = isPicked (1, s, l, a.m, a.i) && picked.span.m1 == refs[r].m && picked.span.i1 == refs[r].i;
                    if (sel) g.setColour (theme.selection());
                    curve (xa, ya, xb, yb, above, bend);
                    const float yMid = (ya + yb) * 0.5f + (above ? -bend : bend);
                    const juce::Point<float> headA (xa, yForPos (s, staffPosition (na.pitch.dia, ca)));
                    const juce::Point<float> headB (xb, yForPos (s, staffPosition (nb.pitch.dia, clef)));
                    addHit (1, s, l, a.m, a.i, refs[r].m, refs[r].i,
                            juce::Rectangle<float> (xa, std::min ({ ya, yb, yMid }) - space * 0.5f, xb - xa, std::abs (std::max ({ ya, yb, yMid }) - std::min ({ ya, yb, yMid })) + space),
                            headA, headB, { xa, ya }, { xb, yb }, true);
                    slurFrom = -1;
                }
            }
        }
}

float StaffView::xForTick (int m, Tick rel) const
{
    const auto& tx = geo.measures[(size_t) m].tickX;
    if (tx.empty()) return geo.measures[(size_t) m].firstNoteX;
    if (rel <= tx.front().first) return tx.front().second;
    for (size_t k = 0; k + 1 < tx.size(); ++k)
        if (rel >= tx[k].first && rel <= tx[k + 1].first)
        {
            const double f = (double) (rel - tx[k].first) / std::max<double> (1.0, (double) (tx[k + 1].first - tx[k].first));
            return tx[k].second + (float) f * (tx[k + 1].second - tx[k].second);
        }
    return tx.back().second;
}

int StaffView::measureAtX (float x) const
{
    for (int m = 0; m < (int) geo.measures.size(); ++m)
        if (x < geo.measures[(size_t) m].x + geo.measures[(size_t) m].width) return m;
    return (int) geo.measures.size() - 1;
}

double StaffView::tickAtX (float x) const
{
    if (geo.measures.empty()) return 0;
    const int m = measureAtX (x);
    const auto& tx = geo.measures[(size_t) m].tickX;
    double rel = 0;
    if (! tx.empty())
    {
        if (x <= tx.front().second) rel = (double) tx.front().first;
        else if (x >= tx.back().second) rel = (double) tx.back().first;
        else
            for (size_t k = 0; k + 1 < tx.size(); ++k)
                if (x >= tx[k].second && x <= tx[k + 1].second)
                {
                    const double f = (x - tx[k].second) / std::max (1.0f, tx[k + 1].second - tx[k].second);
                    rel = (double) tx[k].first + f * (double) (tx[k + 1].first - tx[k].first);
                    break;
                }
    }
    return (double) score->measureStart (m) + rel;
}

int StaffView::cursorOctave() const
{
    // the octave line over the cursor: the entry it's on, else the one before it
    if (! editor) return 0;
    const auto c = editor->cursor();
    if (c.staff < 0 || c.staff >= (int) octShifts.size()) return 0;
    const auto& lay = octShifts[(size_t) c.staff][(size_t) c.layer];
    if (c.measure < 0 || c.measure >= (int) lay.size()) return 0;
    const auto& ms = lay[(size_t) c.measure];
    if (c.entry < (int) ms.size()) return ms[(size_t) c.entry];
    return ms.empty() ? 0 : ms.back();
}

void StaffView::drawCursor (juce::Graphics& g)
{
    if (! editor || ! editor->frameActive()) return;
    const auto c = editor->cursor();
    if (c.measure >= (int) geo.measures.size()) return;
    const auto& mg = geo.measures[(size_t) c.measure];
    const auto& egs = mg.entries[(size_t) c.staff][(size_t) c.layer];
    const auto& es = score->staves[(size_t) c.staff].measures[(size_t) c.measure].layers[(size_t) c.layer];
    float x;
    const Tick step = editor->cursorStep (c.measure);
    const Tick have = score->contentLength (c.staff, c.measure, c.layer), cap = score->measureCapacity (c.measure);
    const bool onGrid = c.entry >= (int) egs.size() && step > 0 && step < cap && have < cap;
    if (c.entry < (int) egs.size())
        x = egs[(size_t) c.entry].x + headWidth() * 0.5f;
    else if (onGrid)
    {
        // grid cursor: on its grid line; small marks under the staff show where else it can go
        x = xForTick (c.measure, have + c.gap) + headWidth() * 0.5f;
        Tick shown = step;
        while ((cap - have) / shown > 32) shown *= 2;
        const auto ts = score->timeSigAt (c.measure);
        const Tick beat = (4 * PPQ / std::max (1, ts.den)) * (ts.isCompound() ? 3 : 1);
        g.setColour (theme.mark().withAlpha (0.4f));
        for (Tick t = have; t < cap; t = (t / shown + 1) * shown)
        {
            const float gx = xForTick (c.measure, t) + headWidth() * 0.5f;
            const float r = (t % std::max<Tick> (1, beat) == 0) ? space * 0.32f : space * 0.2f;
            g.fillEllipse (gx - r, mid (c.staff) + space * 3.2f - r, r * 2, r * 2);
        }
    }
    else if (! egs.empty())
    {
        const Tick content = score->contentLength (c.staff, c.measure, c.layer);
        if (content < score->measureCapacity (c.measure) && c.layer > 0)
            x = xForTick (c.measure, content) + headWidth() * 0.5f;
        else
        {
            const double d = (double) std::max<Tick> (es.back().duration(), PPQ / 16);
            x = egs.back().x + headWidth() + space * (1.0f + 2.3f * (float) std::sqrt (d / (double) PPQ)) * 0.8f;
        }
        x = std::min (x, mg.x + mg.width - space * 1.0f);
    }
    else
        x = (c.layer > 0 ? mg.firstNoteX : mg.firstNoteX) + space * 1.0f;

    const float midY = mid (c.staff);
    const auto col = theme.mark();
    g.setColour (col.withAlpha (0.85f));
    g.fillRect (juce::Rectangle<float> (x - 1.0f, midY - space * 4.5f, 2.0f, space * 9.0f));
    const Clef clef = score->clefAtEntry (c.staff, c.measure, c.entry, c.layer);
    const int pos = staffPosition (c.dia - 7 * cursorOctave(), clef); // written, under an octave line
    const float y = yForPos (c.staff, pos);
    g.fillRect (juce::Rectangle<float> (x - space * 1.4f, y - 1.0f, space * 2.8f, 2.0f));
    // ledger hints for a crossbar outside the staff
    g.setColour (col.withAlpha (0.35f));
    for (int ll = 6; ll <= pos; ll += 2) g.fillRect (juce::Rectangle<float> (x - space * 1.0f, yForPos (c.staff, ll) - 0.5f, space * 2.0f, 1.0f));
    for (int ll = -6; ll >= pos; ll -= 2) g.fillRect (juce::Rectangle<float> (x - space * 1.0f, yForPos (c.staff, ll) - 0.5f, space * 2.0f, 1.0f));

    // mode text in the frame
    g.setColour (col);
    g.setFont (juce::FontOptions (std::max (10.0f, space * 1.1f), juce::Font::bold));
    juce::String mode;
    mode << "Layer " << (c.layer + 1);
    if (editor->insertMode()) mode << "  INSERT";
    if (editor->pendingTuplet().active())
        mode << "  " << editor->pendingTuplet().actual << ":" << editor->pendingTuplet().normal;
    g.drawText (mode, juce::Rectangle<float> (mg.x + space * 0.4f, mid (std::max (0, ownCount - 1)) + space * 4.2f, mg.width + space * 10, space * 1.6f),
                juce::Justification::centredLeft);
}

float StaffView::playheadX (double tick) const
{
    double t = tick;
    for (int m = 0; m < (int) geo.measures.size(); ++m)
    {
        const Tick cap = score->measureCapacity (m);
        if (t < (double) cap || m + 1 == (int) geo.measures.size()) return xForTick (m, (Tick) t);
        t -= (double) cap;
    }
    return 0;
}

juce::Rectangle<float> StaffView::playheadSpan (const Playhead& p) const
{
    // over the staves of that track only
    float top = 1e9f, bottom = -1e9f;
    for (int s = 0; s < (int) middleY.size() && s < (int) groupOf.size(); ++s)
    {
        const int g = groupOf[(size_t) s];
        const bool mine = g < 0 ? p.key == ownKey : (g < (int) others.size() && others[(size_t) g].key == p.key);
        if (! mine) continue;
        top = std::min (top, mid (s) - space * 3.5f);
        bottom = std::max (bottom, mid (s) + space * 3.5f);
    }
    if (top > bottom) return {};
    return { 0, top, 1, bottom - top }; // only the height matters
}

juce::Rectangle<float> StaffView::loopBand (const LoopBracket& l) const
{
    // a band above that track's staves (over its playhead's handle), from its first measure to its last
    if (geo.measures.empty()) return {};
    Playhead p;
    p.key = l.key;
    const auto span = playheadSpan (p);
    if (span.isEmpty()) return {};
    const int n = (int) geo.measures.size();
    const int from = juce::jlimit (0, n - 1, l.from), to = juce::jlimit (from, n - 1, l.to);
    // (a little in from the barlines, so two brackets side by side keep their handles apart)
    // (inside a measure: from the note or grid line it starts on, to just before the one it ends at)
    const float x0 = l.fromTick > 0 ? xForTick (from, l.fromTick) + 1.0f : geo.measures[(size_t) from].x + 5.0f;
    const float x1 = l.toTick > 0 ? xForTick (to, l.toTick) - 9.0f : geo.measures[(size_t) to].x + geo.measures[(size_t) to].width - 5.0f;
    return { x0, span.getY() - 22.0f, std::max (9.0f, x1 - x0), 7.0f };
}

Tick StaffView::snapLoopTick (double tick) const
{
    // the nearest grid line (or the measure's end); the measure grid: the nearest barline; the free grid: exactly
    // there (only a barline a few pixels away catches it, so a loop can still end right on the measure)
    if (score->numMeasures() == 0) return 0;
    const Tick total = score->measureStart (score->numMeasures());
    tick = juce::jlimit (0.0, (double) total, tick);
    const int m = score->measureAtTick ((Tick) tick);
    const Tick ms = score->measureStart (m), cap = score->measureCapacity (m);
    const double rel = tick - (double) ms;
    if (grid <= 0 && m < (int) geo.measures.size())
    {
        const Tick at = (Tick) std::llround (rel);
        const float x = xForTick (m, at);
        if (x - xForTick (m, 0) <= 5.0f) return ms;
        if (xForTick (m, cap) - x <= 5.0f) return ms + cap;
        return ms + at;
    }
    Tick best = 0;
    auto consider = [&] (Tick t) {
        if (t >= 0 && t <= cap && std::abs ((double) t - rel) < std::abs ((double) best - rel)) best = t;
    };
    consider (cap);
    if (grid > 0 && grid < 10)
    {
        const Tick g = std::max<Tick> (1, gridTicks (m));
        consider ((Tick) std::llround (rel / (double) g) * g);
    }
    return ms + best;
}

void StaffView::dragLoopTo (LoopBracket& l, double mouseTick) const
{
    staffpaper::Score::LoopBracket b;
    b.from = dragLoopWas.from;
    b.to = dragLoopWas.to;
    b.fromTick = dragLoopWas.fromTick;
    b.toTick = dragLoopWas.toTick;
    const Tick start0 = score->loopStart (b), end0 = score->loopEnd (b), total = score->measureStart (score->numMeasures());
    const Tick lo = juce::jlimit<Tick> (0, start0, l.minStart), hi = juce::jlimit<Tick> (end0, std::max (end0, total), l.maxEnd);
    const double by = mouseTick - dragLoopGrab;
    Tick start = start0, end = end0;
    const Tick least = PPQ / 32; // no shorter than a 128th
    if (dragLoopPart == 0)
    {
        // (it stops at the brackets beside it, and one step before its other end)
        start = snapLoopTick ((double) start0 + by);
        for (double t = (double) end0; start > end0 - least && t > (double) lo; t -= least) start = snapLoopTick (t);
        start = std::max (lo, start);
        if (start >= end0) return;
    }
    else if (dragLoopPart == 1)
    {
        end = snapLoopTick ((double) end0 + by);
        for (double t = (double) start0; end < start0 + least && t < (double) hi; t += least) end = snapLoopTick (t);
        end = std::min (hi, end);
        if (end <= start0) return;
    }
    else
    {
        // the whole: its start snaps and it keeps its length (whole measures stay whole measures)
        if (std::abs (by) >= 1.0) start = snapLoopTick ((double) start0 + by);
        const int count = b.to - b.from + 1;
        const bool whole = b.fromTick == 0 && b.toTick == 0;
        auto barline = [&] (Tick t) { return t >= total || score->measureStart (score->measureAtTick (t)) == t; };
        auto endFrom = [&] (Tick t) {
            return whole && barline (t) ? score->measureStart (std::min (score->numMeasures(), score->measureAtTick (t) + count)) : t + end0 - start0;
        };
        auto startFrom = [&] (Tick t) {
            return whole && barline (t) ? score->measureStart (std::max (0, score->measureAtTick (t - 1) + 1 - count)) : t - (end0 - start0);
        };
        // (it stops at the brackets beside it and the clip's ends)
        const bool pastEnd = start >= hi || (whole && barline (start) && score->measureAtTick (start) + count > score->numMeasures());
        start = std::max (lo, start);
        end = endFrom (start);
        if (end > hi || pastEnd)
        {
            end = hi;
            start = std::max (lo, startFrom (hi));
        }
    }
    score->placeLoop (b, start, end);
    l.from = b.from;
    l.to = b.to;
    l.fromTick = b.fromTick;
    l.toTick = b.toTick;
}

void StaffView::drawLoops (juce::Graphics& g)
{
    // the free room under the mouse, where a drag draws a new bracket
    if (hoverLoopRoom && drag == Drag::None)
    {
        auto room = *hoverLoopRoom;
        staffpaper::Score::LoopBracket b;
        score->placeLoop (b, room.minStart, room.maxEnd);
        room.from = b.from; room.to = b.to; room.fromTick = b.fromTick; room.toTick = b.toTick;
        const auto band = loopBand (room);
        g.setColour (room.colour.withAlpha (0.45f));
        const float dashes[] = { 5.0f, 4.0f };
        g.drawDashedLine ({ band.getX(), band.getCentreY(), band.getRight(), band.getCentreY() }, dashes, 2, 1.5f);
    }
    for (int i = 0; i < (int) loops.size(); ++i)
        drawLoop (g, loops[(size_t) i], i == hoverLoopMode, i == hoverLoopDelete);
    if (newLoop && newLoopPlaced) drawLoop (g, *newLoop, false, false);
}

void StaffView::drawLoop (juce::Graphics& g, const LoopBracket& l, bool hot, bool hotDelete)
{
    {
        const auto band = loopBand (l);
        if (band.isEmpty()) return;
        Playhead p;
        p.key = l.key;
        const auto span = playheadSpan (p);
        const auto c = l.on ? l.colour : l.colour.withMultipliedAlpha (0.6f);
        // the looped measures, lightly tinted (not while it is off)
        if (l.on)
        {
            g.setColour (l.colour.withAlpha (0.07f));
            g.fillRect (juce::Rectangle<float> (band.getX(), span.getY(), band.getWidth(), span.getHeight()));
        }
        // the bracket with a handle at each end, as one shape: solid, or its outline while it is off
        const float left = band.getX() - 4.0f, right = band.getRight() + 4.0f, top = band.getY() - 4.0f, bottom = band.getBottom() + 4.0f;
        juce::Path shape;
        if (band.getWidth() <= 10.0f)
            shape.addRectangle (left, top, right - left, bottom - top);
        else
        {
            shape.startNewSubPath (left, top);
            shape.lineTo (left + 8.0f, top);
            shape.lineTo (left + 8.0f, band.getY());
            shape.lineTo (right - 8.0f, band.getY());
            shape.lineTo (right - 8.0f, top);
            shape.lineTo (right, top);
            shape.lineTo (right, bottom);
            shape.lineTo (right - 8.0f, bottom);
            shape.lineTo (right - 8.0f, band.getBottom());
            shape.lineTo (left + 8.0f, band.getBottom());
            shape.lineTo (left + 8.0f, bottom);
            shape.lineTo (left, bottom);
            shape.closeSubPath();
        }
        shape = shape.createPathWithRoundedCorners (2.0f);
        g.setColour (c);
        if (l.on)
        {
            g.fillPath (shape);
            for (float x : { band.getX(), band.getRight() })
                g.fillRect (juce::Rectangle<float> (x - 1.0f, band.getBottom(), 2.0f, span.getY() - band.getBottom() + 4.0f));
        }
        else
            g.strokePath (shape, juce::PathStrokeType (1.3f));

        // above its start: the button with how it plays (a click goes on to the next way), then its passes
        const auto b = loopModeButton (l);
        g.setColour (l.colour.withAlpha (hot ? 0.4f : l.on ? 0.2f : 0.08f));
        g.fillRoundedRectangle (b, 3.5f);
        g.setColour (hot ? l.colour : c);
        g.drawRoundedRectangle (b.reduced (0.5f), 3.5f, 1.0f);
        using Mode = staffpaper::Score::BracketMode;
        if (l.mode == Mode::Loop) drawPlayDirection (g, b, l.direction);
        else drawIcon (g, l.mode == Mode::Once ? Icon::PlayOnce : l.mode == Mode::Next ? Icon::PlayNext : Icon::PlayCustom,
                       (l.mode == Mode::Custom ? b.withWidth (19.0f) : b).withSizeKeepingCentre (11.0f, 11.0f), 1.3f);
        g.setFont (juce::FontOptions (HouseLook::uiFontName(), 10.0f, juce::Font::bold));
        if (l.mode == Mode::Custom && b.getWidth() > 24.0f) // its passes, in the button
            g.drawText (passesLabel (l.passes), b.withTrimmedLeft (16.0f).withTrimmedRight (2.0f), juce::Justification::centred, false);
        auto beside = b.withX (b.getRight() + 4.0f).withWidth (24.0f);
        if (l.mode == Mode::Custom && l.direction != staffpaper::PlayDirection::Forward && beside.getRight() + 2.0f < loopDeleteButton (l).getX())
        {
            g.setColour (c);
            drawPlayDirection (g, beside, l.direction); // a custom loop that goes backwards or ping-pong
        }
        if (l.passes > 0 && (l.mode == Mode::Loop || l.mode == Mode::Next) && band.getWidth() > 72.0f)
        {
            g.setColour (c);
            g.drawText (passesLabel (l.passes), beside.withWidth (40.0f),
                        juce::Justification::centredLeft);
        }
        // above its end: the x that deletes it
        const auto d = loopDeleteButton (l);
        if (hotDelete)
        {
            g.setColour (l.colour.withAlpha (0.4f));
            g.fillRoundedRectangle (d, 3.5f);
        }
        g.setColour (hotDelete ? l.colour : c);
        const auto cross = d.withSizeKeepingCentre (6.5f, 6.5f);
        g.drawLine ({ cross.getTopLeft(), cross.getBottomRight() }, 1.5f);
        g.drawLine ({ cross.getBottomLeft(), cross.getTopRight() }, 1.5f);
    }
}

juce::Rectangle<float> StaffView::loopDeleteButton (const LoopBracket& l) const
{
    const auto band = loopBand (l);
    if (band.isEmpty()) return {};
    const juce::Rectangle<float> r (band.getRight() + 4.0f - 14.0f, band.getY() - 20.0f, 14.0f, 14.0f);
    // (a bracket too short for both buttons side by side has it above the other one)
    const auto mode = loopModeButton (l);
    return r.getX() < mode.getRight() + 2.0f ? r.withPosition (mode.getX(), mode.getY() - 15.0f) : r;
}

int StaffView::loopDeleteAt (juce::Point<float> p) const
{
    for (int i = (int) loops.size() - 1; i >= 0; --i)
        if (loopDeleteButton (loops[(size_t) i]).contains (p)) return i;
    return -1;
}

std::optional<StaffView::LoopBracket> StaffView::loopRoomAt (juce::Point<float> p) const
{
    if (score == nullptr || geo.measures.empty() || p.x < geo.measures.front().x) return {};
    for (const auto& lane : loopLanes)
    {
        LoopBracket n;
        n.key = lane.key;
        n.index = -1;
        n.colour = lane.colour;
        const auto band = loopBand (n);
        if (band.isEmpty() || p.y < band.getY() - 4.0f || p.y > band.getBottom() + 4.0f) continue;
        const Tick t = (Tick) tickAtX (p.x);
        n.minStart = 0;
        n.maxEnd = lane.end;
        bool free = t >= 0 && t < lane.end;
        for (const auto& l : loops)
        {
            if (l.key != lane.key) continue;
            staffpaper::Score::LoopBracket b;
            b.from = l.from; b.to = l.to; b.fromTick = l.fromTick; b.toTick = l.toTick;
            const Tick start = score->loopStart (b), end = score->loopEnd (b);
            if (t >= start && t < end) free = false;
            else if (end <= t) n.minStart = std::max (n.minStart, end);
            else n.maxEnd = std::min (n.maxEnd, start);
        }
        if (free && n.maxEnd > n.minStart) return n;
    }
    return {};
}

void StaffView::dragNewLoopTo (double mouseTick)
{
    // from where the drag began to the mouse, both on the grid, inside the free room (at least one step long)
    const Tick lo = newLoop->minStart, hi = newLoop->maxEnd;
    const bool right = mouseTick >= dragLoopGrab;
    const Tick a = juce::jlimit (lo, hi, snapLoopTick (dragLoopGrab));
    Tick b = juce::jlimit (lo, hi, snapLoopTick (mouseTick));
    const Tick least = PPQ / 32;
    for (double t = (double) a; right && b < a + least && t < (double) hi; t += least) b = juce::jlimit (lo, hi, snapLoopTick (t + least));
    for (double t = (double) a; ! right && b > a - least && t > (double) lo; t -= least) b = juce::jlimit (lo, hi, snapLoopTick (t - least));
    const Tick start = std::min (a, b), end = std::max (a, b);
    if (end - start < least) return; // (no room on that side)
    staffpaper::Score::LoopBracket p;
    score->placeLoop (p, start, end);
    newLoop->from = p.from;
    newLoop->to = p.to;
    newLoop->fromTick = p.fromTick;
    newLoop->toTick = p.toTick;
    newLoopPlaced = true;
}

juce::Rectangle<float> StaffView::loopModeButton (const LoopBracket& l) const
{
    const auto band = loopBand (l);
    if (band.isEmpty()) return {};
    juce::Rectangle<float> b (band.getX() - 4.0f, band.getY() - 20.0f, 24.0f, 14.0f);
    if (l.mode == staffpaper::Score::BracketMode::Custom)
    {
        // a custom loop shows its passes in the button (unless the bracket is too short for it)
        const float wide = 25.0f + 6.0f * (float) std::max (1, juce::String (l.passes).length());
        if (wide <= band.getWidth() + 8.0f) b.setWidth (wide);
    }
    return b;
}

int StaffView::loopModeAt (juce::Point<float> p) const
{
    for (int i = (int) loops.size() - 1; i >= 0; --i)
        if (loopModeButton (loops[(size_t) i]).contains (p)) return i;
    return -1;
}

void StaffView::setHoverLoops (int mode, int del, std::optional<LoopBracket> room)
{
    const bool sameRoom = room.has_value() == hoverLoopRoom.has_value()
                          && (! room || (room->key == hoverLoopRoom->key && room->minStart == hoverLoopRoom->minStart && room->maxEnd == hoverLoopRoom->maxEnd));
    if (mode == hoverLoopMode && del == hoverLoopDelete && sameRoom) return;
    hoverLoopMode = mode;
    hoverLoopDelete = del;
    hoverLoopRoom = std::move (room);
    setMouseCursor (mode >= 0 || del >= 0 ? juce::MouseCursor::PointingHandCursor
                    : hoverLoopRoom || tool == Tool::Select ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

const StaffView::LoopBracket* StaffView::hoveredLoop() const
{
    for (int i : { hoverLoopMode, hoverLoopDelete, hoverLoopBody })
        if (i >= 0 && i < (int) loops.size()) return &loops[(size_t) i];
    return nullptr;
}

juce::String StaffView::getTooltip()
{
    if (! loopHint) return {};
    if (const auto* l = hoveredLoop())
        return loopHint (hoverLoopMode >= 0 ? LoopPart::Mode : hoverLoopDelete >= 0 ? LoopPart::Delete : hoverLoopEnd ? LoopPart::End : LoopPart::Body, l);
    return hoverLoopRoom ? loopHint (LoopPart::Room, nullptr) : juce::String();
}

void StaffView::mouseMove (const juce::MouseEvent& e)
{
    hoverPos = e.position;
    hoverLoops();
}

void StaffView::hoverLoops()
{
    hoverLoopBody = -1;
    if (! hoverPos || (showLane && laneArea().contains (*hoverPos))) { setHoverLoops (-1, -1, {}); return; }
    const auto c = *hoverPos + juce::Point<float> (scrollX, scrollY);
    const int mode = loopModeAt (c), del = mode >= 0 ? -1 : loopDeleteAt (c);
    bool onBracket = mode >= 0 || del >= 0;
    for (int i = (int) loops.size() - 1; i >= 0 && ! onBracket; --i)
    {
        const auto band = loopBand (loops[(size_t) i]);
        if (band.isEmpty() || ! band.expanded (8.0f, 3.0f).contains (c)) continue;
        onBracket = true;
        hoverLoopBody = i;
        hoverLoopEnd = std::min (std::abs (c.x - band.getX()), std::abs (c.x - band.getRight())) <= 8.0f;
    }
    setHoverLoops (mode, del, onBracket ? std::nullopt : loopRoomAt (c));
}

void StaffView::mouseExit (const juce::MouseEvent&)
{
    hoverPos.reset();
    hoverLoops();
}

double StaffView::snapToGrid (double tick) const
{
    if (grid <= 0 || score->numMeasures() == 0) return tick;
    const int m = score->measureAtTick ((Tick) tick);
    const Tick ms = score->measureStart (m);
    if (grid >= 10) return (double) ms; // measure
    const Tick g = std::max<Tick> (1, gridTicks (m));
    return (double) (ms + (Tick) std::llround ((tick - (double) ms) / (double) g) * g);
}

void StaffView::drawPlayhead (juce::Graphics& g)
{
    if (geo.measures.empty()) return;
    for (int i = 0; i < (int) playheads.size(); ++i)
    {
        const auto& p = playheads[(size_t) i];
        const double tick = i == draggedPlayhead ? draggedPlayheadTick : p.tick;
        auto span = playheadSpan (p);
        if (tick < 0 || span.isEmpty()) continue;
        const float x = playheadX (tick);
        const auto c = p.colour.withMultipliedAlpha (p.moving || i == draggedPlayhead ? 1.0f : 0.55f);
        g.setColour (c);
        g.fillRect (juce::Rectangle<float> (x - 1.0f, span.getY(), 2.0f, span.getHeight()));
        if (p.draggable)
        {
            // the handle: a small tab on top, pointing down at the line
            juce::Path h;
            const float y = span.getY();
            h.addRoundedRectangle (x - 6.0f, y - 12.0f, 12.0f, 8.0f, 2.5f);
            h.addTriangle (x - 6.0f, y - 5.0f, x + 6.0f, y - 5.0f, x, y + 1.0f);
            g.fillPath (h);
        }
    }
}

const StaffView::LineHit* StaffView::pickedHit() const
{
    if (! picked.active) return nullptr;
    for (const auto& h : lineHits)
        if (h.kind == picked.kind && h.staff == picked.staff && h.layer == picked.layer && h.span.m0 == picked.span.m0
            && h.span.i0 == picked.span.i0 && h.span.m1 == picked.span.m1 && h.span.i1 == picked.span.i1)
            return &h;
    return nullptr;
}

void StaffView::addHit (int kind, int s, int l, int m0, int i0, int m1, int i1, juce::Rectangle<float> area, juce::Point<float> note0,
                        juce::Point<float> note1, juce::Point<float> line0, juce::Point<float> line1, bool twoEnds)
{
    if (isOther (s)) return; // other tracks' marks are only shown
    lineHits.push_back ({ kind, s, l, OctaveSpan { 0, m0, i0, m1, i1, false }, area, note0, note1, line0, line1, twoEnds });
}

void StaffView::drawPicked (juce::Graphics& g)
{
    const auto* h = pickedHit();
    if (! h) return;
    const auto col = theme.selection();
    g.setColour (col);
    if (h->kind >= 6)
    {
        // clefs, signatures and ties don't move to other notes: a dotted box shows what is picked
        // clefs, signatures and ties are drawn in the selection colour themselves: no box
        // (a key change with no sharps or flats has nothing to colour, so it gets a thin bar in its place)
        if (h->kind == 8 && score && score->keyAt (h->span.m0) == 0)
            g.fillRect (juce::Rectangle<float> (h->area.getCentreX() - 1.0f, h->area.getY() + space * 0.8f, 2.0f, h->area.getHeight() - space * 1.6f));
        return;
    }
    // dotted lines from the mark to the note(s) it belongs to, with handles to drag them to other notes
    auto dotted = [&] (juce::Point<float> a, juce::Point<float> b) {
        juce::Path p;
        p.startNewSubPath (a);
        p.lineTo (b);
        juce::Path d;
        const float dash[] = { 2.0f, 3.0f };
        juce::PathStrokeType (1.2f).createDashedStroke (d, p, dash, 2);
        g.fillPath (d);
    };
    juce::Point<float> endA = h->startNote, endB = h->endNote;
    if (drag == Drag::LineEnd)
        (draggedEnd == 0 ? endA : endB) = dragNow + juce::Point<float> (scrollX, scrollY);
    dotted (h->startLine, endA);
    if (h->twoEnds) dotted (h->endLine, endB);
    for (int k = 0; k < (h->twoEnds ? 2 : 1); ++k)
    {
        const auto pt = k == 0 ? endA : endB;
        // a ring round the (coloured) note: grab it to move this end
        g.setColour (col);
        g.drawEllipse (juce::Rectangle<float> (space * 1.7f, space * 1.7f).withCentre (pt), 1.4f);
    }
}

void StaffView::drawOctaveLines (juce::Graphics& g)
{
    const float hw = headWidth();
    const float lw = std::max (1.0f, space * 0.12f);
    for (int s = 0; s < (int) octSpans.size() && s < (int) score->staves.size(); ++s)
        for (int l = 0; l < kLayers; ++l)
            for (const auto& sp : octSpans[(size_t) s][(size_t) l])
            {
                if (sp.m1 >= (int) geo.measures.size()) continue;
                const bool above = sp.shift > 0;
                // clear of the staff, the noteheads and the stems in the line
                float y = above ? mid (s) - space * 4.5f : mid (s) + space * 4.5f;
                juce::Point<float> first, last;
                bool any = false;
                bool inSlur = false;
                for (int m = sp.m0; m <= sp.m1; ++m)
                {
                    const auto& es = score->staves[(size_t) s].measures[(size_t) m].layers[(size_t) l];
                    const auto& egs = geo.measures[(size_t) m].entries[(size_t) s][(size_t) l];
                    for (int i = (m == sp.m0 ? sp.i0 : 0); i < (int) es.size() && i < (int) egs.size() && (m < sp.m1 || i <= sp.i1); ++i)
                    {
                        const auto& e = es[(size_t) i];
                        if (e.rest || e.notes.empty()) continue;
                        const auto& eg = egs[(size_t) i];
                        const Clef c = score->clefAtEntry (s, m, i, l);
                        const float hi = yForPos (s, staffPosition (e.notes.back().pitch.dia, c));
                        const float lo = yForPos (s, staffPosition (e.notes.front().pitch.dia, c));
                        // clear of articulations and slurs on that side too
                        const int marks = (e.staccato ? 1 : 0) + (e.tenuto ? 1 : 0) + (e.accent ? 1 : 0);
                        const float extraAbove = (! eg.stemUp ? (float) marks * space : 0.0f) + (inSlur || e.slurStart || e.slurEnd ? space * 1.8f : 0.0f);
                        const float extraBelow = eg.stemUp ? (float) marks * space : 0.0f;
                        if (above) y = std::min ({ y, hi - space * 2.2f - extraAbove, eg.stemUp ? eg.stemEndY - space * 1.6f - extraAbove * 0.5f : y });
                        else y = std::max ({ y, lo + space * 2.2f + extraBelow, ! eg.stemUp ? eg.stemEndY + space * 1.6f : y });
                        if (e.slurStart) inSlur = true;
                        if (e.slurEnd) inSlur = false;
                        const juce::Point<float> head (eg.x + hw * 0.5f, above ? hi : lo);
                        if (! any) first = head;
                        last = head;
                        any = true;
                    }
                }
                if (! any) continue;
                const bool other = isOther (s);
                const bool sel = ! other && isPicked (0, s, l, sp.m0, sp.i0) && picked.span.m1 == sp.m1 && picked.span.i1 == sp.i1;
                const auto col = sel ? theme.selection() : staffInk (s);
                g.setColour (col);
                static const char* labels[] = { "15mb", "8vb", "", "8va", "15ma" };
                const juce::String text (labels[juce::jlimit (0, 4, sp.shift + 2)]);
                const juce::Font f (juce::FontOptions ("Times New Roman", space * 1.7f, juce::Font::bold | juce::Font::italic));
                g.setFont (f);
                const float tw = juce::GlyphArrangement::getStringWidth (f, text);
                const float x0 = first.x - hw * 0.5f;
                const float x1 = std::max (last.x + hw * 0.8f, x0 + tw + space * 1.5f);
                const float ty = y - space * 0.85f;
                g.drawText (text, juce::Rectangle<float> (x0, ty, tw + 2.0f, space * 1.7f), juce::Justification::centredLeft, false);
                // dashed line and the hook at the end
                const float lineY = y;
                for (float x = x0 + tw + space * 0.4f; x < x1; x += space * 1.0f)
                    g.fillRect (juce::Rectangle<float> (x, lineY - lw * 0.5f, std::min (space * 0.55f, x1 - x), lw));
                const float hook = above ? space * 1.1f : -space * 1.1f;
                g.fillRect (juce::Rectangle<float> (x1 - lw, std::min (lineY, lineY + hook), lw, std::abs (hook)));

                LineHit h { 0, s, l, sp, juce::Rectangle<float> (x0 - 4, std::min (ty, lineY + hook) - 4, x1 - x0 + 8, std::abs (hook) + space * 1.7f + 8),
                            first, last, { x0 + tw * 0.5f, lineY + (above ? space * 0.7f : -space * 0.7f) }, { x1, lineY + hook }, true };
                if (! other) lineHits.push_back (h);

                if (sel)
                {
                    // dotted lines to the first and last note, with handles to drag them to other notes
                    auto dotted = [&] (juce::Point<float> a, juce::Point<float> b) {
                        juce::Path p;
                        p.startNewSubPath (a);
                        p.lineTo (b);
                        juce::Path d;
                        const float dash[] = { 2.0f, 3.0f };
                        juce::PathStrokeType (1.2f).createDashedStroke (d, p, dash, 2);
                        g.fillPath (d);
                    };
                    juce::Point<float> endA = first, endB = last;
                    if (drag == Drag::LineEnd)
                    {
                        const auto now = dragNow + juce::Point<float> (scrollX, scrollY);
                        (draggedEnd == 0 ? endA : endB) = now;
                    }
                    dotted (h.startLine, endA);
                    dotted (h.endLine, endB);
                    for (auto pt : { endA, endB })
                    {
                        g.drawEllipse (juce::Rectangle<float> (space * 1.3f, space * 1.3f).withCentre (pt), 1.6f);
                    }
                }
            }
}

void StaffView::drawLabels (juce::Graphics& g)
{
    labelHits.clear();
    if (others.empty() || middleY.empty()) return;
    // the names stay at the left edge, like a score's instrument names
    const float w = labelWidth;
    for (int grp = -1; grp < (int) others.size(); ++grp)
    {
        float top = 1e9f, bottom = -1e9f;
        for (int s = 0; s < (int) groupOf.size() && s < (int) middleY.size(); ++s)
            if (groupOf[(size_t) s] == grp) { top = std::min (top, mid (s)); bottom = std::max (bottom, mid (s)); }
        if (top > bottom) continue;
        const float cy = (top + bottom) * 0.5f - scrollY;
        const auto r = juce::Rectangle<float> (4.0f, cy - 11.0f, w - 6.0f, 22.0f);
        if (r.getBottom() < 0 || r.getY() > (float) getHeight() - laneHeight()) continue;
        if (scrollX > 0)
        {
            g.setColour (theme.paper.withAlpha (0.92f));
            g.fillRect (juce::Rectangle<float> (0.0f, top - space * 3 - scrollY, w + 2.0f, bottom - top + space * 6));
        }
        const bool ours = grp < 0;
        const auto& text = ours ? ownLabel : others[(size_t) grp].label;
        int firstStaff = -1;
        for (int s = 0; s < (int) groupOf.size() && firstStaff < 0; ++s)
            if (groupOf[(size_t) s] == grp) firstStaff = s;
        const auto tone = ours ? theme.mark() : otherInk (firstStaff).withAlpha (1.0f);
        g.setColour (tone.withAlpha (0.16f));
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (tone);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawFittedText (text, r.reduced (6, 0).toNearestInt(), juce::Justification::centredRight, 1, 0.8f);
        labelHits.push_back ({ ours ? ownKey : others[(size_t) grp].key, r });
    }
}

// ---------------------------------------------------------------- velocity lane

void StaffView::drawLane (juce::Graphics& g)
{
    if (! showLane) return;
    const auto area = laneArea();
    g.setColour (theme.panel);
    g.fillRect (area);
    g.setColour (theme.line);
    g.fillRect (area.withHeight (1.0f));
    const auto inner = laneInner();
    for (int k = 0; k <= 4; ++k)
    {
        const float y = inner.getBottom() - inner.getHeight() * (float) k / 4.0f;
        g.setColour (theme.line.withAlpha (k == 0 || k == 4 ? 0.35f : 0.6f));
        g.fillRect (juce::Rectangle<float> (area.getX(), y, area.getWidth(), 1.0f));
    }
    // header: the name, the tools (buttons), then the tracks shown: the one being edited, the others greyed
    auto header = area.withHeight (kLaneHeaderH).withTrimmedLeft (8);
    g.setColour (theme.muted);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("VELOCITY", header.removeFromLeft (70), juce::Justification::centredLeft);
    header.removeFromLeft (4 * 30 + 16 + 6);
    {
        // the spread slider's caption, and its value kept in step with the clip
        auto cap = header.removeFromRight (10 + 150 + 52).removeFromLeft (52);
        g.setColour (theme.muted);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText ("SPREAD", cap, juce::Justification::centredRight);
        if (score && ! spreadSlider.isMouseButtonDown())
            spreadSlider.setValue (score->velocitySpread, juce::dontSendNotification);
    }
    auto chip = [&] (const juce::String& name, juce::Colour c, bool editable) {
        const auto f = juce::FontOptions (11.0f, editable ? juce::Font::bold : juce::Font::plain);
        const float w = juce::GlyphArrangement::getStringWidth (f, name) + 16.0f;
        if (w > header.getWidth()) return;
        auto r = header.removeFromLeft (w);
        header.removeFromLeft (10);
        g.setColour (c.withAlpha (editable ? 1.0f : 0.45f));
        g.fillEllipse (r.getX(), r.getCentreY() - 3.5f, 7.0f, 7.0f);
        g.setColour (editable ? theme.ink : theme.muted);
        g.setFont (f);
        g.drawText (name, r.withTrimmedLeft (11), juce::Justification::centredLeft);
    };
    if (! others.empty())
    {
        chip ((ownLabel.isNotEmpty() ? ownLabel : juce::String ("This track")) + " (edited)", theme.mark(), true);
        for (const auto& o : others) chip (o.label, o.colour, false);
    }
    if (! score) return;

    g.saveState();
    g.reduceClipRegion (laneArea().withTrimmedTop (kLaneHeaderH).toNearestInt());
    for (int m = 0; m < (int) geo.measures.size(); ++m)
    {
        const auto& mg = geo.measures[(size_t) m];
        g.setColour (theme.line.withAlpha (0.5f));
        g.fillRect (juce::Rectangle<float> (mg.x + mg.width - scrollX, inner.getY(), 1.0f, inner.getHeight()));
    }
    // every node, spread apart where several share a position, drawn in layers so the edited track is always
    // in front: 0 the other tracks, 1 our stems, 2 our nodes, 3 our selected nodes (the ones being edited)
    layoutLaneNodes();
    for (int pass = 0; pass < 4; ++pass)
        for (const auto& n : laneNodes)
        {
            const bool own = n.staff < ownCount;
            if (own != (pass > 0)) continue;
            const float x = n.x - scrollX;
            if (x < -10 || x > (float) getWidth() + 10) continue;
            const auto& e = score->staves[(size_t) n.staff].measures[(size_t) n.measure].layers[(size_t) n.layer][(size_t) n.entry];
            const int v = velocities[(size_t) n.staff][(size_t) n.measure][(size_t) n.layer][(size_t) n.entry];
            const float y = inner.getBottom() - inner.getHeight() * (float) v / 127.0f;
            if (! own)
            {
                const auto c = otherInk (n.staff);
                g.setColour (c.withAlpha (0.35f));
                g.fillRect (juce::Rectangle<float> (x - 0.5f, y, 1.0f, inner.getBottom() - y));
                g.setColour (c.withAlpha (0.75f));
                g.drawEllipse (x - 3.0f, y - 3.0f, 6.0f, 6.0f, 1.2f);
                continue;
            }
            const Tick t = score->measureStart (n.measure) + score->onsetOf (n.staff, n.measure, n.layer, n.entry);
            const bool selected = editor && editor->selection().contains (n.staff, t);
            if (pass == 3 && ! selected) continue;
            if (pass == 2 && selected) continue;
            // the track's colour; a velocity set by hand is a filled node, one that comes from the dynamic a ring
            const auto c = selected ? theme.selection() : theme.mark();
            if (pass == 1)
            {
                g.setColour (c.withAlpha (selected ? 0.9f : 0.6f));
                g.fillRect (juce::Rectangle<float> (x - 1.0f, y, 2.0f, inner.getBottom() - y));
                continue;
            }
            g.setColour (c);
            if (e.velocity > 0 || selected)
                g.fillEllipse (x - 4.0f, y - 4.0f, 8.0f, 8.0f);
            else
            {
                g.setColour (theme.panel);
                g.fillEllipse (x - 4.0f, y - 4.0f, 8.0f, 8.0f);
                g.setColour (c);
                g.drawEllipse (x - 3.5f, y - 3.5f, 7.0f, 7.0f, 1.6f);
            }
            if (selected)
            {
                g.setColour (theme.paper);
                g.drawEllipse (x - 4.0f, y - 4.0f, 8.0f, 8.0f, 1.0f);
            }
        }
    // the line or curve being drawn
    if (drag == Drag::VelocityShape && (laneTool == LaneTool::Line || laneTool == LaneTool::Curve))
    {
        juce::Path p;
        const auto a = dragStart, b = dragNow;
        p.startNewSubPath (a);
        for (int k = 1; k <= 32; ++k)
        {
            const float t = (float) k / 32.0f;
            p.lineTo (a.x + (b.x - a.x) * t, curveY (t, a.y, b.y));
        }
        g.setColour (theme.mark());
        g.strokePath (p, juce::PathStrokeType (1.5f));
        g.fillEllipse (a.x - 3, a.y - 3, 6, 6);
        g.fillEllipse (b.x - 3, b.y - 3, 6, 6);
        if (bendingCurve && laneTool == LaneTool::Curve) // the bend point, which follows the mouse
            g.drawEllipse (a.x + (b.x - a.x) * bendAt - 4, bendY - 4, 8, 8, 1.5f);
    }
    g.restoreState();
}

void StaffView::layoutLaneNodes()
{
    // one node per note or chord, of every staff shown (ours and the other tracks'), at its onset;
    // the nodes that share an onset spread evenly around it, by the clip's spread setting, at most so far
    // that they stay clear of the neighbouring onsets' nodes
    laneNodes.clear();
    std::map<int, std::vector<size_t>> byX; // onset x in tenths of a pixel -> nodes there
    for (int s = 0; s < (int) score->staves.size(); ++s)
        for (int m = 0; m < (int) geo.measures.size() && m < score->numMeasures(); ++m)
            for (int l = 0; l < kLayers; ++l)
            {
                const auto& es = score->staves[(size_t) s].measures[(size_t) m].layers[(size_t) l];
                const auto& egs = geo.measures[(size_t) m].entries[(size_t) s][(size_t) l];
                for (int i = 0; i < (int) es.size() && i < (int) egs.size(); ++i)
                {
                    if (es[(size_t) i].rest || es[(size_t) i].notes.empty()) continue;
                    const float x = egs[(size_t) i].x + headWidth() * 0.5f;
                    byX[juce::roundToInt (x * 10.0f)].push_back (laneNodes.size());
                    laneNodes.push_back ({ s, m, l, i, x });
                }
            }
    const float amount = (float) score->velocitySpread / (float) Score::kSpreadSteps;
    constexpr float nodeGap = 10.0f; // a node's width and a little air
    for (auto it = byX.begin(); it != byX.end(); ++it)
    {
        const auto& ids = it->second;
        if (ids.size() < 2 || amount <= 0) continue;
        const float x = (float) it->first / 10.0f;
        // the room to each side: half the way to the neighbouring onset, less a node
        float room = 1e9f;
        if (it != byX.begin()) room = std::min (room, (x - (float) std::prev (it)->first / 10.0f) * 0.5f - nodeGap * 0.5f);
        if (std::next (it) != byX.end()) room = std::min (room, ((float) std::next (it)->first / 10.0f - x) * 0.5f - nodeGap * 0.5f);
        if (room > 1e8f) room = nodeGap * (float) ids.size();
        room = std::max (0.0f, room);
        const float width = 2.0f * room * amount;
        for (size_t k = 0; k < ids.size(); ++k)
            laneNodes[ids[k]].x = x - width * 0.5f + width * (float) k / (float) (ids.size() - 1);
    }
}

const StaffView::LaneNode* StaffView::laneNodeOf (int s, int m, int l, int i) const
{
    for (const auto& n : laneNodes)
        if (n.staff == s && n.measure == m && n.layer == l && n.entry == i) return &n;
    return nullptr;
}

void StaffView::collectLaneNotes()
{
    // only the edited track's notes (the others are drawn but can't be changed here); with a selection, only it
    velDrag.clear();
    const auto& sel = editor->selection();
    for (int s = 0; s < (int) score->staves.size(); ++s)
        for (int m = 0; m < score->numMeasures() && m < (int) geo.measures.size(); ++m)
            for (int l = 0; l < kLayers; ++l)
            {
                const auto& es = score->staves[(size_t) s].measures[(size_t) m].layers[(size_t) l];
                Tick t = score->measureStart (m);
                for (int i = 0; i < (int) es.size(); ++i)
                {
                    const auto& e = es[(size_t) i];
                    if (! e.rest && ! e.notes.empty() && (! sel.active || sel.contains (s, t)))
                    {
                        const auto* n = laneNodeOf (s, m, l, i);
                        const float x = (n ? n->x : geo.measures[(size_t) m].entries[(size_t) s][(size_t) l][(size_t) i].x + headWidth() * 0.5f)
                                        - scrollX;
                        velDrag.push_back ({ s, m, l, i, velocities[(size_t) s][(size_t) m][(size_t) l][(size_t) i], e.velocity, x });
                    }
                    t += e.duration();
                }
            }
}

void StaffView::shapeVelocities (juce::Point<float> a, juce::Point<float> b, bool freehand)
{
    // freehand: the notes between the last two mouse positions take the stroke's height there.
    // line / curve: every note between the two ends follows it; the rest go back to what they were.
    const float x0 = std::min (a.x, b.x), x1 = std::max (a.x, b.x);
    for (const auto& v : velDrag)
    {
        auto& e = score->staves[(size_t) v.staff].measures[(size_t) v.measure].layers[(size_t) v.layer][(size_t) v.entry];
        if (v.x < x0 - (freehand ? 3.0f : 0.0f) || v.x > x1 + (freehand ? 3.0f : 0.0f))
        {
            if (! freehand) e.velocity = v.raw;
            continue;
        }
        const float t = x1 > x0 ? (v.x - a.x) / (b.x - a.x) : 0.0f;
        e.velocity = velocityAt (curveY (juce::jlimit (0.0f, 1.0f, t), a.y, b.y));
    }
    if (onScoreEdited) onScoreEdited();
    repaint();
}

float StaffView::curveY (float t, float y0, float y1) const
{
    if (laneTool == LaneTool::Line) return y0 + (y1 - y0) * t;
    if (! bendingCurve) return y0 + (y1 - y0) * std::pow (t, curveBend);

    // Option bend: a smooth curve from the start through the bend point (the mouse) to the end. It never
    // overshoots: when the bend point is above or below both ends it is the curve's peak (flat there);
    // otherwise the curve rises or falls through it, fast before it and slow after, or the other way round.
    // (Monotone cubic Hermite through three points, as in PCHIP.)
    const float h0 = bendAt, h1 = 1.0f - bendAt;
    const float d0 = (bendY - y0) / h0, d1 = (y1 - bendY) / h1;
    auto sign = [] (float v) { return (v > 0.0f) - (v < 0.0f); };
    auto endSlope = [&] (float ha, float hb, float da, float db) {
        float m = ((2.0f * ha + hb) * da - ha * db) / (ha + hb);
        if (sign (m) != sign (da)) m = 0.0f;
        else if (sign (da) != sign (db) && std::abs (m) > 3.0f * std::abs (da)) m = 3.0f * da;
        return m;
    };
    float mid = 0.0f;
    if (d0 * d1 > 0.0f)
    {
        const float w0 = 2.0f * h1 + h0, w1 = h1 + 2.0f * h0;
        mid = (w0 + w1) / (w0 / d0 + w1 / d1);
    }
    float ya, yb, ma, mb, h, u;
    if (t <= bendAt) { ya = y0; yb = bendY; ma = endSlope (h0, h1, d0, d1); mb = mid; h = h0; u = t / h0; }
    else             { ya = bendY; yb = y1; ma = mid; mb = endSlope (h1, h0, d1, d0); h = h1; u = (t - bendAt) / h1; }
    const float u2 = u * u, u3 = u2 * u;
    float y = (2 * u3 - 3 * u2 + 1) * ya + (u3 - 2 * u2 + u) * h * ma + (-2 * u3 + 3 * u2) * yb + (u3 - u2) * h * mb;

    // resonance: a bell at the bend point, like an EQ band's peak (or dip), with the ends left where they are
    if (std::abs (resAmount) > 1.0e-4f)
    {
        auto bell = [&] (float x) { const float z = (x - bendAt) / resWidth; return std::exp (-0.5f * z * z); };
        const float g = bell (t) - (bell (0.0f) * (1.0f - t) + bell (1.0f) * t);
        const auto inner = laneInner();
        y -= resAmount * inner.getHeight() * g;
        y = juce::jlimit (inner.getY(), inner.getBottom(), y);
    }
    return y;
}

bool StaffView::laneHit (juce::Point<float> p, int& staff, int& measure, int& layer, int& entry) const
{
    float best = 9.0f;
    bool found = false;
    const float x = p.x + scrollX;
    for (int m = 0; m < (int) geo.measures.size(); ++m)
    {
        const auto& mg = geo.measures[(size_t) m];
        if (x < mg.x - 10 || x > mg.x + mg.width + 10) continue;
        for (int s = 0; s < (int) score->staves.size(); ++s)
            for (int l = 0; l < kLayers; ++l)
            {
                const auto& es = score->staves[(size_t) s].measures[(size_t) m].layers[(size_t) l];
                for (int i = 0; i < (int) es.size(); ++i)
                {
                    if (es[(size_t) i].rest) continue;
                    const auto* n = laneNodeOf (s, m, l, i);
                    const float ex = n ? n->x : mg.entries[(size_t) s][(size_t) l][(size_t) i].x + headWidth() * 0.5f;
                    if (std::abs (ex - x) < best)
                    {
                        best = std::abs (ex - x);
                        staff = s; measure = m; layer = l; entry = i;
                        found = true;
                    }
                }
            }
    }
    return found;
}

// ---------------------------------------------------------------- input

std::vector<KeyStroke> StaffView::keyCandidates (const juce::KeyPress& kp)
{
    const auto mods = kp.getModifiers();
    unsigned base = 0;
    if (mods.isCommandDown()) base |= ModCtrl;
    if (mods.isAltDown()) base |= ModAlt;
    const unsigned withShift = base | (mods.isShiftDown() ? ModShift : 0u);
    const int code = kp.getKeyCode();
    const juce::juce_wchar ch = kp.getTextCharacter();
    std::vector<KeyStroke> out;

    struct Special { int juceKey; int key; };
    const Special specials[] = {
        { juce::KeyPress::upKey, KeyUp }, { juce::KeyPress::downKey, KeyDown },
        { juce::KeyPress::leftKey, KeyLeft }, { juce::KeyPress::rightKey, KeyRight },
        { juce::KeyPress::returnKey, KeyEnter }, { juce::KeyPress::backspaceKey, KeyBackspace },
        { juce::KeyPress::deleteKey, KeyDelete }, { juce::KeyPress::insertKey, KeyInsert },
        { juce::KeyPress::tabKey, KeyTab }, { juce::KeyPress::escapeKey, KeyEscape },
        { juce::KeyPress::homeKey, KeyHome }, { juce::KeyPress::endKey, KeyEnd },
        { juce::KeyPress::pageUpKey, KeyPageUp }, { juce::KeyPress::pageDownKey, KeyPageDown },
        { juce::KeyPress::spaceKey, KeySpace },
    };
    for (auto sp : specials)
        if (code == sp.juceKey)
            return { { sp.key, withShift } };

    // number pad
    if (code >= juce::KeyPress::numberPad0 && code <= juce::KeyPress::numberPad9)
        return { { '0' + (code - juce::KeyPress::numberPad0), withShift } };
    if (code == juce::KeyPress::numberPadAdd) return { { '+', base } };
    if (code == juce::KeyPress::numberPadSubtract) return { { '-', base } };
    if (code == juce::KeyPress::numberPadMultiply) return { { '*', base } };
    if (code == juce::KeyPress::numberPadDivide) return { { '/', base } };
    if (code == juce::KeyPress::numberPadDecimalPoint) return { { '.', base } };
    if (code == juce::KeyPress::numberPadEquals) return { { '=', base } };

    // Shifted number-row symbols on US and German layouts -> shift + digit.
    auto shiftedDigit = [] (juce::juce_wchar c) -> int {
        int i = juce::String (")!@#$%^&*(").indexOfChar (c);
        if (i >= 0) return '0' + i;
        i = juce::String (juce::CharPointer_UTF8 ("=!\"\xc2\xa7$%&/()")).indexOfChar (c);
        if (i >= 0) return '0' + i;
        return -1;
    };

    // With Command/Option held the text character is unreliable; use the key code.
    juce::juce_wchar c = (base != 0 || ch < 32) ? (juce::juce_wchar) code : ch;
    if (c >= 'A' && c <= 'Z') c = c - 'A' + 'a';

    if (c >= 'a' && c <= 'z') return { { (int) c, withShift } };
    if (c >= '0' && c <= '9') return { { (int) c, withShift } };
    if (c == '=' && mods.isShiftDown() && base != 0) return { { '+', base }, { '=', withShift } };
    if (c > 32)
    {
        // a symbol as typed (layout independent), then the shift+digit reading
        out.push_back ({ (int) c, base });
        const int d = shiftedDigit (c);
        if (d >= 0) out.push_back ({ d, base | ModShift });
        if (out.size() == 1) out.push_back ({ (int) c, withShift });
        return out;
    }
    return {};
}

bool StaffView::keyPressed (const juce::KeyPress& kp)
{
    if (! editor || ! keyMap) return false;
    if (picked.active)
    {
        // a picked octave line: delete takes it off (the notes go back to concert pitch)
        const auto p = picked;
        picked.active = false;
        repaint();
        if (onPickChanged) onPickChanged();
        if (kp == juce::KeyPress::deleteKey || kp == juce::KeyPress::backspaceKey)
        {
            if (p.kind == 0) editor->removeOctaveLine (p.staff, p.layer, p.span);
            else editor->removeMark (p.kind, p.staff, p.layer, p.span.m0, p.span.i0, p.span.m1, p.span.i1);
            spacingDirty = true;
            if (onScoreEdited) onScoreEdited();
            return true;
        }
        if (kp == juce::KeyPress::escapeKey) return true;
    }
    // the Select tool: Delete and Backspace ask how to delete the selected music
    if (tool == Tool::Select && (kp == juce::KeyPress::deleteKey || kp == juce::KeyPress::backspaceKey)
        && ! kp.getModifiers().isAnyModifierKeyDown())
    {
        if (onKey) onKey (kp == juce::KeyPress::deleteKey ? "delete" : "backspace", "DeleteMusic");
        runCommand (Command::DeleteMusic);
        return true;
    }
    const auto candidates = keyCandidates (kp);
    if (candidates.empty()) return false;
    for (const auto& k : candidates)
    {
        const auto b = keyMap->lookup (k);
        if (b.command == Command::None) continue;
        if (onKey) onKey (describeKey (k), juce::String (commandName (b.command)) + (b.arg ? " " + juce::String (b.arg) : juce::String()));
        const bool wasFrame = editor->frameActive();
        const bool done = runCommand (b.command, b.arg);
        // with the frame closed, keys it does not use go to Bitwig (space, numbers...)
        if (! wasFrame && ! done) return false;
        return true; // bound keys are always consumed, even when nothing changed
    }
    if (onKey) onKey (describeKey (candidates.front()), {});
    return false; // unbound: let the host have it (e.g. space for play)
}

bool StaffView::runCommand (Command cmd, int arg)
{
    if (! editor) return false;
    followCursor = true;
    switch (cmd)
    {
        case Command::TupletDialog: if (editor->frameActive()) showTupletDialog(); return true;
        case Command::DynamicsMenu: showDynamicsMenu(); return true;
        case Command::ShowCommands:
        case Command::PrevClip:
        case Command::NextClip:
        case Command::KeyMenu:
        case Command::MoveLayers:
        case Command::SplitClip:
        case Command::SplitClipAtMeasure:
        case Command::SplitClipAtMeasureEnd:
        case Command::LoopBrackets:
        case Command::LoopNew:
        case Command::LoopSwitch:
        case Command::LoopMode:
        case Command::LoopPasses:
        case Command::LoopDelete:
        case Command::MeterDialog: if (onWindowCommand) onWindowCommand (cmd); return true;
        case Command::MeasureMenu:
        {
            computeLayout();
            const auto& mg = geo.measures[(size_t) editor->cursor().measure];
            showMeasureMenu (editor->cursor().measure,
                             juce::Rectangle<float> (mg.x - scrollX, 0, mg.width, (float) getHeight()).toNearestInt());
            return true;
        }
        default: break;
    }
    if (traitsOf (cmd).changesLayout) spacingDirty = true;
    // a picked clef (on either staff of a grand staff) is changed in place
    if (cmd == Command::SetClef && picked.active && picked.kind == 6)
    {
        static const Clef clefs[] = { Clef::Treble, Clef::Bass, Clef::Alto, Clef::Tenor,
                                      Clef::Treble8vb, Clef::Treble8va, Clef::Bass8vb, Clef::Bass8va };
        const bool done = editor->setClefAt (picked.staff, picked.layer, picked.span.m0, picked.span.i0, clefs[juce::jlimit (1, 8, arg) - 1]);
        repaint();
        return done;
    }
    // Lengthen/Shorten step by the grid: free counts as a 16th, the measure grid as a whole measure
    if (cmd == Command::DoubleDurations || cmd == Command::HalveDurations)
        editor->setLengthStep (grid <= 0 ? PPQ / 4 : grid >= 10 ? 0 : gridTicks (0));
    const bool done = editor->perform (cmd, arg);
    // past this track's top or bottom staff: on into the next track's staff in the full score
    if (! done && (cmd == Command::StaffUp || cmd == Command::StaffDown) && onWindowCommand) onWindowCommand (cmd);
    if (! done && (cmd == Command::MoveToStaffAbove || cmd == Command::MoveToStaffBelow) && onWindowCommand) onWindowCommand (cmd);
    repaint();
    return done;
}

bool StaffView::hitTest (juce::Point<float> p, int& staff, int& measure, int& entry, int& dia) const
{
    if (! score || geo.measures.empty() || middleY.empty()) return false;
    const float x = p.x + scrollX, y = p.y + scrollY;
    staff = 0;
    float best = 1e9f;
    for (int s = 0; s < std::min ((int) middleY.size(), (int) score->staves.size()); ++s)
        if (std::abs (y - mid (s)) < best) { best = std::abs (y - mid (s)); staff = s; }
    measure = -1;
    for (int m = 0; m < (int) geo.measures.size(); ++m)
        if (x >= geo.measures[(size_t) m].x && x < geo.measures[(size_t) m].x + geo.measures[(size_t) m].width) measure = m;
    if (measure < 0) return false;
    const int layer = editor ? editor->cursor().layer : 0;
    const auto& egs = geo.measures[(size_t) measure].entries[(size_t) staff][(size_t) layer];
    entry = (int) egs.size();
    for (int i = 0; i < (int) egs.size(); ++i)
        if (x < egs[(size_t) i].x + headWidth() + space * 0.6f) { entry = i; break; }
    const int pos = juce::roundToInt ((mid (staff) - y) / (space * 0.5f));
    dia = pos + clefMiddleLine (score->clefAtEntry (staff, measure, entry, layer));
    return true;
}

void StaffView::selectRange (juce::Point<float> a, juce::Point<float> b, bool extend)
{
    if (! editor || ! score || middleY.empty()) return;
    const float ya = std::min (a.y, b.y) + scrollY, yb = std::max (a.y, b.y) + scrollY;
    const float xa = std::min (a.x, b.x) + scrollX, xb = std::max (a.x, b.x) + scrollX;
    // staves the rectangle touches (or the nearest one)
    int s0 = -1, s1 = -1;
    const int nOwn = std::min ((int) middleY.size(), (int) score->staves.size());
    for (int s = 0; s < nOwn; ++s)
        if (yb >= mid (s) - space * 6 && ya <= mid (s) + space * 6) { if (s0 < 0) s0 = s; s1 = s; }
    if (s0 < 0)
    {
        float best = 1e9f;
        for (int s = 0; s < nOwn; ++s)
            if (std::abs ((ya + yb) * 0.5f - mid (s)) < best) { best = std::abs ((ya + yb) * 0.5f - mid (s)); s0 = s1 = s; }
    }
    double t0 = tickAtX (xa), t1 = tickAtX (xb);
    const int m0 = score->measureAtTick ((Tick) t0), m1 = score->measureAtTick ((Tick) std::max (t0, t1 - 1));
    Selection sel;
    sel.active = true;
    sel.staffFrom = s0;
    sel.staffTo = s1;
    if (grid >= 10)
    {
        sel.start = score->measureStart (m0);
        sel.end = score->measureStart (m1) + score->measureCapacity (m1);
    }
    else if (grid > 0)
    {
        const Tick g0 = gridTicks (m0), ms0 = score->measureStart (m0), ms1 = score->measureStart (m1);
        sel.start = ms0 + ((Tick) t0 - ms0) / g0 * g0;
        sel.end = ms1 + (((Tick) std::ceil (t1) - ms1) + g0 - 1) / g0 * g0;
        if (sel.end <= sel.start) sel.end = sel.start + g0;
    }
    else
    {
        // free: exactly the entries the rectangle touches
        Tick lo = std::numeric_limits<Tick>::max(), hi = -1;
        for (int s = s0; s <= s1; ++s)
            for (int m = 0; m < (int) geo.measures.size(); ++m)
                for (int l = 0; l < kLayers; ++l)
                {
                    const auto& es = score->staves[(size_t) s].measures[(size_t) m].layers[(size_t) l];
                    const auto& egs = geo.measures[(size_t) m].entries[(size_t) s][(size_t) l];
                    Tick t = score->measureStart (m);
                    for (size_t i = 0; i < es.size(); ++i)
                    {
                        const float ex0 = egs[i].x - space * 0.3f, ex1 = egs[i].x + headWidth() + space * 0.3f;
                        if (ex1 >= xa && ex0 <= xb)
                        {
                            lo = std::min (lo, t);
                            hi = std::max (hi, t + std::max<Tick> (1, es[i].duration()));
                        }
                        t += es[i].duration();
                    }
                }
        if (hi < 0)
        {
            editor->clearSelection();
            editor->setSelection (editor->selection());
            return;
        }
        sel.start = lo;
        sel.end = hi;
    }
    if (extend && editor->selection().active)
    {
        const auto& old = editor->selection();
        sel.start = std::min (sel.start, old.start);
        sel.end = std::max (sel.end, old.end);
        sel.staffFrom = std::min (sel.staffFrom, old.staffFrom);
        sel.staffTo = std::max (sel.staffTo, old.staffTo);
    }
    editor->setSelection (sel);
}

void StaffView::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    if (! score || ! editor) return;
    dragStart = dragNow = e.position;
    drag = Drag::None;

    // a loop bracket: its ends stretch it, its middle moves it
    if (! loopLaneClick && ! (showLane && laneArea().contains (e.position)))
    {
        const auto c = e.position + juce::Point<float> (scrollX, scrollY);
        if (const int i = loopModeAt (c); i >= 0)
        {
            // its button: the next way to play (a right-click: its menu)
            const auto l = loops[(size_t) i];
            if (e.mods.isPopupMenu())
            {
                if (onLoopMenu) onLoopMenu (l.key, l.index, juce::Rectangle<int> (e.getScreenX(), e.getScreenY(), 1, 1));
            }
            else if (onLoopMode)
                onLoopMode (l.key, l.index);
            return;
        }
        if (const int i = loopDeleteAt (c); i >= 0 && ! e.mods.isPopupMenu())
        {
            const auto l = loops[(size_t) i];
            setHoverLoops (-1, -1, {});
            if (onLoopDeleted) onLoopDeleted (l.key, l.index);
            return;
        }
        for (int i = (int) loops.size() - 1; i >= 0; --i)
        {
            const auto band = loopBand (loops[(size_t) i]);
            if (band.isEmpty() || ! band.expanded (8.0f, 3.0f).contains (c)) continue;
            if (e.mods.isPopupMenu())
            {
                if (onLoopMenu) onLoopMenu (loops[(size_t) i].key, loops[(size_t) i].index, juce::Rectangle<int> (e.getScreenX(), e.getScreenY(), 1, 1));
                return;
            }
            dragLoop = i;
            dragLoopMoved = false;
            const float toStart = std::abs (c.x - band.getX()), toEnd = std::abs (c.x - band.getRight());
            dragLoopPart = std::min (toStart, toEnd) > 8.0f ? 2 : toStart < toEnd ? 0 : 1;
            dragLoopGrab = tickAtX (c.x);
            dragLoopWas = loops[(size_t) i];
            drag = Drag::Loop;
            repaint();
            return;
        }
        // beside the brackets: a drag draws a new one
        if (! e.mods.isPopupMenu())
            if (auto room = loopRoomAt (c))
            {
                newLoop = std::move (room);
                newLoopPlaced = false;
                dragLoopGrab = tickAtX (c.x);
                drag = Drag::NewLoop;
                return;
            }
    }

    // a playhead's handle: drag that track's playhead
    if (! (showLane && laneArea().contains (e.position)))
    {
        const auto c = e.position + juce::Point<float> (scrollX, scrollY);
        for (int i = (int) playheads.size() - 1; i >= 0; --i)
        {
            const auto& p = playheads[(size_t) i];
            const auto span = playheadSpan (p);
            if (! p.draggable || p.tick < 0 || span.isEmpty()) continue;
            const float x = playheadX (p.tick);
            // the handle in any tool; with the Select tool also the line itself
            const bool onHandle = juce::Rectangle<float> (x - 8.0f, span.getY() - 14.0f, 16.0f, 18.0f).contains (c);
            const bool onLine = tool == Tool::Select && std::abs (c.x - x) <= 5.0f && c.y >= span.getY() && c.y <= span.getBottom();
            if (onHandle || onLine)
            {
                draggedPlayhead = i;
                draggedPlayheadTick = p.tick;
                drag = Drag::Playhead;
                repaint();
                return;
            }
        }
    }

    // octave lines: drag a picked line's end to another note, or pick a line
    if (const auto* h = pickedHit(); h && h->kind < 6)
        for (int end = 0; end < (h->twoEnds ? 2 : 1); ++end)
        {
            const auto pt = (end == 0 ? h->startNote : h->endNote) - juce::Point<float> (scrollX, scrollY);
            if (pt.getDistanceFrom (e.position) < std::max (9.0f, space * 0.9f))
            {
                drag = Drag::LineEnd;
                draggedEnd = end;
                return;
            }
        }
    {
        const auto c = e.position + juce::Point<float> (scrollX, scrollY);
        for (const auto& h : lineHits)
            if (h.area.contains (c) && h.staff < (int) score->staves.size())
            {
                picked = { true, h.kind, h.staff, h.layer, h.span };
                repaint();
                if (onPickChanged) onPickChanged();
                return;
            }
        if (picked.active) { picked.active = false; repaint(); if (onPickChanged) onPickChanged(); }
    }

    // the full score: a staff's name, or another track's staff
    for (const auto& h : labelHits)
        if (h.area.contains (e.position))
        {
            if (onStaffLabel) onStaffLabel (h.key, h.area.toNearestInt());
            return;
        }
    if (! (showLane && laneArea().contains (e.position)))
        if (const int grp = otherAt (e.position); grp >= 0 && grp < (int) others.size())
        {
            if (onOtherClicked) onOtherClicked (others[(size_t) grp].key);
            return;
        }

    // velocity lane: pick a note, drag to change it (all selected notes move together); or draw, line, curve
    if (showLane && laneArea().contains (e.position))
    {
        if (e.position.y < laneArea().getY() + kLaneHeaderH) return;
        if (laneTool != LaneTool::Select)
        {
            editor->checkpoint();
            collectLaneNotes();
            drag = Drag::VelocityShape;
            lastDraw = e.position;
            bendingCurve = false;
            adjustingRes = false;
            resAmount = 0;
            resWidth = 0.1f;
            if (laneTool == LaneTool::Draw) shapeVelocities (e.position, e.position, true);
            return;
        }
        int s, m, l, i;
        if (laneHit (e.position, s, m, l, i))
        {
            const Tick t = score->measureStart (m) + score->onsetOf (s, m, l, i);
            if (! editor->selection().contains (s, t) || e.mods.isShiftDown())
            {
                Selection sel;
                if (e.mods.isShiftDown() && editor->selection().active) sel = editor->selection();
                const Tick d = std::max<Tick> (1, score->staves[(size_t) s].measures[(size_t) m].layers[(size_t) l][(size_t) i].duration());
                if (sel.active)
                {
                    sel.start = std::min (sel.start, t);
                    sel.end = std::max (sel.end, t + d);
                    sel.staffFrom = std::min (sel.staffFrom, s);
                    sel.staffTo = std::max (sel.staffTo, s);
                }
                else
                    sel = { true, s, s, t, t + d };
                editor->setSelection (sel);
            }
            // remember the selected notes and where their velocities started
            velDrag.clear();
            const auto& sel = editor->selection();
            for (int st = sel.staffFrom; st <= sel.staffTo; ++st)
                for (int mm = 0; mm < score->numMeasures(); ++mm)
                    for (int ll = 0; ll < kLayers; ++ll)
                    {
                        const auto& es = score->staves[(size_t) st].measures[(size_t) mm].layers[(size_t) ll];
                        Tick tt = score->measureStart (mm);
                        for (int ii = 0; ii < (int) es.size(); ++ii)
                        {
                            if (! es[(size_t) ii].rest && sel.contains (st, tt))
                                velDrag.push_back ({ st, mm, ll, ii, velocities[(size_t) st][(size_t) mm][(size_t) ll][(size_t) ii],
                                                     es[(size_t) ii].velocity, 0.0f });
                            tt += es[(size_t) ii].duration();
                        }
                    }
            editor->checkpoint();
            drag = Drag::Velocity;
        }
        else
        {
            editor->clearSelection();
            editor->setSelection (editor->selection());
        }
        repaint();
        return;
    }

    int staff, measure, entry, dia;
    if (! hitTest (e.position, staff, measure, entry, dia)) return;
    if (e.mods.isPopupMenu())
    {
        const auto& mg = geo.measures[(size_t) measure];
        showMeasureMenu (measure, juce::Rectangle<float> (mg.x - scrollX, 0, mg.width, (float) getHeight()).toNearestInt());
        return;
    }
    if (tool == Tool::Select)
    {
        selBeforeDrag = editor->selection();
        drag = Drag::Select;
        return;
    }
    followCursor = false;
    auto c = editor->cursor();
    Cursor to { staff, measure, entry, dia, c.layer };
    {
        // grid cursor: a click in the empty part of the measure goes to the nearest grid line there
        const Tick step = editor->cursorStep (measure);
        const Tick have = score->contentLength (staff, measure, c.layer), cap = score->measureCapacity (measure);
        const auto& egs = geo.measures[(size_t) measure].entries[(size_t) staff][(size_t) c.layer];
        if (step > 0 && step < cap && have < cap && entry >= (int) egs.size())
        {
            const double rel = tickAtX (e.position.x + scrollX) - (double) score->measureStart (measure);
            const Tick at = (Tick) std::llround (rel / (double) step) * step;
            if (at > have) to.gap = at - have;
        }
    }
    editor->setCursor (to);
    repaint();
}

void StaffView::mouseDrag (const juce::MouseEvent& e)
{
    dragNow = e.position;
    if (drag == Drag::LineEnd) { repaint(); return; }
    if (drag == Drag::NewLoop)
    {
        if (newLoop && (newLoopPlaced || e.getDistanceFromDragStart() > 4)) dragNewLoopTo (tickAtX (e.position.x + scrollX));
        repaint();
        return;
    }
    if (drag == Drag::Loop)
    {
        if (dragLoop >= 0 && dragLoop < (int) loops.size() && ! geo.measures.empty())
        {
            auto& l = loops[(size_t) dragLoop];
            if (dragLoopMoved || e.getDistanceFromDragStart() > 4)
            {
                dragLoopMoved = true;
                dragLoopTo (l, tickAtX (e.position.x + scrollX));
            }
        }
        repaint();
        return;
    }
    if (drag == Drag::Playhead)
    {
        const double t = tickAtX (e.position.x + scrollX);
        draggedPlayheadTick = e.mods.isAltDown() ? t : snapToGrid (t);
        repaint();
        return;
    }
    if (drag == Drag::VelocityShape)
    {
        if (laneTool == LaneTool::Draw)
        {
            shapeVelocities (lastDraw, e.position, true);
            lastDraw = e.position;
        }
        else if (laneTool == LaneTool::Curve && e.mods.isAltDown())
        {
            // Option: both ends stay put and the curve bends through the mouse. Left and right move the bend
            // along the curve (how soon it rises or falls), up and down set how deep it goes.
            // Shift as well: the bend stays put and the mouse sets a resonance bump at it instead.
            if (! bendingCurve)
            {
                bendingCurve = true;
                curveEnd = lastDraw;
            }
            if (e.mods.isShiftDown())
            {
                if (! adjustingRes)
                {
                    adjustingRes = true;
                    resAnchor = e.position;
                    resAmountAtAnchor = resAmount;
                    resWidthAtAnchor = resWidth;
                }
                const float h = std::max (1.0f, laneInner().getHeight());
                resAmount = juce::jlimit (-1.0f, 1.0f, resAmountAtAnchor + (resAnchor.y - e.position.y) / h);
                resWidth = juce::jlimit (0.02f, 0.4f, resWidthAtAnchor * std::exp ((e.position.x - resAnchor.x) / 120.0f));
            }
            else
            {
                if (adjustingRes) // back to moving the bend: it follows the mouse again from here
                    adjustingRes = false;
                const float span = curveEnd.x - dragStart.x;
                bendAt = std::abs (span) > 1.0f ? juce::jlimit (0.02f, 0.98f, (e.position.x - dragStart.x) / span) : 0.5f;
                const auto inner = laneInner();
                bendY = juce::jlimit (inner.getY(), inner.getBottom(), e.position.y);
            }
            dragNow = curveEnd;
            shapeVelocities (dragStart, curveEnd, false);
        }
        else
        {
            bendingCurve = false;
            adjustingRes = false;
            resAmount = 0;
            curveBend = e.mods.isShiftDown() ? 1.0f / curveBendBase : curveBendBase;
            lastDraw = e.position; // where the end is: Option freezes it here
            shapeVelocities (dragStart, e.position, false);
        }
        return;
    }
    if (drag == Drag::Velocity)
    {
        const float h = laneInner().getHeight();
        const int delta = juce::roundToInt ((dragStart.y - e.position.y) / std::max (1.0f, h) * 127.0f);
        for (const auto& v : velDrag)
            score->staves[(size_t) v.staff].measures[(size_t) v.measure].layers[(size_t) v.layer][(size_t) v.entry].velocity
                = juce::jlimit (1, 127, v.from + delta);
        if (onScoreEdited) onScoreEdited();
        repaint();
    }
    else if (drag == Drag::Select)
        repaint();
}

void StaffView::mouseUp (const juce::MouseEvent& e)
{
    if (drag == Drag::NewLoop)
    {
        drag = Drag::None;
        const auto l = std::exchange (newLoop, std::nullopt);
        hoverLoopRoom.reset();
        repaint();
        if (l && newLoopPlaced)
        {
            if (onLoopAdded) onLoopAdded (*l);
            return;
        }
        if (e.getDistanceFromDragStart() > 4) return;
        // just a click: it goes to the music there
        const juce::ScopedValueSetter<bool> through (loopLaneClick, true);
        mouseDown (e);
    }
    if (drag == Drag::Loop)
    {
        drag = Drag::None;
        if (dragLoop >= 0 && dragLoop < (int) loops.size())
        {
            const auto l = loops[(size_t) dragLoop];
            const bool moved = dragLoopMoved;
            dragLoop = -1;
            // a click without moving: on or off
            if (! moved && onLoopToggled) onLoopToggled (l.key, l.index);
            else if (moved && onLoopChanged) onLoopChanged (l);
        }
        dragLoop = -1;
        repaint();
        return;
    }
    if (drag == Drag::Playhead)
    {
        drag = Drag::None;
        if (draggedPlayhead >= 0 && draggedPlayhead < (int) playheads.size())
        {
            auto& p = playheads[(size_t) draggedPlayhead];
            if (e.getDistanceFromDragStart() < 3)
            {
                if (onPlayheadClicked) onPlayheadClicked (p.key);
            }
            else
            {
                p.tick = draggedPlayheadTick;
                if (onPlayheadMoved) onPlayheadMoved (p.key, draggedPlayheadTick);
            }
        }
        draggedPlayhead = -1;
        repaint();
        return;
    }
    if (drag == Drag::LineEnd)
    {
        drag = Drag::None;
        // the note nearest the drop, in the line's staff and layer
        const float x = e.position.x + scrollX;
        int bm = -1, bi = -1;
        float best = 1e9f;
        if (picked.active && picked.staff < (int) score->staves.size())
            for (int m = 0; m < (int) geo.measures.size(); ++m)
            {
                const auto& es = score->staves[(size_t) picked.staff].measures[(size_t) m].layers[(size_t) picked.layer];
                const auto& egs = geo.measures[(size_t) m].entries[(size_t) picked.staff][(size_t) picked.layer];
                for (int i = 0; i < (int) es.size() && i < (int) egs.size(); ++i)
                {
                    if (es[(size_t) i].rest || es[(size_t) i].notes.empty()) continue;
                    const float d = std::abs (egs[(size_t) i].x + headWidth() * 0.5f - x);
                    if (d < best) { best = d; bm = m; bi = i; }
                }
            }
        if (bm >= 0)
        {
            auto sp = picked.span;
            int m0 = sp.m0, i0 = sp.i0, m1 = sp.m1, i1 = sp.i1;
            if (picked.kind == 0 || picked.kind == 1)
            {
                if (draggedEnd == 0) { m0 = bm; i0 = bi; }
                else { m1 = bm; i1 = bi; }
                if (m1 < m0 || (m1 == m0 && i1 < i0)) { std::swap (m0, m1); std::swap (i0, i1); }
            }
            else
            {
                m0 = m1 = bm;
                i0 = i1 = bi;
            }
            const bool ok = picked.kind == 0 ? editor->reshapeOctaveLine (picked.staff, picked.layer, sp, m0, i0, m1, i1)
                                             : editor->moveMark (picked.kind, picked.staff, picked.layer, sp.m0, sp.i0, sp.m1, sp.i1, draggedEnd, bm, bi);
            if (ok)
            {
                picked.span = { sp.shift, m0, i0, m1, i1, true };
                spacingDirty = true;
                if (onScoreEdited) onScoreEdited();
            }
        }
        repaint();
        return;
    }
    if (drag == Drag::Select)
    {
        const bool click = e.getDistanceFromDragStart() < 4;
        if (click)
        {
            // a click selects the note under the mouse (grid "free"), or a grid cell / measure
            const auto p = e.position;
            selectRange (p.translated (-2, -2), p.translated (2, 2), e.mods.isShiftDown());
        }
        else
            selectRange (dragStart, e.position, e.mods.isShiftDown());
    }
    if (drag == Drag::Velocity || drag == Drag::VelocityShape)
        editor->edited();
    drag = Drag::None;
    velDrag.clear();
    repaint();
}

void StaffView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! editor || ! score) return;
    if (const auto c = e.position + juce::Point<float> (scrollX, scrollY);
        ! (showLane && laneArea().contains (e.position)) && (loopModeAt (c) >= 0 || loopDeleteAt (c) >= 0))
        return; // quick clicks on a bracket's buttons
    if (picked.active && (picked.kind == 7 || picked.kind == 8))
    {
        // double-click a key or time signature: straight to its dropdowns
        if (onEditSignature) onEditSignature (picked.kind);
        return;
    }
    if (showLane && laneArea().contains (e.position))
    {
        if (laneTool != LaneTool::Select || e.position.y < laneArea().getY() + kLaneHeaderH) return;
        // double-click a velocity: back to the dynamics' level
        int s, m, l, i;
        if (laneHit (e.position, s, m, l, i))
        {
            editor->checkpoint();
            score->staves[(size_t) s].measures[(size_t) m].layers[(size_t) l][(size_t) i].velocity = 0;
            editor->edited();
            repaint();
        }
        return;
    }
    int staff, measure, entry, dia;
    if (tool == Tool::Select && hitTest (e.position, staff, measure, entry, dia))
    {
        editor->setSelection ({ true, staff, staff, score->measureStart (measure), score->measureStart (measure) + score->measureCapacity (measure) });
        repaint();
    }
}

void StaffView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (drag == Drag::VelocityShape && laneTool == LaneTool::Curve && ! bendingCurve)
    {
        curveBendBase = juce::jlimit (1.0f / kMaxCurveBend, kMaxCurveBend, curveBendBase * (w.deltaY > 0 ? 1.15f : 1.0f / 1.15f));
        curveBend = e.mods.isShiftDown() ? 1.0f / curveBendBase : curveBendBase;
        dragNow = e.position;
        shapeVelocities (dragStart, e.position, false);
        return;
    }
    if (e.mods.isCommandDown())
    {
        setStaffSpace (space * (w.deltaY > 0 ? 1.1f : 0.9f));
        return;
    }
    if (e.mods.isAltDown())
    {
        // Option + wheel: the note spacing, everything closer together or further apart
        const float dy = std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : w.deltaX;
        setNoteSpacing (noteSpacing * (dy > 0 ? 1.06f : 1.0f / 1.06f));
        if (onNoteSpacingChanged) onNoteSpacingChanged (noteSpacing);
        return;
    }
    followCursor = false;
    const bool vertical = std::abs (w.deltaY) > std::abs (w.deltaX) && ! e.mods.isShiftDown();
    const float visibleH = (float) getHeight() - laneHeight();
    if (vertical && geo.totalHeight > visibleH && e.position.y < visibleH)
    {
        scrollY = juce::jlimit (0.0f, std::max (0.0f, geo.totalHeight - visibleH), scrollY - w.deltaY * space * 30.0f);
    }
    else
    {
        const float d = (std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY) * space * 40.0f;
        scrollX = juce::jlimit (0.0f, std::max (0.0f, geo.totalWidth - (float) getWidth()), scrollX - d);
    }
    repaint();
}

void StaffView::showTupletDialog()
{
    auto* w = new juce::AlertWindow ("Tuplet", "Notes : in the time of (for example 3:2, 5:4, 11:8)", juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("ratio", "3:2");
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<StaffView> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w] (int result) {
        if (! safe) return;
        if (result == 1)
        {
            const auto text = w->getTextEditorContents ("ratio").retainCharacters ("0123456789:/ ");
            auto parts = juce::StringArray::fromTokens (text, ":/ ", "");
            parts.removeEmptyStrings();
            if (parts.size() == 2 && parts[0].getIntValue() > 0 && parts[1].getIntValue() > 0)
                safe->editor->startTuplet (parts[0].getIntValue(), parts[1].getIntValue());
        }
        safe->grabKeyboardFocus();
        safe->repaint();
    }), true);
}

void StaffView::showDynamicsMenu()
{
    if (! editor || ! score) return;
    juce::PopupMenu menu;
    menu.addSectionHeader ("Dynamic (plays a fixed velocity)");
    for (int d = 0; d < (int) Dynamic::Count; ++d)
        menu.addItem (d + 1, juce::String (dynamicName ((Dynamic) d)) + "    velocity " + juce::String (score->playback.dynamicVelocity[(size_t) d]));
    juce::Component::SafePointer<StaffView> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withParentComponent (getTopLevelComponent()).withMousePosition(),
                        [safe] (int r) {
                            if (! safe || r <= 0) return;
                            safe->editor->perform (Command::SetDynamic, r);
                            safe->grabKeyboardFocus();
                            safe->repaint();
                        });
}
// ---------------------------------------------------------------- key choices

void addKeyChoices (juce::PopupMenu& menu, int curFifths, int curCode, std::function<void (int, int)> onPick, bool allScales)
{
    using staffpaper::keyFifthsFor; using staffpaper::keyCode; using staffpaper::scaleName; using staffpaper::kScaleCount;
    auto u = [] (const char* utf8) { return juce::String (juce::CharPointer_UTF8 (utf8)); };
    static const char* roots[12] = { "C", "C\xe2\x99\xaf / D\xe2\x99\xad", "D", "E\xe2\x99\xad", "E", "F",
                                     "F\xe2\x99\xaf / G\xe2\x99\xad", "G", "A\xe2\x99\xad", "A", "B\xe2\x99\xad", "B" };
    const int cur = curCode >= 0 ? curCode : keyCode (((curFifths * 7) % 12 + 12) % 12, 0);
    for (int r = 0; r < 12; ++r)
    {
        juce::PopupMenu sub;
        for (int sc = 0; sc < kScaleCount; ++sc)
        {
            // major, minor, Dorian, Phrygian, Lydian, Mixolydian, Locrian; a Bitwig scale already in use stays listed
            if (! allScales && sc > 6 && keyCode (r, sc) != cur) continue;
            const int f = keyFifthsFor (r, sc);
            const juce::String acc = f == 0 ? u ("no sharps or flats")
                                            : juce::String (std::abs (f)) + (f > 0 ? u ("\xe2\x99\xaf") : u ("\xe2\x99\xad"));
            const int code = keyCode (r, sc);
            sub.addItem (juce::String (scaleName (sc)) + "      " + acc, true, code == cur, [onPick, f, code] { onPick (f, code); });
            if (allScales && (sc == 6 || sc == 13 || sc == 18)) sub.addSeparator(); // modes | other heptatonic | blues and symmetric | pentatonic and triads
        }
        menu.addSubMenu (u (roots[r]), sub, true, nullptr, cur / 32 == r);
    }
}

// ---------------------------------------------------------------- measure menu

void StaffView::showMeasureMenu (int m, juce::Rectangle<int> area)
{
    if (! score || ! editor || m < 0 || m >= score->numMeasures()) return;
    juce::Component::SafePointer<StaffView> safe (this);
    const int staff = editor->cursor().staff;

    // Every action: snapshot for undo, change the score, notify.
    auto act = [safe] (std::function<void (Score&)> f) {
        return [safe, f] {
            if (! safe) return;
            safe->editor->checkpoint();
            f (*safe->score);
            safe->editor->edited();
            if (safe->onScoreEdited) safe->onScoreEdited();
            safe->repaint();
        };
    };

    juce::PopupMenu menu;
    menu.addSectionHeader ("Measure " + juce::String (m + 1));

    juce::PopupMenu time;
    const int common[][2] = { { 2, 4 }, { 3, 4 }, { 4, 4 }, { 5, 4 }, { 6, 4 }, { 2, 2 }, { 3, 2 }, { 3, 8 }, { 5, 8 }, { 6, 8 }, { 7, 8 }, { 9, 8 }, { 12, 8 } };
    const auto curTime = score->timeSigAt (m);
    for (auto& t : common)
    {
        const TimeSig ts { t[0], t[1] };
        time.addItem (juce::String (t[0]) + "/" + juce::String (t[1]), true, curTime == ts, act ([m, ts] (Score& s) {
            if (m == 0) s.timeSig = ts;
            else s.measures[(size_t) m].timeSig = ts;
        }));
    }
    time.addSeparator();
    for (int num = 1; num <= 15; ++num)
    {
        juce::PopupMenu sub;
        for (int den : { 1, 2, 4, 8, 16, 32 })
        {
            const TimeSig ts { num, den };
            sub.addItem (juce::String (num) + "/" + juce::String (den), true, curTime == ts, act ([m, ts] (Score& s) {
                if (m == 0) s.timeSig = ts;
                else s.measures[(size_t) m].timeSig = ts;
            }));
        }
        time.addSubMenu ("Other " + juce::String (num) + "/...", sub);
    }
    if (m > 0 && score->measures[(size_t) m].timeSig)
        time.addItem ("Delete the time signature change", act ([m] (Score& s) { s.measures[(size_t) m].timeSig.reset(); }));
    menu.addSubMenu ("Time signature", time);

    juce::PopupMenu key;
    addKeyChoices (key, score->keyAt (m), score->keyNameAt (m), [safe, m] (int f, int code) {
        if (safe && safe->editor && safe->editor->setKeyAt (m, f, code))
        {
            safe->spacingDirty = true;
            if (safe->onScoreEdited) safe->onScoreEdited();
            safe->repaint();
        }
    });
    if (m > 0 && score->measures[(size_t) m].keyFifths)
    {
        key.addSeparator();
        key.addItem ("Delete the key change", act ([m] (Score& s) { s.measures[(size_t) m].keyFifths.reset(); s.measures[(size_t) m].keyName = -1; }));
    }
    menu.addSubMenu ("Key signature", key);

    juce::PopupMenu clefStart, clefHere;
    for (int c = 0; c < (int) Clef::Count; ++c)
    {
        const Clef cl = (Clef) c;
        clefStart.addItem (clefName (cl), true, score->clefAt (staff, m) == cl, act ([m, staff, cl] (Score& s) {
            if (m == 0) s.staves[(size_t) staff].clef = cl;
            else s.staves[(size_t) staff].measures[(size_t) m].clefChange = cl;
        }));
    }
    const int entry = editor->cursor().measure == m ? editor->cursor().entry : 0;
    const int layer = editor->cursor().layer;
    const bool hasEntry = entry < (int) score->staves[(size_t) staff].measures[(size_t) m].layers[(size_t) layer].size();
    for (int c = 0; c < (int) Clef::Count; ++c)
    {
        const Clef cl = (Clef) c;
        clefHere.addItem (clefName (cl), hasEntry, false, act ([m, staff, entry, layer, cl] (Score& s) {
            s.staves[(size_t) staff].measures[(size_t) m].layers[(size_t) layer][(size_t) entry].clefBefore = cl;
        }));
    }
    if (hasEntry && score->staves[(size_t) staff].measures[(size_t) m].layers[(size_t) layer][(size_t) entry].clefBefore)
        clefHere.addItem ("Delete the clef change here", act ([m, staff, entry, layer] (Score& s) {
            s.staves[(size_t) staff].measures[(size_t) m].layers[(size_t) layer][(size_t) entry].clefBefore.reset();
        }));
    if (m > 0 && score->staves[(size_t) staff].measures[(size_t) m].clefChange)
        clefStart.addItem ("Delete the clef change", act ([m, staff] (Score& s) { s.staves[(size_t) staff].measures[(size_t) m].clefChange.reset(); }));
    menu.addSubMenu ("Clef at start of measure", clefStart);
    menu.addSubMenu ("Clef before the note at the insertion bar", clefHere, hasEntry);

    juce::PopupMenu dyn;
    for (int d = 0; d < (int) Dynamic::Count; ++d)
    {
        const bool on = hasEntry && score->staves[(size_t) staff].measures[(size_t) m].layers[(size_t) layer][(size_t) entry].dynamic == (Dynamic) d;
        dyn.addItem (dynamicName ((Dynamic) d), hasEntry, on, act ([m, staff, entry, layer, d, on] (Score& s) {
            auto& e = s.staves[(size_t) staff].measures[(size_t) m].layers[(size_t) layer][(size_t) entry];
            if (on) e.dynamic.reset(); else e.dynamic = (Dynamic) d;
        }));
    }
    menu.addSubMenu ("Dynamic at the insertion bar", dyn, hasEntry);

    juce::PopupMenu bars;
    for (int b = 0; b < (int) Barline::Count; ++b)
        bars.addItem (barlineName ((Barline) b), true, score->measures[(size_t) m].barline == (Barline) b,
                      act ([m, b] (Score& s) { s.measures[(size_t) m].barline = (Barline) b; }));
    menu.addSubMenu ("Barline at end", bars);

    juce::PopupMenu rep;
    const auto& info = score->measures[(size_t) m];
    rep.addItem ("Start repeat", true, info.repeatStart, act ([m] (Score& s) { s.measures[(size_t) m].repeatStart = ! s.measures[(size_t) m].repeatStart; }));
    rep.addItem ("End repeat", true, info.repeatEnd, act ([m] (Score& s) { s.measures[(size_t) m].repeatEnd = ! s.measures[(size_t) m].repeatEnd; }));
    juce::PopupMenu times;
    for (int t = 2; t <= 8; ++t)
        times.addItem ("Play " + juce::String (t) + " times", info.repeatEnd, info.repeatTimes == t,
                       act ([m, t] (Score& s) { s.measures[(size_t) m].repeatTimes = t; }));
    rep.addSubMenu ("End repeat plays", times, info.repeatEnd);
    juce::PopupMenu endings;
    const std::pair<const char*, unsigned> endingChoices[] = { { "None", 0u }, { "1st ending", 1u }, { "2nd ending", 2u }, { "3rd ending", 4u }, { "1st and 2nd", 3u } };
    for (auto [label, mask] : endingChoices)
        endings.addItem (label, true, info.endingMask == mask, act ([m, mask = mask] (Score& s) { s.measures[(size_t) m].endingMask = mask; }));
    rep.addSubMenu ("Ending", endings);
    menu.addSubMenu ("Repeats and endings", rep);

    if (m == 0)
    {
        const Tick len = score->contentLength (staff, 0);
        const bool pickup = info.pickupLength > 0;
        menu.addItem (pickup ? "Make full measure (remove pickup)" : "Make pickup measure from its notes", pickup || (len > 0 && len < score->timeSigAt (0).measureLength()), pickup,
                      act ([len, pickup] (Score& s) { s.measures[0].pickupLength = pickup ? 0 : len; }));
    }

    menu.addSeparator();
    menu.addItem ("Insert measure before", act ([m] (Score& s) { s.insertMeasure (m); }));
    menu.addItem ("Add measure after", act ([m] (Score& s) { s.insertMeasure (m + 1); }));
    menu.addItem ("Delete measure", score->numMeasures() > 1, false, act ([m] (Score& s) { s.removeMeasure (m); }));
    menu.addSeparator();
    menu.addItem ("Grand staff (splits at middle C)", true, score->isGrandStaff(), [this] { runCommand (Command::GrandStaff, 0); if (onScoreEdited) onScoreEdited(); });
    juce::PopupMenu chan;
    for (int c = 1; c <= 16; ++c)
        chan.addItem ("Channel " + juce::String (c), true, score->staves[(size_t) staff].midiChannel == c,
                      act ([staff, c] (Score& s) { s.staves[(size_t) staff].midiChannel = c; }));
    menu.addSubMenu ("MIDI channel for this staff", chan);

    menu.showMenuAsync (juce::PopupMenu::Options()
                            .withTargetScreenArea (localAreaToGlobal (area))
                            .withParentComponent (getTopLevelComponent()));
}
