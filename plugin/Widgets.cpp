#include "Widgets.h"
#include "NumberedColours.h"
#include "HouseLook.h"

#include "Glyphs.h"
#include "HouseLook.h"

void drawIcon (juce::Graphics& g, Icon icon, juce::Rectangle<float> box, float stroke)
{
    // icons are drawn on a 16 x 16 grid
    const float s = std::min (box.getWidth(), box.getHeight()) / 16.0f;
    const float ox = box.getCentreX() - 8.0f * s, oy = box.getCentreY() - 8.0f * s;
    auto P = [&] (float x, float y) { return juce::Point<float> (ox + x * s, oy + y * s); };
    juce::Path p;
    auto line = [&] (float x1, float y1, float x2, float y2) {
        p.startNewSubPath (P (x1, y1));
        p.lineTo (P (x2, y2));
    };
    auto rrect = [&] (float x, float y, float w, float h, float r) { p.addRoundedRectangle (ox + x * s, oy + y * s, w * s, h * s, r * s); };
    const juce::PathStrokeType st (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    auto strokeIt = [&] { g.strokePath (p, st); };
    auto fillIt = [&] { g.fillPath (p); };
    auto head = [&] (float cx, float cy) { // a black notehead, tilted like the real one
        juce::Path h;
        h.addEllipse (-2.3f * s, -1.55f * s, 4.6f * s, 3.1f * s);
        p.addPath (h, juce::AffineTransform::rotation (-0.35f).translated (P (cx, cy)));
    };
    auto arrowHead = [&] (float x, float y, float dx, float dy) { // open chevron pointing along (dx, dy)
        const float nx = -dy, ny = dx;
        line (x - dx * 3 + nx * 3, y - dy * 3 + ny * 3, x, y);
        p.lineTo (P (x - dx * 3 - nx * 3, y - dy * 3 - ny * 3));
    };

    switch (icon)
    {
        case Icon::None: return;
        case Icon::Play:
            p.addTriangle (P (4.5f, 3), P (4.5f, 13), P (13, 8));
            fillIt();
            return;
        case Icon::Stop:
            rrect (4, 4, 8, 8, 1);
            fillIt();
            return;
        case Icon::Rewind:
            rrect (3, 3.5f, 2, 9, 0.5f);
            p.addTriangle (P (13, 3.5f), P (13, 12.5f), P (5.5f, 8));
            fillIt();
            return;
        case Icon::Undo:
        case Icon::Redo:
        {
            const bool undo = icon == Icon::Undo;
            auto X = [&] (float x) { return undo ? x : 16 - x; };
            p.startNewSubPath (P (X (4), 7));
            p.lineTo (P (X (10), 7));
            p.quadraticTo (P (X (13.5f), 7), P (X (13.5f), 10));
            p.quadraticTo (P (X (13.5f), 13), P (X (10), 13));
            p.lineTo (P (X (7), 13));
            line (X (7), 4, X (4), 7);
            p.lineTo (P (X (7), 10));
            strokeIt();
            return;
        }
        case Icon::Plus: line (8, 3, 8, 13); line (3, 8, 13, 8); strokeIt(); return;
        case Icon::Minus: line (3, 8, 13, 8); strokeIt(); return;
        case Icon::Custom: // a spanner: "my tools". Round head with an open jaw at the top right, a long solid
        {                  // straight handle with a rounded end
            // drawn along its own axis (u along the handle, v across), then turned 45 degrees about the centre
            const auto t = juce::AffineTransform::rotation (-juce::MathConstants<float>::pi * 0.25f)
                               .scaled (s * 1.12f).translated (ox + 8.0f * s, oy + 8.0f * s); // fill the box: the diagonal is long
            juce::Path w;
            w.addRoundedRectangle (-8.0f, -1.2f, 12.4f, 2.4f, 1.2f); // the handle: long, solid, a rounded end
            w.addEllipse (4.6f - 3.4f, -3.4f, 6.8f, 6.8f);              // the head
            w.applyTransform (t);
            // cut away: the jaw (a slot with a round bottom)
            auto cutAway = [&] (juce::Path cut) {
                cut.applyTransform (t);
                juce::Path keep;
                keep.addRectangle (box.expanded (8.0f));
                keep.addPath (cut);
                keep.setUsingNonZeroWinding (false);
                g.reduceClipRegion (keep);
            };
            juce::Graphics::ScopedSaveState saved (g);
            { juce::Path c; c.addRectangle (4.4f, -1.25f, 6.0f, 2.5f); cutAway (c); }
            { juce::Path c; c.addEllipse (4.4f - 1.25f, -1.25f, 2.5f, 2.5f); cutAway (c); }
            g.fillPath (w);
            return;
        }
        case Icon::Duplicate:
            rrect (2.5f, 2.5f, 8, 8, 1.5f);
            p.startNewSubPath (P (6, 13.5f));
            p.lineTo (P (12, 13.5f));
            p.quadraticTo (P (13.5f, 13.5f), P (13.5f, 12));
            p.lineTo (P (13.5f, 6));
            strokeIt();
            return;
        case Icon::Trash:
            line (2.5f, 4.5f, 13.5f, 4.5f);
            line (6, 4.5f, 6.5f, 2.5f);
            p.lineTo (P (9.5f, 2.5f));
            p.lineTo (P (10, 4.5f));
            p.startNewSubPath (P (4, 4.5f));
            p.lineTo (P (4.8f, 13.5f));
            p.lineTo (P (11.2f, 13.5f));
            p.lineTo (P (12, 4.5f));
            line (6.8f, 7, 7, 11);
            line (9.2f, 7, 9, 11);
            strokeIt();
            return;
        case Icon::Loop:
            p.startNewSubPath (P (3, 9));
            p.lineTo (P (3, 7));
            p.quadraticTo (P (3, 4.5f), P (5.5f, 4.5f));
            p.lineTo (P (12.5f, 4.5f));
            arrowHead (12.5f, 4.5f, 1, 0);
            p.startNewSubPath (P (13, 7));
            p.lineTo (P (13, 9));
            p.quadraticTo (P (13, 11.5f), P (10.5f, 11.5f));
            p.lineTo (P (3.5f, 11.5f));
            arrowHead (3.5f, 11.5f, -1, 0);
            strokeIt();
            return;
        case Icon::Sliders:
            line (2.5f, 4, 13.5f, 4); line (2.5f, 8, 13.5f, 8); line (2.5f, 12, 13.5f, 12);
            strokeIt();
            p.clear();
            p.addEllipse (P (8.5f, 2).x, P (8.5f, 2).y, 4 * s, 4 * s);
            p.addEllipse (P (3.5f, 6).x, P (3.5f, 6).y, 4 * s, 4 * s);
            p.addEllipse (P (7, 10).x, P (7, 10).y, 4 * s, 4 * s);
            fillIt();
            return;
        case Icon::Keyboard:
            rrect (1.5f, 4, 13, 8.5f, 1.5f);
            strokeIt();
            p.clear();
            for (int row = 0; row < 2; ++row)
                for (int k = 0; k < 5; ++k)
                    p.addRectangle (P (3.4f + k * 2.1f, 5.8f + row * 2.2f).x, P (0, 5.8f + row * 2.2f).y, 1.1f * s, 1.1f * s);
            p.addRectangle (P (5, 10.3f).x, P (5, 10.3f).y, 6 * s, 1.1f * s);
            fillIt();
            return;
        case Icon::Import: // an arrow down into an open tray (the usual picture for bringing a file in)
        case Icon::Export: // an arrow up out of an open tray (the usual picture for sending a file out)
        {
            p.startNewSubPath (P (2.5f, 9));
            p.lineTo (P (2.5f, 13.5f));
            p.lineTo (P (13.5f, 13.5f));
            p.lineTo (P (13.5f, 9));
            if (icon == Icon::Import)
            {
                line (8, 1.5f, 8, 10.5f);
                arrowHead (8, 10.5f, 0, 1);
            }
            else
            {
                line (8, 10.5f, 8, 1.8f);
                arrowHead (8, 1.8f, 0, -1);
            }
            strokeIt();
            return;
        }
        case Icon::Drag:
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 2; ++c)
                    p.addEllipse (P (5.2f + c * 4, 3.2f + r * 4).x, P (0, 3.2f + r * 4).y, 1.8f * s, 1.8f * s);
            fillIt();
            return;
        case Icon::Sun:
            p.addEllipse (P (5, 5).x, P (5, 5).y, 6 * s, 6 * s);
            for (int i = 0; i < 8; ++i)
            {
                const float a = (float) i * juce::MathConstants<float>::pi / 4.0f;
                line (8 + std::cos (a) * 5.2f, 8 + std::sin (a) * 5.2f, 8 + std::cos (a) * 6.8f, 8 + std::sin (a) * 6.8f);
            }
            strokeIt();
            return;
        case Icon::Moon:
        {
            p.startNewSubPath (P (11.5f, 2.6f));
            p.cubicTo (P (6, 2.5f), P (4.5f, 9), P (8.5f, 12));
            p.cubicTo (P (10.5f, 13.4f), P (13, 13), P (14, 11.5f));
            p.cubicTo (P (10, 12.5f), P (7, 7), P (11.5f, 2.6f));
            p.closeSubPath();
            p.applyTransform (juce::AffineTransform::translation (-1.5f * s, 0));
            fillIt();
            return;
        }
        case Icon::Speaker:
            p.startNewSubPath (P (2.5f, 6));
            p.lineTo (P (5, 6));
            p.lineTo (P (8.5f, 3));
            p.lineTo (P (8.5f, 13));
            p.lineTo (P (5, 10));
            p.lineTo (P (2.5f, 10));
            p.closeSubPath();
            strokeIt();
            p.clear();
            p.addCentredArc (P (8.5f, 8).x, P (8.5f, 8).y, 2.8f * s, 2.8f * s, 0, 0.6f, 2.55f, true);
            p.addCentredArc (P (8.5f, 8).x, P (8.5f, 8).y, 5.3f * s, 5.3f * s, 0, 0.6f, 2.55f, true);
            strokeIt();
            return;
        case Icon::Pencil:
            p.startNewSubPath (P (3, 13));
            p.lineTo (P (3.6f, 10.2f));
            p.lineTo (P (10.8f, 3));
            p.lineTo (P (13, 5.2f));
            p.lineTo (P (5.8f, 12.4f));
            p.closeSubPath();
            line (9.3f, 4.5f, 11.5f, 6.7f);
            strokeIt();
            return;
        case Icon::Arrow:
            p.startNewSubPath (P (4, 2.5f));
            p.lineTo (P (4, 13));
            p.lineTo (P (6.8f, 10.4f));
            p.lineTo (P (8.8f, 14));
            p.lineTo (P (10.4f, 13.2f));
            p.lineTo (P (8.5f, 9.6f));
            p.lineTo (P (12.2f, 9.4f));
            p.closeSubPath();
            strokeIt();
            return;
        case Icon::Insert:
            line (5, 2.5f, 5, 13.5f);
            line (3.5f, 2.5f, 6.5f, 2.5f);
            line (3.5f, 13.5f, 6.5f, 13.5f);
            line (8, 8, 13.5f, 8);
            arrowHead (13.5f, 8, 1, 0);
            strokeIt();
            return;
        case Icon::StaffUp:
        case Icon::StaffDown:
        {
            const bool up = icon == Icon::StaffUp;
            for (int i = 0; i < 3; ++i) line (1.5f, (up ? 3.0f : 10.0f) + i * 2.0f, 9, (up ? 3.0f : 10.0f) + i * 2.0f);
            strokeIt();
            p.clear();
            line (12.5f, up ? 13 : 3, 12.5f, up ? 3.5f : 12.5f);
            arrowHead (12.5f, up ? 3.5f : 12.5f, 0, up ? -1.0f : 1.0f);
            strokeIt();
            p.clear();
            const float hy = up ? 12.0f : 4.0f;
            p.addEllipse (P (3, hy - 1.5f).x, P (3, hy - 1.5f).y, 4 * s, 3 * s);
            fillIt();
            return;
        }
        case Icon::Rename:
            rrect (1.5f, 4.5f, 13, 7, 1.5f);
            line (5, 6.5f, 5, 9.5f);
            strokeIt();
            return;
        case Icon::Copy:
            rrect (2.5f, 2.5f, 8, 8, 1.5f);
            rrect (5.5f, 5.5f, 8, 8, 1.5f);
            strokeIt();
            return;
        case Icon::Cut:
            p.addEllipse (P (2.5f, 10).x, P (2.5f, 10).y, 3.5f * s, 3.5f * s);
            p.addEllipse (P (10, 10).x, P (10, 10).y, 3.5f * s, 3.5f * s);
            line (5.3f, 10.5f, 11.5f, 2.5f);
            line (10.7f, 10.5f, 4.5f, 2.5f);
            strokeIt();
            return;
        case Icon::Paste:
            rrect (3, 3.5f, 10, 10.5f, 1.5f);
            rrect (6, 2, 4, 3, 0.8f);
            strokeIt();
            return;
        case Icon::Erase:
            p.startNewSubPath (P (6, 13));
            p.lineTo (P (2.5f, 9.5f));
            p.lineTo (P (9, 3));
            p.lineTo (P (13.5f, 7.5f));
            p.lineTo (P (8, 13));
            p.closeSubPath();
            line (5.8f, 6.2f, 10.3f, 10.7f);
            line (8, 13, 13.5f, 13);
            strokeIt();
            return;
        case Icon::Bars:
            line (3, 3, 3, 13); line (13, 3, 13, 13); line (8, 3, 8, 13);
            strokeIt();
            return;
        case Icon::Menu:
            line (3, 4.5f, 13, 4.5f); line (3, 8, 13, 8); line (3, 11.5f, 13, 11.5f);
            strokeIt();
            return;
        case Icon::Staff:
            // five staff lines and a barline
            for (int k = 0; k < 5; ++k) line (2, 3.5f + k * 2.25f, 14, 3.5f + k * 2.25f);
            line (14, 3.5f, 14, 12.5f);
            strokeIt();
            return;

        // ---- notation pictures ----
        case Icon::Tie: // two quarter notes, stems up, tied underneath
            head (3.6f, 10.5f);
            head (11.4f, 10.5f);
            fillIt();
            p.clear();
            line (5.7f, 10, 5.7f, 1.5f);
            line (13.5f, 10, 13.5f, 1.5f);
            p.startNewSubPath (P (3.8f, 13.4f));
            p.quadraticTo (P (7.5f, 16.2f), P (11.2f, 13.4f));
            strokeIt();
            return;
        case Icon::SlurStart:
        case Icon::SlurEnd:
        {
            const bool start = icon == Icon::SlurStart;
            auto X = [&] (float x) { return start ? x : 16 - x; };
            // a quarter note (stem up) with the slur leaving it, or arriving at it, underneath
            head (X (3.8f), 9);
            fillIt();
            p.clear();
            line (X (3.8f) + 2.1f, 8.5f, X (3.8f) + 2.1f, 1.0f);
            p.startNewSubPath (P (X (3.6f), 11.8f));
            p.cubicTo (P (X (5.5f), 15.6f), P (X (11), 15.6f), P (X (15), 12.5f));
            strokeIt();
            return;
        }
        case Icon::Beam:
        case Icon::BeamBreak:
        case Icon::BeamFlat:
        {
            const float y1 = icon == Icon::BeamFlat ? 3.0f : 4.5f, y2 = icon == Icon::BeamFlat ? 3.0f : 2.0f;
            head (4.2f, 12.5f);
            head (11.7f, icon == Icon::BeamFlat ? 12.5f : 11);
            fillIt();
            p.clear();
            line (6, 12.2f, 6, y1);
            line (13.5f, icon == Icon::BeamFlat ? 12.2f : 10.7f, 13.5f, y2);
            strokeIt();
            p.clear();
            auto beam = [&] (float xa, float xb) {
                auto y = [&] (float x) { return y1 + (y2 - y1) * (x - 6) / 7.5f; };
                p.startNewSubPath (P (xa, y (xa) - 0.2f));
                p.lineTo (P (xb, y (xb) - 0.2f));
                p.lineTo (P (xb, y (xb) + 2.2f));
                p.lineTo (P (xa, y (xa) + 2.2f));
                p.closeSubPath();
            };
            if (icon == Icon::BeamBreak) { beam (5.3f, 8.4f); beam (11.1f, 14.2f); }
            else beam (5.3f, 14.2f);
            fillIt();
            return;
        }
        case Icon::StemFlip:
            head (8, 8);
            fillIt();
            p.clear();
            line (10, 7.6f, 10, 1.5f);
            line (6, 8.4f, 6, 14.5f);
            strokeIt();
            return;
        case Icon::Hide:
            p.startNewSubPath (P (1.5f, 8));
            p.quadraticTo (P (8, 1.5f), P (14.5f, 8));
            p.quadraticTo (P (8, 14.5f), P (1.5f, 8));
            p.closeSubPath();
            p.addEllipse (P (6, 6).x, P (6, 6).y, 4 * s, 4 * s);
            line (2.5f, 13.5f, 13.5f, 2.5f);
            strokeIt();
            return;
        case Icon::SelectBox:
        case Icon::SelectAll:
        case Icon::SelectMeasure:
        {
            rrect (1.5f, 2.5f, 13, 11, 1.5f);
            juce::Path dashed;
            const float dash[] = { 2.0f * s, 1.6f * s };
            st.createDashedStroke (dashed, p, dash, 2);
            g.fillPath (dashed);
            p.clear();
            if (icon == Icon::SelectAll)
                for (int k = 0; k < 3; ++k) line (4, 5.5f + k * 2.5f, 12, 5.5f + k * 2.5f);
            if (icon == Icon::SelectMeasure)
            {
                line (5, 4.5f, 5, 11.5f);
                line (11, 4.5f, 11, 11.5f);
            }
            strokeIt();
            return;
        }
        case Icon::Metronome:
            p.startNewSubPath (P (4, 14));
            p.lineTo (P (6.5f, 2));
            p.lineTo (P (9.5f, 2));
            p.lineTo (P (12, 14));
            p.closeSubPath();
            line (4.8f, 10.5f, 11.2f, 10.5f);
            line (8, 10.5f, 12.5f, 4);
            strokeIt();
            return;
        case Icon::GrandStaff:
            p.startNewSubPath (P (3.6f, 1.5f));
            p.quadraticTo (P (2.4f, 2), P (2.4f, 4.5f));
            p.lineTo (P (2.4f, 6.5f));
            p.quadraticTo (P (2.4f, 8), P (1.2f, 8));
            p.quadraticTo (P (2.4f, 8), P (2.4f, 9.5f));
            p.lineTo (P (2.4f, 11.5f));
            p.quadraticTo (P (2.4f, 14), P (3.6f, 14.5f));
            for (int k = 0; k < 3; ++k)
            {
                line (5, 2.5f + k * 2, 14.5f, 2.5f + k * 2);
                line (5, 9.5f + k * 2, 14.5f, 9.5f + k * 2);
            }
            strokeIt();
            return;
        case Icon::Frame:
            rrect (1.5f, 2.5f, 13, 11, 2);
            line (6, 4.5f, 6, 11.5f);
            strokeIt();
            return;
        case Icon::Clip:
            rrect (1.5f, 3.5f, 13, 9, 2);
            strokeIt();
            p.clear();
            p.addTriangle (P (6.5f, 5.8f), P (6.5f, 10.2f), P (10.2f, 8));
            fillIt();
            return;
        case Icon::SplitStart:
        case Icon::SplitClip:
        case Icon::SplitEnd:
        {
            // one measure (three staff lines between two barlines) and the cut: a line through it, longer than
            // the barlines, with a small pointer on top, at the start, in the middle or at the end
            const float cut = icon == Icon::SplitStart ? 3.5f : icon == Icon::SplitEnd ? 12.5f : 8.0f;
            for (float y : { 5.5f, 8.0f, 10.5f }) line (2, y, 14, y);
            if (icon != Icon::SplitStart) line (3.5f, 5.5f, 3.5f, 10.5f);
            if (icon != Icon::SplitEnd) line (12.5f, 5.5f, 12.5f, 10.5f);
            const juce::PathStrokeType thin (stroke * 0.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
            g.strokePath (p, thin);
            p.clear();
            line (cut, 3.2f, cut, 15);
            strokeIt();
            p.clear();
            p.addTriangle (P (cut - 2.6f, 0.6f), P (cut + 2.6f, 0.6f), P (cut, 3.6f));
            fillIt();
            return;
        }
        case Icon::Transpose:
            line (5, 13.5f, 5, 2.5f);
            arrowHead (5, 2.5f, 0, -1);
            line (11, 2.5f, 11, 13.5f);
            arrowHead (11, 13.5f, 0, 1);
            strokeIt();
            return;
        case Icon::Move: // the usual four-way move arrow, solid heads
        {
            line (8, 4, 8, 12);
            line (4, 8, 12, 8);
            strokeIt();
            p.clear();
            p.addTriangle (P (8, 0.8f), P (5, 4.4f), P (11, 4.4f));
            p.addTriangle (P (8, 15.2f), P (5, 11.6f), P (11, 11.6f));
            p.addTriangle (P (0.8f, 8), P (4.4f, 5), P (4.4f, 11));
            p.addTriangle (P (15.2f, 8), P (11.6f, 5), P (11.6f, 11));
            fillIt();
            return;
        }
        case Icon::Tuplet: // the bracket alone (IconButton writes its ratio inside)
            line (1.5f, 10, 1.5f, 6);
            p.lineTo (P (5, 6));
            line (11, 6, 14.5f, 6);
            p.lineTo (P (14.5f, 10));
            strokeIt();
            return;

        case Icon::LineTool:
            line (2.5f, 13, 13.5f, 3);
            strokeIt();
            p.clear();
            p.addEllipse (P (1, 11.5f).x, P (1, 11.5f).y, 3 * s, 3 * s);
            p.addEllipse (P (12, 1.5f).x, P (12, 1.5f).y, 3 * s, 3 * s);
            fillIt();
            return;
        case Icon::ZoomIn:
        case Icon::ZoomOut: // a magnifier with + or -
            p.addEllipse (ox + 1.5f * s, oy + 1.5f * s, 9.5f * s, 9.5f * s);
            line (10, 10, 14.5f, 14.5f);
            line (3.9f, 6.25f, 8.6f, 6.25f);
            if (icon == Icon::ZoomIn) line (6.25f, 3.9f, 6.25f, 8.6f);
            strokeIt();
            return;
        case Icon::OctaveStep:
        {
            const auto col = juce::Rectangle<float> (ox + 3.0f * s, oy + 1.0f * s, 10.0f * s, 14.0f * s);
            g.setFont (HouseLook::uiFont (14.0f * s * 1.25f));
            g.drawText ("8", col, juce::Justification::centred, false);
            return;
        }
        case Icon::WholeStep:
        case Icon::HalfStep:
        {
            // digits fill the height of the 16 grid: a 1, or 1 over 2 with a bar
            const float top = oy + 1.0f * s, h = 14.0f * s;
            const auto col = juce::Rectangle<float> (ox + 3.0f * s, top, 10.0f * s, h);
            if (icon == Icon::WholeStep)
            {
                g.setFont (HouseLook::uiFont (h * 1.25f));
                g.drawText ("1", col, juce::Justification::centred, false);
                return;
            }
            const float half = h * 0.5f;
            g.setFont (HouseLook::uiFont (half * 1.2f));
            g.drawText ("1", col.withHeight (half - 0.5f * s), juce::Justification::centred, false);
            g.drawText ("2", col.withTrimmedTop (half + 0.5f * s), juce::Justification::centred, false);
            g.fillRect (juce::Rectangle<float> (ox + 4.5f * s, top + half - 0.5f, 7.0f * s, std::max (1.0f, 0.9f * s)));
            return;
        }
        case Icon::StaffMeasure:
            for (int k = 0; k < 5; ++k) line (1.5f, 3.5f + 2.25f * (float) k, 14.5f, 3.5f + 2.25f * (float) k);
            line (1.5f, 3.5f, 1.5f, 12.5f);
            line (14.5f, 3.5f, 14.5f, 12.5f);
            g.strokePath (p, juce::PathStrokeType (std::max (1.0f, stroke * 0.7f)));
            return;
        case Icon::Enharmonic: case Icon::GridValue: case Icon::Lengthen: case Icon::Shorten: case Icon::MoveEarlier: case Icon::MoveLater:
            return; // drawn by IconButton (they need the music font)
        case Icon::CurveTool:
            p.startNewSubPath (P (2.5f, 13));
            p.quadraticTo (P (12, 13), P (13.5f, 3));
            strokeIt();
            p.clear();
            p.addEllipse (P (1, 11.5f).x, P (1, 11.5f).y, 3 * s, 3 * s);
            p.addEllipse (P (12, 1.5f).x, P (12, 1.5f).y, 3 * s, 3 * s);
            fillIt();
            return;

        // ---- badges ----
        case Icon::NoteBadge:
            head (6, 12);
            fillIt();
            p.clear();
            line (8.6f, 11.5f, 8.6f, 2);
            g.strokePath (p, juce::PathStrokeType (std::max (1.2f, stroke)));
            return;
        case Icon::UpDown:
            line (8, 2.5f, 8, 13.5f);
            arrowHead (8, 2.5f, 0, -1);
            arrowHead (8, 13.5f, 0, 1);
            strokeIt();
            return;
        case Icon::Velocity:
            line (3, 15, 3, 7);
            line (8, 15, 8, 2.5f);
            line (13, 15, 13, 10);
            strokeIt();
            p.clear();
            for (auto [vx, vy] : { std::pair<float, float> { 3, 7 }, { 8, 2.5f }, { 13, 10 } })
                p.addEllipse (P (vx - 2, vy - 2).x, P (vx - 2, vy - 2).y, 4 * s, 4 * s);
            fillIt();
            return;
        case Icon::ArrowUp:    line (8, 14, 8, 2.5f); arrowHead (8, 2.5f, 0, -1); strokeIt(); return;
        case Icon::ArrowDown:  line (8, 2, 8, 13.5f); arrowHead (8, 13.5f, 0, 1); strokeIt(); return;
        case Icon::ArrowLeft:  line (14, 8, 2.5f, 8); arrowHead (2.5f, 8, -1, 0); strokeIt(); return;
        case Icon::ArrowRight: line (2, 8, 13.5f, 8); arrowHead (13.5f, 8, 1, 0); strokeIt(); return;
        case Icon::Lock:
            rrect (3, 7.5f, 10, 7, 1.2f);
            fillIt();
            p.clear();
            p.startNewSubPath (P (5.2f, 7.5f));
            p.lineTo (P (5.2f, 5));
            p.quadraticTo (P (5.2f, 2), P (8, 2));
            p.quadraticTo (P (10.8f, 2), P (10.8f, 5));
            p.lineTo (P (10.8f, 7.5f));
            strokeIt();
            return;
        case Icon::Unlock:
            // the body a little left of centre, so body and open shackle together sit centred
            rrect (1.6f, 7.5f, 10, 7, 1.2f);
            fillIt();
            p.clear();
            p.startNewSubPath (P (9.4f, 7.5f));
            p.lineTo (P (9.4f, 4.6f));
            p.quadraticTo (P (9.4f, 1.6f), P (11.9f, 1.6f));
            p.quadraticTo (P (14.4f, 1.6f), P (14.4f, 4.4f));
            strokeIt();
            return;
        case Icon::Swap:
            line (2, 5, 13.5f, 5);
            arrowHead (13.5f, 5, 1, 0);
            line (14, 11, 2.5f, 11);
            arrowHead (2.5f, 11, -1, 0);
            strokeIt();
            return;
        case Icon::Auto:
            line (3, 14, 8, 2);
            p.lineTo (P (13, 14));
            line (5, 9.5f, 11, 9.5f);
            strokeIt();
            return;
        case Icon::Cross: line (3, 3, 13, 13); line (13, 3, 3, 13); strokeIt(); return;
        case Icon::PlayOnce: line (2, 8, 11, 8); arrowHead (11, 8, 1, 0); line (13.5f, 3.5f, 13.5f, 12.5f); strokeIt(); return;
        case Icon::PlayNext: // an arrow into the next clip (a small filled slot)
            line (1.5f, 8, 8, 8);
            arrowHead (8, 8, 1, 0);
            strokeIt();
            p.clear();
            rrect (10, 3.5f, 5, 9, 1.2f);
            fillIt();
            return;
        case Icon::PlayCustom:
            p.addCentredArc (P (8, 8).x, P (8, 8).y, P (13.8f, 8).x - P (8, 8).x, P (8, 13.8f).y - P (8, 8).y, 0.0f,
                             juce::MathConstants<float>::pi * 0.42f, juce::MathConstants<float>::pi * 1.95f, true);
            strokeIt();
            p.clear();
            p.startNewSubPath (P (6.6f, -0.6f)); // its head
            p.lineTo (P (12.2f, 2.4f));
            p.lineTo (P (6.6f, 5.4f));
            p.closeSubPath();
            p.addEllipse (juce::Rectangle<float> (P (5.8f, 5.8f), P (10.2f, 10.2f)).translated (0, 0));
            fillIt();
            return;
        case Icon::Link:
            rrect (1.5f, 5.5f, 8, 5, 2.5f);
            rrect (6.5f, 5.5f, 8, 5, 2.5f);
            strokeIt();
            return;
        case Icon::Measure: line (4, 1.5f, 4, 14.5f); line (12, 1.5f, 12, 14.5f); line (4, 8, 12, 8); strokeIt(); return;
    }
}

IconButton::IconButton (Icon i, const juce::String& text) : juce::Button (text), icon (i)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void IconButton::setGlyph (const juce::String& g, float size, float yOffset)
{
    glyph = g;
    glyphSize = size;
    glyphY = yOffset;
    repaint();
}

int IconButton::idealWidth() const
{
    int w = 14;
    if (icon == Icon::Enharmonic) w += 42;
    else if (icon == Icon::MoveLayers) w += 36;
    else if (icon == Icon::Lengthen || icon == Icon::Shorten || icon == Icon::MoveEarlier || icon == Icon::MoveLater) w += 40;
    else if (icon == Icon::GridValue) w += gridValue == 10 ? 76 : gridValue == 0 || gridValue >= 11 ? 50 : 34;
    else if (staffLine >= 0 || icon == Icon::Tuplet) w += 28;
    else if (icon != Icon::None || glyph.isNotEmpty()) w += 16;
    if (badge != Icon::None) w += 6;
    if (getButtonText().isNotEmpty() && icon != Icon::Tuplet)
        w += juce::roundToInt (juce::GlyphArrangement::getStringWidth (HouseLook::uiFont (12.5f), getButtonText())) + (w > 14 ? 6 : 0);
    if (! swatch.isTransparent()) w += 14;
    return std::max (w, 34);
}

// A glyph string as a path, its ink box centred in `box` and shrunk to fit it.
static void fillGlyphs (juce::Graphics& g, const juce::String& glyphs, float size, juce::Rectangle<float> box)
{
    juce::Font musicFont (juce::FontOptions (MusicFont::typeface()).withPointHeight (size > 0 ? size : 20.0f));
    juce::GlyphArrangement ga;
    ga.addLineOfText (musicFont, glyphs, 0.0f, 0.0f);
    juce::Path path;
    ga.createPath (path);
    const auto ink = path.getBounds();
    if (ink.isEmpty()) return;
    const float k = std::min (1.0f, std::min (box.getHeight() / ink.getHeight(), (box.getWidth() + 4.0f) / ink.getWidth()));
    path.applyTransform (juce::AffineTransform::translation (-ink.getCentreX(), -ink.getCentreY())
                             .scaled (k)
                             .translated (box.getCentreX(), box.getCentreY()));
    g.fillPath (path);
}

// Five staff lines with the glyph sitting on one of them, as clefs and time signatures do.
// "A\nB" puts A on the second line from the top and B on the second from the bottom (a time signature).
static void drawOnStaff (juce::Graphics& g, juce::Colour lineColour, const juce::String& glyphs, int staffLine, juce::Rectangle<float> box)
{
    const float space = std::floor (box.getHeight() / 5.0f);
    const float bottom = std::round (box.getCentreY() + space * 2.0f);
    g.setColour (lineColour.withMultipliedAlpha (0.45f));
    for (int k = 0; k < 5; ++k) g.fillRect (box.getX(), bottom - k * space - 0.5f, box.getWidth(), 1.0f);
    g.setColour (lineColour);
    const auto font = MusicFont::forStaffSpace (space);
    auto drawAt = [&] (const juce::String& t, float baseline) {
        const float w = juce::GlyphArrangement::getStringWidth (font, t);
        juce::GlyphArrangement ga;
        ga.addLineOfText (font, t, box.getCentreX() - w * 0.5f, baseline);
        ga.draw (g);
    };
    const auto parts = juce::StringArray::fromLines (glyphs);
    if (parts.size() > 1)
    {
        drawAt (parts[0], bottom - 3 * space);
        drawAt (parts[1], bottom - 1 * space);
    }
    else
        drawAt (glyphs, bottom - (float) staffLine * space);
}

float gridPictureWidth (int grid, float height)
{
    return grid < 0 ? height : height * 1.6f;
}

void drawGridPicture (juce::Graphics& g, juce::Rectangle<float> box, int grid, juce::Colour ink, bool withGrid)
{
    const float gs = std::min (box.getHeight(), 16.0f);
    const auto sq = juce::Rectangle<float> (box.getX(), box.getCentreY() - gs * 0.5f, gs, gs);
    if (withGrid)
    {
        // the grid: two lines each way, no border (a big #)
        g.setColour (ink.withMultipliedAlpha (grid < 0 ? 0.55f : 0.8f));
        for (int k = 1; k <= 2; ++k)
        {
            const float f = (float) k / 3.0f;
            g.fillRect (juce::Rectangle<float> (sq.getX() + f * gs - 0.6f, sq.getY(), 1.2f, gs));
            g.fillRect (juce::Rectangle<float> (sq.getX(), sq.getY() + f * gs - 0.6f, gs, 1.2f));
        }
    }
    g.setColour (ink);
    if (grid < 0) // "x": one grid step, whatever it is set to
    {
        g.setFont (HouseLook::uiFont (gs * 0.95f).boldened());
        g.drawText ("x", sq.translated (0, -1.0f), juce::Justification::centred, false);
        return;
    }
    const auto rest = withGrid ? box.withTrimmedLeft (gs + 3.0f) : box;
    auto word = [&] (const char* w) {
        g.setFont (HouseLook::uiFont (12.5f, true));
        g.drawText (w, rest, juce::Justification::centred, false);
    };
    if (grid == 0) { word ("free"); return; }
    if (grid == 10) { word ("measure"); return; }
    if (grid >= 11) { word ("clip length"); return; }
    // 1..9 = 128th ... double whole
    static const juce::juce_wchar notes[] = { 0, 0xE1DF, 0xE1DD, 0xE1DB, 0xE1D9, 0xE1D7, 0xE1D5, 0xE1D3, 0xE1D2, 0xE1D0 };
    fillGlyphs (g, juce::String::charToString (notes[grid]), 22.0f, rest.withSizeKeepingCentre (rest.getWidth(), box.getHeight()));
}

void GridMenuItem::paint (juce::Graphics& g)
{
    auto& lf = getLookAndFeel();
    if (isItemHighlighted())
    {
        g.setColour (lf.findColour (juce::PopupMenu::highlightedBackgroundColourId));
        g.fillRect (getLocalBounds());
    }
    const auto ink = lf.findColour (isItemHighlighted() ? juce::PopupMenu::highlightedTextColourId : juce::PopupMenu::textColourId);
    g.setColour (ink);
    if (current) g.fillEllipse (6.0f, (float) getHeight() * 0.5f - 2.5f, 5.0f, 5.0f);
    drawGridPicture (g, juce::Rectangle<float> (18.0f, 4.0f, (float) getWidth() - 24.0f, (float) getHeight() - 8.0f), grid, ink, false);
}

void IconButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    auto* look = dynamic_cast<HouseLook*> (&getLookAndFeel());
    if (look == nullptr) return;
    const bool on = getToggleState();
    look->drawFace (g, getLocalBounds().toFloat(), on, highlighted, down, isEnabled(), isConnectedOnLeft(), isConnectedOnRight());
    const bool toggle = toggleLook || getClickingTogglesState() || getRadioGroupId() != 0;
    const auto ink = look->faceInk (on, toggle, isEnabled());
    g.setColour (ink);

    auto r = getLocalBounds().toFloat().withTrimmedBottom (1.0f).translated (0, down ? 0.5f : 0.0f);
    const auto text = icon == Icon::Tuplet ? juce::String() : getButtonText();
    const auto font = HouseLook::uiFont (12.5f);
    const float textW = text.isEmpty() ? 0.0f : juce::GlyphArrangement::getStringWidth (font, text);
    const bool hasPicture = icon != Icon::None || glyph.isNotEmpty();
    const float picW = icon == Icon::Enharmonic ? 42.0f
                     : icon == Icon::MoveLayers ? 36.0f
                     : icon == Icon::Lengthen || icon == Icon::Shorten || icon == Icon::MoveEarlier || icon == Icon::MoveLater ? 40.0f
                     : icon == Icon::GridValue ? (gridValue == 10 ? 76.0f : gridValue == 0 || gridValue >= 11 ? 50.0f : 34.0f)
                     : staffLine >= 0 ? std::min (28.0f, (float) getWidth() - 10.0f)
                     : icon == Icon::Tuplet ? 28.0f : 16.0f;
    const float swatchW = swatch.isTransparent() ? 0.0f : 14.0f;
    const float total = (hasPicture ? picW : 0.0f) + (hasPicture && textW > 0 ? 6.0f : 0.0f) + textW + swatchW;
    float x = r.getCentreX() - total * 0.5f;

    if (hasPicture)
    {
        // with a badge the picture moves up and left a little to leave the corner free
        const bool badged = badge != Icon::None;
        auto pic = juce::Rectangle<float> (x, r.getY() + 5.0f, picW, r.getHeight() - 10.0f);
        if (badged) pic = pic.translated (-3.0f, -2.0f).reduced (0.0f, 1.0f);
        if (staffLine >= 0)
        {
            // a clef reaches well above and below its staff: keep the whole glyph inside the button
            const bool single = ! glyph.containsChar ('\n');
            const float staffH = single ? std::min (28.0f, (r.getHeight() - 4.0f) * 0.6f) : std::min (r.getHeight() - 6.0f, 28.0f);
            drawOnStaff (g, ink, glyph, staffLine, pic.withSizeKeepingCentre (picW, staffH));
        }
        else if (glyph.isNotEmpty())
            fillGlyphs (g, glyph, glyphSize, pic);
        else
        {
            if (icon == Icon::Enharmonic) // sharp <-> flat: switch back and forth
            {
                // the same size as the single accidental buttons, the arrow level with their middles
                const auto b = pic.withSizeKeepingCentre (picW, std::min (pic.getHeight(), 24.0f));
                fillGlyphs (g, juce::String::charToString (Glyph::sharp), 22.0f, b.withWidth (12.0f));
                fillGlyphs (g, juce::String::charToString (Glyph::flat), 22.0f, b.withTrimmedLeft (b.getWidth() - 12.0f).translated (0, -2.0f));
                const float y = b.getCentreY(), x1 = b.getX() + 15.0f, x2 = b.getRight() - 15.0f;
                juce::Path a;
                a.startNewSubPath (x1, y);
                a.lineTo (x2, y);
                a.startNewSubPath (x1 + 3.0f, y - 3.0f); a.lineTo (x1, y); a.lineTo (x1 + 3.0f, y + 3.0f);
                a.startNewSubPath (x2 - 3.0f, y - 3.0f); a.lineTo (x2, y); a.lineTo (x2 - 3.0f, y + 3.0f);
                g.strokePath (a, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            else if (icon == Icon::MoveLayers) // "1 -> 2", as big as a note glyph
            {
                const auto b = pic.withSizeKeepingCentre (picW, std::min (pic.getHeight(), 22.0f));
                g.setFont (HouseLook::uiFont (16.0f));
                g.drawText ("1", b.withWidth (11.0f), juce::Justification::centred, false);
                g.drawText ("2", b.withTrimmedLeft (b.getWidth() - 11.0f), juce::Justification::centred, false);
                const float y = b.getCentreY() + 0.5f, x1 = b.getX() + 13.0f, x2 = b.getRight() - 13.0f;
                juce::Path a;
                a.startNewSubPath (x1, y);
                a.lineTo (x2, y);
                a.startNewSubPath (x2 - 3.5f, y - 3.5f); a.lineTo (x2, y); a.lineTo (x2 - 3.5f, y + 3.5f);
                g.strokePath (a, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            else if (icon == Icon::GridValue)
                drawGridPicture (g, pic.withSizeKeepingCentre (picW, std::min (pic.getHeight(), 22.0f)), gridValue, ink);
            else if (icon == Icon::Lengthen || icon == Icon::Shorten || icon == Icon::MoveEarlier || icon == Icon::MoveLater)
            {
                // note + grid x, note - grid x, note <- grid x, note -> grid x
                const auto b = pic.withSizeKeepingCentre (picW, std::min (pic.getHeight(), 22.0f));
                fillGlyphs (g, juce::String::charToString ((juce::juce_wchar) 0xE1D5), 22.0f, b.withWidth (9.0f));
                const float cy = b.getCentreY(), cx = b.getX() + 15.0f;
                if (icon == Icon::Lengthen || icon == Icon::Shorten)
                {
                    g.fillRect (juce::Rectangle<float> (cx - 3.5f, cy - 0.65f, 7.0f, 1.3f));
                    if (icon == Icon::Lengthen) g.fillRect (juce::Rectangle<float> (cx - 0.65f, cy - 3.5f, 1.3f, 7.0f));
                }
                else
                {
                    const float d = icon == Icon::MoveLater ? 1.0f : -1.0f;
                    juce::Path a;
                    a.startNewSubPath (cx - 4.0f * d, cy);
                    a.lineTo (cx + 4.0f * d, cy);
                    a.startNewSubPath (cx + 1.5f * d, cy - 2.8f);
                    a.lineTo (cx + 4.0f * d, cy);
                    a.lineTo (cx + 1.5f * d, cy + 2.8f);
                    g.strokePath (a, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }
                const float gs = std::min (b.getHeight() - 4.0f, 16.0f);
                drawGridPicture (g, juce::Rectangle<float> (b.getRight() - gs, cy - gs * 0.5f, gs, gs), -1, ink);
            }
            else if (icon == Icon::Tuplet) // a tuplet bracket with the ratio in its gap
            {
                const auto f = HouseLook::uiFont (11.0f);
                const float tw = juce::GlyphArrangement::getStringWidth (f, getButtonText()) + 6.0f;
                const auto b = pic.withSizeKeepingCentre (picW, 10.0f);
                juce::Path br;
                br.startNewSubPath (b.getX(), b.getBottom());
                br.lineTo (b.getX(), b.getCentreY());
                br.lineTo (b.getCentreX() - tw * 0.5f, b.getCentreY());
                br.startNewSubPath (b.getCentreX() + tw * 0.5f, b.getCentreY());
                br.lineTo (b.getRight(), b.getCentreY());
                br.lineTo (b.getRight(), b.getBottom());
                g.strokePath (br, juce::PathStrokeType (1.4f));
                g.setFont (f);
                g.drawText (getButtonText(), b.withSizeKeepingCentre (tw, 14.0f), juce::Justification::centred, false);
            }
            else
                drawIcon (g, icon, pic.withSizeKeepingCentre (picW, 16.0f));
        }
        if (badged)
            drawIcon (g, badge, { pic.getRight() - 1.0f, r.getBottom() - 15.0f, 11.0f, 11.0f }, 1.5f);
        x += picW + (textW > 0 ? 6.0f : 0.0f);
    }
    if (textW > 0)
    {
        g.setFont (font);
        g.drawText (text, juce::Rectangle<float> (x, r.getY(), textW + 2.0f, r.getHeight()), juce::Justification::centredLeft, false);
        x += textW;
    }
    if (swatchW > 0)
    {
        g.setColour (swatch);
        g.fillEllipse (x + 5.0f, r.getCentreY() - 4.5f, 9.0f, 9.0f);
        g.setColour (juce::Colours::black.withAlpha (0.3f));
        g.drawEllipse (x + 5.0f, r.getCentreY() - 4.5f, 9.0f, 9.0f, 1.0f);
    }
}


// ---------------------------------------------------------------- numbered colour strip

int ColourStrip::numberAt (float x) const
{
    const float cell = swatch + gap;
    const float k = offset + (x - getWidth() * 0.5f) / cell;
    return NumberedColours::wrap ((int) std::floor (k + 0.5f) + 1);
}

void ColourStrip::paint (juce::Graphics& g)
{
    const float cell = swatch + gap, cx = getWidth() * 0.5f, y = (getHeight() - swatch) * 0.5f;
    const float round = swatch * 0.25f, in = swatch * 0.21f;
    const auto ink = findColour (juce::Label::textColourId);
    const int first = (int) std::floor (offset - cx / cell) - 1, last = (int) std::ceil (offset + cx / cell) + 1;
    for (int k = first; k <= last; ++k)
    {
        const int n = NumberedColours::wrap (k + 1);
        const auto c = NumberedColours::colour (n);
        const float x = cx + ((float) k - offset) * cell - swatch * 0.5f;
        const juce::Rectangle<float> r (x, y, swatch, swatch);
        const bool taken = takenBy && takenBy (n).isNotEmpty() && n != current;
        g.setColour (taken ? c.withMultipliedAlpha (0.3f) : c);
        g.fillRoundedRectangle (r, round);
        if (n == current) { g.setColour (ink); g.drawRoundedRectangle (r.reduced (1.5f), round - 1.0f, 3.0f); }
        else { g.setColour (ink.withAlpha (0.25f)); g.drawRoundedRectangle (r.reduced (0.5f), round, 1.0f); }
        g.setColour (taken ? ink.withAlpha (0.55f) : NumberedColours::textOn (c));
        g.setFont (HouseLook::uiFont (swatch * 0.375f).boldened());
        g.drawText (juce::String (n), r, juce::Justification::centred);
        if (taken)
        {
            g.setColour (ink.withAlpha (0.7f));
            g.drawLine (r.getX() + in, r.getY() + in, r.getRight() - in, r.getBottom() - in, 1.5f);
            g.drawLine (r.getRight() - in, r.getY() + in, r.getX() + in, r.getBottom() - in, 1.5f);
        }
    }
}

void ColourStrip::mouseDown (const juce::MouseEvent&) { dragFrom = offset; dragged = false; }

void ColourStrip::mouseDrag (const juce::MouseEvent& e)
{
    if (std::abs (e.getDistanceFromDragStartX()) > 4) dragged = true;
    offset = dragFrom - (float) e.getDistanceFromDragStartX() / (swatch + gap);
    repaint();
}

void ColourStrip::mouseUp (const juce::MouseEvent& e)
{
    if (dragged) { offset = std::round (offset); repaint(); return; }
    const int n = numberAt (e.position.x);
    if (takenBy && takenBy (n).isNotEmpty() && n != current) return; // another track has it
    current = n;
    repaint();
    if (onPick) onPick (n);
}

void ColourStrip::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    // in the settings: up and down scrolls the panel
    if (std::abs (w.deltaY) > std::abs (w.deltaX))
        if (auto* v = findParentComponentOfClass<juce::Viewport>(); v != nullptr && v->canScrollVertically())
        {
            Component::mouseWheelMove (e, w);
            return;
        }
    offset -= (std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY) * 4.0f;
    repaint();
}

ColourPanel::ColourPanel()
{
    addAndMakeVisible (track);
    addAndMakeVisible (selection);
    addAndMakeVisible (sameAsTrack);
}

void ColourPanel::paint (juce::Graphics& g)
{
    g.setColour (findColour (juce::Label::textColourId).withAlpha (0.7f));
    g.setFont (HouseLook::uiFont (11.0f).boldened());
    g.drawText ("THIS TRACK'S COLOUR", 12, 6, getWidth() - 24, 18, juce::Justification::centredLeft);
    g.drawText ("SELECTION COLOUR", 12, 6 + 80, getWidth() - 24, 18, juce::Justification::centredLeft);
}

void ColourPanel::resized()
{
    track.setBounds (12, 26, getWidth() - 24, 54);
    sameAsTrack.setBounds (getWidth() - 12 - 230, 84, 230, 22);
    selection.setBounds (12, 106, getWidth() - 24, 54);
}

void drawPlayDirection (juce::Graphics& g, juce::Rectangle<float> r, staffpaper::PlayDirection d)
{
    using staffpaper::PlayDirection;
    const float w = 6.0f, h = 7.0f, cx = r.getCentreX(), cy = r.getCentreY();
    juce::Path t;
    auto arrow = [&] (float x, bool right) {
        if (right) t.addTriangle (x, cy - h * 0.5f, x, cy + h * 0.5f, x + w, cy);
        else t.addTriangle (x + w, cy - h * 0.5f, x + w, cy + h * 0.5f, x, cy);
    };
    if (d == PlayDirection::PingPong) { arrow (cx - w - 0.75f, false); arrow (cx + 0.75f, true); }
    else arrow (cx - w * 0.5f, d == PlayDirection::Forward);
    g.fillPath (t);
}
