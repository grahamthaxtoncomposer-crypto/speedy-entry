// A thin row of small numbered buttons above the clips, one per track in this window's score order,
// each in its track's colour. A click goes to that track as if its staff had been clicked.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "HouseLook.h"
#include "NumberedColours.h"

#include <functional>
#include <vector>

class TrackStrip : public juce::Component, public juce::SettableTooltipClient
{
public:
    struct Item
    {
        uint64_t key = 0;
        juce::String number;  // its place in the score: 1 at the top
        juce::String name;    // for the hint
        juce::Colour colour;
        bool current = false; // the track being edited
    };

    std::function<void (uint64_t key)> onPick;
    juce::Colour bg, ink;

    void setItems (std::vector<Item> v)
    {
        bool same = v.size() == items.size();
        for (size_t i = 0; same && i < v.size(); ++i)
            same = v[i].key == items[i].key && v[i].number == items[i].number && v[i].colour == items[i].colour
                   && v[i].current == items[i].current && v[i].name == items[i].name;
        if (same) return;
        items = std::move (v);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (bg);
        for (size_t i = 0; i < items.size(); ++i)
        {
            const auto r = box ((int) i).toFloat();
            const auto& it = items[i];
            g.setColour (it.colour.withMultipliedAlpha (it.current ? 1.0f : 0.8f));
            g.fillRoundedRectangle (r, 4.0f);
            if (it.current)
            {
                g.setColour (ink);
                g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.5f);
            }
            g.setColour (NumberedColours::textOn (it.colour));
            g.setFont (HouseLook::uiFont (11.0f, true));
            g.drawText (it.number, r, juce::Justification::centred, false);
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        const int i = at (e.getPosition());
        if (i >= 0 && e.getDistanceFromDragStart() < 4 && onPick) onPick (items[(size_t) i].key);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int i = at (e.getPosition());
        setTooltip (i >= 0 ? items[(size_t) i].name : juce::String());
    }

private:
    std::vector<Item> items;
    static constexpr int kW = 24, kGap = 4, kPad = 10;
    juce::Rectangle<int> box (int i) const { return { kPad + i * (kW + kGap), 3, kW, getHeight() - 5 }; }
    int at (juce::Point<int> p) const
    {
        for (int i = 0; i < (int) items.size(); ++i)
            if (box (i).contains (p)) return i;
        return -1;
    }
};
