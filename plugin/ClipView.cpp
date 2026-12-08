#include "ClipView.h"

#include "HouseLook.h"

using namespace staffpaper;

namespace
{
// Clip colours to pick from (0 = follow the track's colour).
const juce::uint32 kClipColours[] = { 0xffd9534f, 0xffe0a23b, 0xffccff66, 0xff4fbf7a, 0xff3bb6c4, 0xff4067d6, 0xff9b6ddf, 0xffd96fa8, 0xff8a8f98 };
const char* kClipColourNames[] = { "Red", "Orange", "Lime", "Green", "Teal", "Blue", "Purple", "Pink", "Grey" };

juce::Colour textOn (juce::Colour c) { return c.getPerceivedBrightness() > 0.6f ? juce::Colour (0xff171916) : juce::Colour (0xfff2f0e9); }
}

ClipView::ClipView (Project& p) : ownProject (p), prj (&p)
{
    theme = { juce::Colour (0xff20231f), juce::Colour (0xff2a2d28), juce::Colour (0xfff2f0e9), juce::Colour (0xffa4a69c),
              juce::Colour (0xff41443d), juce::Colour (0xffccff66), juce::Colour (0xff3ddc97) };
    stopAll.setTooltip ("Stop the launched clips");
    song.setTooltip ("Back to the song clip, which follows Bitwig's timeline");
    song.toggleLook = true;
    stopAll.onClick = [this] { if (onStop) onStop(); };
    song.onClick = [this] { if (onSong) onSong(); };
    quantize.onClick = [this] { showQuantizeMenu(); };
    for (auto* b : { &stopAll, &song, &quantize }) addAndMakeVisible (*b);
    addChildComponent (nameEditor);
    nameEditor.addListener (this);
    nameEditor.setJustification (juce::Justification::centredLeft);
    nameEditor.setIndents (4, 2);
}

void ClipView::setStatus (int p, int q, bool hp, double prog)
{
    if (p == playing && q == queued && hp == hostPlaying && std::abs (prog - progress) < 0.004) return;
    playing = p;
    queued = q;
    hostPlaying = hp;
    progress = prog;
    repaint();
}

void ClipView::showForeign (const Project* p, int selected, juce::Colour trackColour)
{
    // another track is being edited here: its clips fill the strip, and a click opens one of them
    const bool was = foreign;
    foreign = p != nullptr;
    if (foreign)
    {
        foreignCopy = *p;
        foreignCopy.selectedClip = juce::jlimit (0, std::max (0, (int) foreignCopy.clips.size() - 1), selected);
        foreignColour = trackColour;
        prj = &foreignCopy;
        finishRename (false);
    }
    else prj = &ownProject;
    for (auto* b : { &stopAll, &song, &quantize }) b->setEnabled (! foreign);
    if (was != foreign) scrollToSelected();
    repaint();
}

juce::Colour ClipView::clipColour (int i) const
{
    const auto track = foreign ? foreignColour : theme.trackColour;
    if (i < 0 || i >= (int) prj->clips.size()) return track;
    const auto c = prj->clips[(size_t) i].colour;
    return c == 0 ? track : juce::Colour (c);
}

juce::String ClipView::displayName (int i) const
{
    if (i < 0 || i >= (int) prj->clips.size()) return {};
    const juce::String n (prj->clips[(size_t) i].name);
    return hasOwnName (i) ? n : "Clip " + juce::String (i + 1);
}

bool ClipView::hasOwnName (int i) const
{
    if (i < 0 || i >= (int) prj->clips.size()) return false;
    const juce::String n = juce::String (prj->clips[(size_t) i].name).trim();
    if (n.isEmpty() || n == "Clip") return false;
    // "Clip 3" and the like are the automatic names
    return ! (n.startsWith ("Clip ") && n.substring (5).containsOnly ("0123456789"));
}

void ClipView::resized()
{
    const int h = getHeight() - 14;
    const int y = 7;
    stopAll.setBounds (8, y, 30, h);
    song.setBounds (42, y, 54, h);
    quantize.setBounds (getWidth() - rightReserve - 112, y + (h - 28) / 2, 104, 28);
    nameEditor.setVisible (false);
    renaming = -1;
}

juce::Rectangle<int> ClipView::slotsArea() const
{
    return { 106, 0, juce::jmax (0, getWidth() - 106 - 120 - rightReserve), getHeight() };
}

juce::Rectangle<int> ClipView::slotArea (int i) const
{
    const auto a = slotsArea();
    // slots sit kPad inside the lane, so the first one's edge and selection ring are never cut off
    return { a.getX() + kPad + i * (kSlot + kGap) - juce::roundToInt (scroll), 6, kSlot, getHeight() - 12 };
}

juce::Rectangle<int> ClipView::launchButton (int i) const
{
    return slotArea (i).withSize (22, 22);
}

int ClipView::visibleSlots() const
{
    // every clip, then empty slots out to the edge (at least one)
    const int fit = (int) std::ceil ((slotsArea().getWidth() - kPad + scroll) / (float) (kSlot + kGap));
    return std::max ((int) prj->clips.size() + 1, fit);
}

int ClipView::slotAt (juce::Point<int> p) const
{
    if (! slotsArea().contains (p)) return -1;
    for (int i = 0; i < visibleSlots(); ++i)
        if (slotArea (i).contains (p)) return i;
    return -1;
}

void ClipView::scrollToSelected()
{
    const auto a = slotsArea().reduced (kPad, 0);
    if (a.getWidth() <= 0) { scroll = 0; return; }
    const auto r = slotArea (prj->selectedClip).translated (juce::roundToInt (scroll), 0);
    if (r.getX() - scroll < a.getX()) scroll = (float) (r.getX() - a.getX());
    else if (r.getRight() - scroll > a.getRight()) scroll = (float) (r.getRight() - a.getRight());
    scroll = std::max (0.0f, scroll);
    repaint();
}

void ClipView::paint (juce::Graphics& g)
{
    {
        const float total = (float) ((int) prj->clips.size() + 1) * (kSlot + kGap) + 2 * kPad;
        scroll = juce::jlimit (0.0f, std::max (0.0f, total - (float) slotsArea().getWidth()), scroll);
    }
    const bool dark = theme.bg.getPerceivedBrightness() < 0.5f;
    g.fillAll (theme.bg);
    g.setColour (theme.line);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);

    song.setToggleState (playing == -1 && prj->songClip >= 0, juce::dontSendNotification);
    quantize.setGrid ((int) prj->quantize);
    quantize.setTooltip (juce::String ("Launch quantize: ") + launchQuantizeName (prj->quantize));

    // the launcher lane: a recessed strip the slots sit in
    const auto lane = slotsArea().toFloat().reduced (0, 3);
    g.setColour (dark ? juce::Colours::black.withAlpha (0.25f) : juce::Colours::black.withAlpha (0.05f));
    g.fillRoundedRectangle (lane, 8.0f);

    g.saveState();
    g.reduceClipRegion (slotsArea());
    const int n = (int) prj->clips.size();
    const int shown = visibleSlots();
    for (int i = 0; i < shown; ++i)
    {
        const auto r = slotArea (i).toFloat();
        if (r.getRight() < 0 || r.getX() > (float) getWidth()) continue;
        const bool hot = hover == i;

        if (i >= n)
        {
            // an empty slot: dark cell with a small stop square, like an empty launcher slot
            g.setColour (dark ? theme.slot.darker (0.25f) : theme.slot.brighter (0.4f));
            g.fillRoundedRectangle (r, 5.0f);
            g.setColour (theme.line.withAlpha (hot ? 1.0f : 0.6f));
            g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);
            if (! foreign && (i == n || hot))
            {
                g.setColour (hot ? theme.text : theme.dim);
                drawIcon (g, Icon::Plus, r.withSizeKeepingCentre (14, 14), 1.6f);
            }
            else
            {
                g.setColour (theme.line);
                g.drawRect (r.withSizeKeepingCentre (7, 7), 1.0f);
            }
            continue;
        }

        const auto& c = prj->clips[(size_t) i];
        auto col = clipColour (i);
        const bool selected = prj->selectedClip == i;
        const bool isPlaying = playing == i;
        const bool isQueued = queued == i;
        if (! selected) col = col.withMultipliedSaturation (0.85f).withMultipliedBrightness (dark ? 0.82f : 0.95f);
        if (hot) col = col.brighter (0.08f);

        // shadow, body, and a soft top light
        g.setColour (juce::Colours::black.withAlpha (dark ? 0.4f : 0.15f));
        g.fillRoundedRectangle (r.translated (0, 1), 5.0f);
        g.setGradientFill (juce::ColourGradient (col.brighter (0.12f), 0, r.getY(), col.darker (0.08f), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (juce::Colours::white.withAlpha (0.18f));
        g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + 4, r.getRight() - 4);

        const auto ink = textOn (col);
        // progress through the playing clip, along the bottom
        if (isPlaying)
        {
            auto bar = r.reduced (4, 0).removeFromBottom (6).withTrimmedBottom (3);
            g.setColour (ink.withAlpha (0.2f));
            g.fillRoundedRectangle (bar, 1.5f);
            g.setColour (ink.withAlpha (0.85f));
            g.fillRoundedRectangle (bar.withWidth ((float) (bar.getWidth() * juce::jlimit (0.0, 1.0, progress))), 1.5f);
        }

        // play triangle, top left
        auto lb = launchButton (i).toFloat();
        auto b = lb.withSizeKeepingCentre (8, 10).translated (1, 0);
        juce::Path tri;
        tri.addTriangle (b.getX(), b.getY(), b.getX(), b.getBottom(), b.getRight(), b.getCentreY());
        if (isPlaying)
        {
            g.setColour (theme.playing);
            g.fillEllipse (lb.withSizeKeepingCentre (16, 16));
            g.setColour (juce::Colour (0xff171916));
            g.fillPath (tri);
        }
        else if (isQueued)
        {
            g.setColour (ink);
            if ((juce::Time::getMillisecondCounter() / 250) % 2 == 0) g.fillPath (tri);
            else g.strokePath (tri, juce::PathStrokeType (1.2f));
        }
        else
        {
            g.setColour (ink.withAlpha (hot ? 0.95f : 0.7f));
            g.fillPath (tri);
        }

        // number, top right
        g.setColour (ink.withAlpha (0.9f));
        g.setFont (juce::FontOptions (HouseLook::uiFontName(), 12.0f, juce::Font::bold));
        g.drawText (juce::String (i + 1), r.withTrimmedRight (6).withHeight (22), juce::Justification::centredRight);

        // own name along the bottom, then small marks for song / one-shot
        auto textArea = r.reduced (5, 0).withTrimmedTop (21).withTrimmedBottom (isPlaying ? 7 : 3);
        juce::String marks;
        if (prj->songClip == i) marks << "song";
        else if (! c.loop) marks << "once";
        if (hasOwnName (i))
        {
            g.setColour (ink);
            g.setFont (juce::FontOptions (HouseLook::uiFontName(), 10.5f, juce::Font::bold));
            g.drawFittedText (displayName (i), textArea.toNearestInt(), juce::Justification::bottomLeft, 2, 0.85f);
        }
        else if (marks.isNotEmpty())
        {
            g.setColour (ink.withAlpha (0.7f));
            g.setFont (juce::FontOptions (HouseLook::uiFontName(), 9.5f, juce::Font::plain));
            g.drawText (marks, textArea, juce::Justification::bottomLeft);
        }

        if (selected)
        {
            g.setColour (dark ? juce::Colours::white : juce::Colour (0xff171916));
            g.drawRoundedRectangle (r.expanded (1.5f), 6.5f, 2.0f);
        }
        // being dragged to another place: it fades where it was
        if (reordering && i == dragFrom)
        {
            g.setColour (theme.bg.withAlpha (0.6f));
            g.fillRoundedRectangle (r.expanded (2.0f), 6.5f);
        }
    }
    if (reordering && dropAt >= 0)
    {
        // where it will go: a bar in the gap, and the clip itself under the mouse
        const auto from = slotArea (dragFrom).toFloat();
        const float gx = (float) slotArea (dropAt).getX() - (float) kGap * 0.5f;
        g.setColour (theme.text);
        g.fillRoundedRectangle (gx - 1.5f, from.getY() - 2.0f, 3.0f, from.getHeight() + 4.0f, 1.5f);
        auto ghost = from.withCentre ({ (float) dragX, from.getCentreY() });
        g.setColour (clipColour (dragFrom).withAlpha (0.55f));
        g.fillRoundedRectangle (ghost, 5.0f);
        g.setColour (theme.text);
        g.drawRoundedRectangle (ghost.reduced (0.5f), 5.0f, 1.5f);
    }
    g.restoreState();
}

void ClipView::addClip()
{
    if (foreign) return; // another track's clips change in its own window
    const int n = (int) prj->clips.size();
    Clip c;
    c.name = "Clip " + std::to_string (n + 1);
    c.colour = 0; // follows the track
    c.score = Score::makeEmpty (4);
    if (! prj->clips.empty())
    {
        const auto& prev = prj->clips[(size_t) prj->selectedClip].score;
        c.score.timeSig = prev.timeSig;
        c.score.keyFifths = prev.keyFifths;
        c.score.keyName = prev.keyName;
        if (prev.isGrandStaff()) c.score.setGrandStaff (true);
        for (size_t s = 0; s < c.score.staves.size() && s < prev.staves.size(); ++s)
        {
            c.score.staves[s].clef = prev.staves[s].clef;
            c.score.staves[s].midiChannel = prev.staves[s].midiChannel;
        }
        c.score.playback = prev.playback;
    }
    prj->clips.push_back (c);
    if (onSelect) onSelect (n);
    if (onProjectEdited) onProjectEdited();
    scrollToSelected();
}

void ClipView::duplicateClip (int i)
{
    if (foreign) return; // another track's clips change in its own window
    if (i < 0 || i >= (int) prj->clips.size()) return;
    auto c = prj->clips[(size_t) i];
    if (hasOwnName (i)) c.name += " copy";
    else c.name = "Clip " + std::to_string (i + 2);
    prj->clips.insert (prj->clips.begin() + i + 1, c);
    if (prj->songClip > i) prj->songClip++;
    if (onSelect) onSelect (i + 1);
    if (onProjectEdited) onProjectEdited();
    scrollToSelected();
    repaint();
}

void ClipView::deleteClip (int i)
{
    if (foreign) return; // another track's clips change in its own window
    if (i < 0 || i >= (int) prj->clips.size() || prj->clips.size() <= 1) return;
    prj->clips.erase (prj->clips.begin() + i);
    if (prj->songClip == i) prj->songClip = -1;
    else if (prj->songClip > i) prj->songClip--;
    prj->selectedClip = std::min (std::max (0, i - (i == (int) prj->clips.size() ? 1 : 0)), (int) prj->clips.size() - 1);
    if (onSelect) onSelect (prj->selectedClip);
    if (onProjectEdited) onProjectEdited();
    repaint();
}

void ClipView::moveClip (int from, int to)
{
    if (foreign) return; // another track's clips change in its own window
    const int n = (int) prj->clips.size();
    if (from < 0 || from >= n || to < 0 || to >= n || from == to) return;
    auto c = std::move (prj->clips[(size_t) from]);
    prj->clips.erase (prj->clips.begin() + from);
    prj->clips.insert (prj->clips.begin() + to, std::move (c));
    // every index that points at a clip follows it
    auto follow = [from, to] (int i) {
        if (i < 0) return i;
        if (i == from) return to;
        if (from < to && i > from && i <= to) return i - 1;
        if (from > to && i >= to && i < from) return i + 1;
        return i;
    };
    prj->songClip = follow (prj->songClip);
    playing = follow (playing);
    queued = follow (queued);
    if (onClipMoved) onClipMoved (from, to);
    if (onSelect) onSelect (to);
    prj->selectedClip = to;
    if (onProjectEdited) onProjectEdited();
    scrollToSelected();
    repaint();
}

int ClipView::gapAt (int x) const
{
    // the gap between slots nearest to x: 0 = before the first clip, size() = after the last
    const float rel = (float) (x - slotsArea().getX() - kPad) + scroll;
    return juce::jlimit (0, (int) prj->clips.size(), juce::roundToInt (rel / (float) (kSlot + kGap)));
}

void ClipView::toggleLoop (int i)
{
    if (foreign) return; // another track's clips change in its own window
    if (i < 0 || i >= (int) prj->clips.size()) return;
    prj->clips[(size_t) i].loop = ! prj->clips[(size_t) i].loop;
    if (onProjectEdited) onProjectEdited();
    repaint();
}

void ClipView::showQuantizeMenu()
{
    if (foreign) return; // another track's clips change in its own window
    juce::PopupMenu m;
    // the grid's pictures, and the clip (when the playing clip ends)
    for (int q = 0; q < (int) LaunchQuantize::Count; ++q)
    {
        juce::PopupMenu::Item it;
        it.itemID = q + 1;
        it.text = launchQuantizeName ((LaunchQuantize) q);
        it.customComponent = new GridMenuItem (q, prj->quantize == (LaunchQuantize) q);
        it.action = [this, q] {
            prj->quantize = (LaunchQuantize) q;
            if (onProjectEdited) onProjectEdited();
            repaint();
        };
        m.addItem (std::move (it));
    }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&quantize).withParentComponent (getTopLevelComponent()));
}

void ClipView::mouseMove (const juce::MouseEvent& e)
{
    const int h = slotAt (e.getPosition());
    if (h != hover)
    {
        hover = h;
        setMouseCursor (h >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void ClipView::mouseExit (const juce::MouseEvent&)
{
    if (hover != -1) { hover = -1; repaint(); }
}

void ClipView::mouseDown (const juce::MouseEvent& e)
{
    dragFrom = -1;
    dragStarted = false;
    const auto pos = e.getPosition();
    const int n = (int) prj->clips.size();
    const int slot = slotAt (pos);
    if (slot < 0) return;
    if (foreign)
    {
        // another track's clips: open one to edit; launching and changing them stay with that track
        if (slot < n && ! e.mods.isPopupMenu() && onSelectForeign) onSelectForeign (slot);
        return;
    }
    if (slot >= n)
    {
        if (! e.mods.isPopupMenu()) addClip();
        return;
    }
    if (e.mods.isPopupMenu()) { showClipMenu (slot); return; }
    if (launchButton (slot).contains (pos)) { if (onLaunch) onLaunch (slot); return; }
    if (onSelect) onSelect (slot);
    dragFrom = slot;
    repaint();
}

void ClipView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragFrom < 0 || dragStarted || e.getDistanceFromDragStart() < 8) return;
    // along the strip: move the clip to another place (as in Bitwig's launcher);
    // out of the strip (up or down): drag it out as MIDI, onto a Bitwig track or clip slot
    const auto pos = e.getPosition();
    if (pos.y >= -4 && pos.y <= getHeight() + 4)
    {
        // Graham's rule: hold the clip a moment before it moves, so a quick slip of the mouse doesn't move it
        if (! reordering && e.getLengthOfMousePress() < kHoldMs) return;
        reordering = true;
        dropAt = gapAt (pos.x);
        dragX = pos.x;
        // near the ends of the strip it scrolls
        const auto a = slotsArea();
        if (pos.x < a.getX() + 20) scroll = std::max (0.0f, scroll - 12.0f);
        else if (pos.x > a.getRight() - 20) scroll += 12.0f;
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        repaint();
        return;
    }
    reordering = false;
    dropAt = -1;
    dragStarted = true;
    setMouseCursor (juce::MouseCursor::NormalCursor);
    repaint();
    if (onDragOut) onDragOut (dragFrom, e);
}

void ClipView::mouseUp (const juce::MouseEvent& e)
{
    if (reordering && dragFrom >= 0 && dropAt >= 0)
    {
        const int to = dropAt > dragFrom ? dropAt - 1 : dropAt;
        reordering = false;
        if (to != dragFrom) moveClip (dragFrom, to);
    }
    // a click on a clip (not a hold-drag or a drag out) shows it and launches it, with the launch quantize (Graham, Dec 8)
    else if (dragFrom >= 0 && ! dragStarted && e.getDistanceFromDragStart() < 8 && dragFrom < (int) prj->clips.size() && onLaunch)
        onLaunch (dragFrom);
    reordering = false;
    dropAt = -1;
    dragFrom = -1;
    dragStarted = false;
    setMouseCursor (hover >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

void ClipView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int slot = slotAt (e.getPosition());
    if (! foreign && slot >= 0 && slot < (int) prj->clips.size() && ! launchButton (slot).contains (e.getPosition()))
        startRename (slot);
}

void ClipView::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    const float total = (float) ((int) prj->clips.size() + 1) * (kSlot + kGap);
    const float d = (std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY) * 300.0f;
    scroll = juce::jlimit (0.0f, std::max (0.0f, total + 2 * kPad - (float) slotsArea().getWidth()), scroll - d);
    repaint();
}

void ClipView::startRename (int i)
{
    if (foreign) return; // another track's clips change in its own window
    if (i < 0 || i >= (int) prj->clips.size()) return;
    prj->selectedClip = i;
    scrollToSelected();
    renaming = i;
    auto r = slotArea (i);
    nameEditor.setBounds (r.getX() - 4, r.getY() + 8, std::max (150, r.getWidth() + 8), 26);
    nameEditor.setFont (juce::FontOptions (HouseLook::uiFontName(), 13.0f, juce::Font::plain));
    nameEditor.setText (hasOwnName (i) ? juce::String (prj->clips[(size_t) i].name) : juce::String(), false);
    nameEditor.setTextToShowWhenEmpty ("Clip " + juce::String (i + 1), theme.dim);
    nameEditor.setVisible (true);
    nameEditor.toFront (true);
    nameEditor.selectAll();
    nameEditor.grabKeyboardFocus();
}

void ClipView::finishRename (bool keep)
{
    if (renaming < 0) return;
    const int i = renaming;
    renaming = -1;
    nameEditor.setVisible (false);
    if (keep && i < (int) prj->clips.size())
    {
        auto t = nameEditor.getText().trim();
        prj->clips[(size_t) i].name = (t.isEmpty() ? "Clip " + juce::String (i + 1) : t).toStdString();
        if (onProjectEdited) onProjectEdited();
    }
    if (onSelect) onSelect (prj->selectedClip);
    repaint();
}

void ClipView::showClipMenu (int i)
{
    if (foreign) return; // another track's clips change in its own window
    juce::PopupMenu m;
    auto changed = [this] { if (onProjectEdited) onProjectEdited(); repaint(); };
    m.addItem ("Launch", [this, i] { if (onLaunch) onLaunch (i); });
    m.addItem ("Rename", [this, i] { startRename (i); });
    m.addItem ("Loop", true, prj->clips[(size_t) i].loop, [this, i, changed] {
        prj->clips[(size_t) i].loop = ! prj->clips[(size_t) i].loop;
        changed();
    });
    m.addItem ("Song clip (follows Bitwig's timeline)", true, prj->songClip == i, [this, i, changed] {
        prj->songClip = prj->songClip == i ? -1 : i;
        changed();
    });
    m.addItem ("Duplicate", [this, i] { duplicateClip (i); });
    {
        // to another open instance: Move takes it away here, Copy leaves it; it arrives there as its last clip
        const auto targets = sendTargets ? sendTargets() : std::vector<std::pair<uint64_t, juce::String>> {};
        juce::PopupMenu moveTo, copyTo;
        for (const auto& t : targets)
        {
            const auto uid = t.first;
            moveTo.addItem (t.second, [this, i, uid] { if (onSendTo) onSendTo (i, uid, true); });
            copyTo.addItem (t.second, [this, i, uid] { if (onSendTo) onSendTo (i, uid, false); });
        }
        m.addSubMenu ("Move to track", moveTo, ! targets.empty());
        m.addSubMenu ("Copy to track", copyTo, ! targets.empty());
    }
    m.addItem ("Move left", i > 0, false, [this, i, changed] {
        std::swap (prj->clips[(size_t) i], prj->clips[(size_t) i - 1]);
        if (prj->selectedClip == i) prj->selectedClip--;
        if (prj->songClip == i) prj->songClip--; else if (prj->songClip == i - 1) prj->songClip++;
        changed();
    });
    m.addItem ("Move right", i + 1 < (int) prj->clips.size(), false, [this, i, changed] {
        std::swap (prj->clips[(size_t) i], prj->clips[(size_t) i + 1]);
        if (prj->selectedClip == i) prj->selectedClip++;
        if (prj->songClip == i) prj->songClip++; else if (prj->songClip == i + 1) prj->songClip--;
        changed();
    });
    juce::PopupMenu colour;
    colour.addItem ("Track colour", true, prj->clips[(size_t) i].colour == 0, [this, i, changed] {
        prj->clips[(size_t) i].colour = 0;
        changed();
    });
    for (size_t k = 0; k < std::size (kClipColours); ++k)
    {
        const auto c = kClipColours[k];
        colour.addColouredItem (2000 + (int) k, kClipColourNames[k], juce::Colour (c), true, prj->clips[(size_t) i].colour == c);
    }
    m.addSubMenu ("Colour", colour);
    m.addSeparator();
    m.addItem ("Delete", prj->clips.size() > 1, false, [this, i] { deleteClip (i); });
    juce::Component::SafePointer<ClipView> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (slotArea (i))).withParentComponent (getTopLevelComponent()),
                     [safe, i] (int r) {
                         if (! safe || r < 2000) return;
                         safe->prj->clips[(size_t) i].colour = kClipColours[(size_t) (r - 2000)];
                         if (safe->onProjectEdited) safe->onProjectEdited();
                         safe->repaint();
                     });
}
