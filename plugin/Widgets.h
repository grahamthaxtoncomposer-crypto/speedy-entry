// Buttons with drawn icons or music glyphs, in the house look.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "staffpaper/Score.h"

// How something plays, as small arrows in the middle of r: right = forwards, left = backwards, both = ping-pong.
void drawPlayDirection (juce::Graphics&, juce::Rectangle<float> r, staffpaper::PlayDirection);

enum class Icon
{
    None,
    Play, Stop, Rewind, Undo, Redo, Plus, Minus, Duplicate, Trash, Loop, Sliders, Keyboard,
    Import, Export, Drag, Sun, Moon, Speaker, Pencil, Arrow, Insert, StaffUp, StaffDown, Rename,
    Copy, Cut, Paste, Erase, Bars, Menu, Staff,
    // notation pictures
    Tie, SlurStart, SlurEnd, Beam, BeamBreak, BeamFlat, StemFlip, Hide, SelectBox, SelectAll, SelectMeasure,
    Metronome, GrandStaff, Frame, Clip, Transpose, Move, Tuplet, LineTool, CurveTool,
    WholeStep, HalfStep, OctaveStep, ZoomIn, ZoomOut, // a 1, and a stacked 1 over 2 as tall as that 1
    StaffMeasure, // one measure of a five-line staff
    Enharmonic, // a sharp and a flat with a two-headed arrow between them
    GridValue,  // the grid size: a small grid and the value it snaps to (IconButton::setGrid)
    Lengthen, Shorten, // a quarter note, a plus or minus, and a grid marked x
    MoveEarlier, MoveLater, // a quarter note, an arrow, and a grid marked x
    SplitStart, SplitClip, SplitEnd, // a measure cut at its start, in its middle (the insertion bar), at its end
    // small corner badges (drawn on top of a picture)
    ArrowUp, ArrowDown, ArrowLeft, ArrowRight, Lock, Swap, Auto, Cross, Measure,
    Velocity, // three velocity nodes on stems, as in the lane
    NoteBadge, UpDown, // a small note (sounds as entered); an up-and-down arrow (sounds as you move)
    Unlock, // an open padlock (the My tools bar can be dragged sideways)
    Custom, // a wrench: the My tools bars
    MoveLayers, // "1 -> 2": two layer numbers with an arrow between them, drawn large
    // a clip's play mode: Loop, then Once (an arrow up to a bar) and Next (an arrow into the next clip); clips linked
    PlayOnce, PlayNext, Link,
    PlayCustom // the custom loop: a round arrow with a dot in it
};

// The icon drawn into a box (strokes and fills in the current colour).
void drawIcon (juce::Graphics&, Icon, juce::Rectangle<float> box, float stroke = 1.5f);

// The grid size as a picture: a small grid and, beside it, what it snaps to
// (0 = free: a freehand line, 1..9 = 128th ... double whole note, 10 = a measure).
// grid < 0 draws the grid alone with an x in it ("one grid step").
void drawGridPicture (juce::Graphics&, juce::Rectangle<float> box, int grid, juce::Colour ink, bool withGrid = true);
float gridPictureWidth (int grid, float height);

// A pop-up menu row that is just the grid picture (11 = the clip: when the playing clip ends), with a dot when it is the current one.
struct GridMenuItem : juce::PopupMenu::CustomComponent
{
    GridMenuItem (int g, bool on) : grid (g), current (on) {}
    void getIdealSize (int& w, int& h) override { w = 110; h = 30; }
    void paint (juce::Graphics&) override;
    int grid;
    bool current;
};

class IconButton : public juce::Button
{
public:
    explicit IconButton (Icon icon = Icon::None, const juce::String& text = {});

    void setIcon (Icon i) { icon = i; repaint(); }
    // A music glyph (Bravura) instead of a drawn icon; size is the em in px.
    void setGlyph (const juce::String& glyphs, float size, float yOffset = 0.0f);
    void setText (const juce::String& t) { setButtonText (t); repaint(); }
    // A small second picture in the lower right corner (an arrow, a lock...), like a tool palette's badge.
    void setBadge (Icon b) { badge = b; repaint(); }
    // Draw five staff lines behind the glyph and put the glyph's origin on this line (0 = bottom ... 4 = top),
    // the way clefs and time signatures sit on a staff. Two glyph lines ("4\n4") sit on lines 3 and 1.
    void setStaffLine (int line) { staffLine = line; repaint(); }
    // Draws this swatch dot on the right (used by the colour button).
    void setSwatch (juce::Colour c) { swatch = c; repaint(); }
    // With Icon::GridValue: the grid size to show (see drawGridPicture).
    void setGrid (int g) { gridValue = g; repaint(); }
    // Text in the glyph font only (e.g. dynamics), no icon.
    bool toggleLook = false; // muted when off, accent when on, even if it doesn't toggle itself
    // a right-click (or Ctrl-click) calls this instead of clicking the button
    std::function<void()> onRightClick;
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (onRightClick && e.mods.isPopupMenu()) { rightDown = true; return; }
        rightDown = false;
        juce::Button::mouseDown (e);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (rightDown) { rightDown = false; if (onRightClick && contains (e.getPosition())) onRightClick(); return; }
        juce::Button::mouseUp (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (! rightDown) juce::Button::mouseDrag (e); }

    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
    int idealWidth() const;

private:
    Icon icon, badge = Icon::None;
    bool rightDown = false;
    int staffLine = -1, gridValue = 0;
    juce::String glyph;
    float glyphSize = 0, glyphY = 0;
    juce::Colour swatch = juce::Colours::transparentBlack;
};


// A circular strip of the 19 numbered colours (as in AUv3:2): drag or scroll sideways, it never ends;
// each swatch shows only its number; the current one has a thick outline; taken ones are crossed out.
class ColourStrip : public juce::Component
{
public:
    int current = 0;                               // 0 = none chosen
    std::function<juce::String (int)> takenBy;     // non-empty: that colour belongs to another track
    std::function<void (int)> onPick;
    void centreOn (int n) { offset = (float) (n > 0 ? n - 1 : 0); repaint(); }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    float swatch = 48.0f, gap = 8.0f;

private:
    float offset = 0;      // the swatch (0-based, unwrapped) at the centre
    float dragFrom = 0;
    bool dragged = false;
    int numberAt (float x) const;
};

// The Colour button's panel: this track's colour, and the selection colour (or the track's).
class ColourPanel : public juce::Component
{
public:
    ColourPanel();
    ColourStrip track, selection;
    juce::ToggleButton sameAsTrack { "Opposite of the track (automatic)" };
    void paint (juce::Graphics&) override;
    void resized() override;
    static int preferredWidth() { return 7 * 56 + 24; } // wide enough for the toggle too
    static int preferredHeight() { return 168; }
};
