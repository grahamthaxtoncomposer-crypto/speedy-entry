// The right-click menu of the custom loop mode, the same for a loop bracket and a clip: which way it goes, how
// many passes, and what happens after them (each time it is done, if wanted).
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "staffpaper/Score.h"

#include <functional>
#include <vector>

// the passes of a bracket or clip: 1 to 10, or Custom: a small window asks for any other number
using AskPasses = std::function<void (int now, std::function<void (int)> set)>;

// endless = what 0 passes is called (empty: not offered)
inline juce::PopupMenu passesMenu (int now, const juce::String& endless, std::function<void (int)> set, AskPasses ask)
{
    juce::PopupMenu m;
    if (endless.isNotEmpty())
    {
        m.addItem (endless, true, now == 0, [set] { set (0); });
        m.addSeparator();
    }
    for (int n = 1; n <= 10; ++n)
        m.addItem (juce::String (n) + (n == 1 ? " pass" : " passes"), true, now == n, [set, n] { set (n); });
    m.addSeparator();
    m.addItem (juce::String::fromUTF8 ("Custom\xe2\x80\xa6") + (now > 10 ? "  (" + juce::String (now) + ")" : ""), ask != nullptr, now > 10,
               [ask, now, set] { ask (now, set); });
    return m;
}

// what the custom loop button shows beside its picture: "(4)", or an infinity sign when it goes on and on
inline juce::String passesLabel (int passes)
{
    return passes > 0 ? "(" + juce::String (passes) + ")" : juce::String::fromUTF8 ("(\xe2\x88\x9e)");
}

struct CustomLoopMenu
{
    using Change = std::function<void (staffpaper::PlayDirection&, staffpaper::CustomLoop&)>;
    struct Target { juce::String name; uint32_t to = 0; bool separatorBefore = false; };

    staffpaper::PlayDirection direction = staffpaper::PlayDirection::Forward;
    staffpaper::CustomLoop loop;
    juce::String endless;          // what 0 passes is called
    uint32_t usual = 0;            // where it goes when nothing was picked
    std::vector<Target> targets;
    std::function<void (Change)> change; // applies a change to the bracket or clip
    AskPasses askPasses;

    void addTo (juce::PopupMenu& m) const
    {
        using staffpaper::PlayDirection;
        using staffpaper::CustomLoop;
        auto wayName = [] (PlayDirection d) {
            return juce::String (d == PlayDirection::Backwards ? "Backwards" : d == PlayDirection::PingPong ? "Ping-pong (forwards, then backwards)" : "Forwards");
        };
        const auto apply = change;
        m.addSectionHeader ("Custom loop");

        juce::PopupMenu ways;
        for (auto d : { PlayDirection::Forward, PlayDirection::Backwards, PlayDirection::PingPong })
            ways.addItem (wayName (d), true, direction == d, [apply, d] { apply ([d] (PlayDirection& way, CustomLoop&) { way = d; }); });
        m.addSubMenu ("Direction:  " + wayName (direction), ways);

        auto setPasses = [apply] (int n) { apply ([n] (PlayDirection&, CustomLoop& c) { c.passes = n; }); };
        m.addSubMenu ("Passes:  " + (loop.passes == 0 ? endless : juce::String (loop.passes)), passesMenu (loop.passes, endless, setPasses, askPasses));

        auto nameOf = [this] (uint32_t to) {
            for (const auto& t : targets) if (t.to == to) return t.name;
            return juce::String ("(deleted)");
        };
        // the places to go to; time = which entry is picked (-1: the only one)
        auto choices = [&] (int time) {
            juce::PopupMenu list;
            for (const auto& t : targets)
            {
                if (t.separatorBefore) list.addSeparator();
                const bool ticked = time < 0 ? (loop.goTo.empty() ? t.to == usual : loop.goTo.size() == 1 && loop.goTo[0] == t.to)
                                             : time < (int) loop.goTo.size() && loop.goTo[(size_t) time] == t.to;
                list.addItem (t.name, true, ticked, [apply, time, to = t.to, u = usual] {
                    apply ([time, to, u] (PlayDirection&, CustomLoop& c) {
                        if (time < 0) { c.goTo = { to }; return; }
                        if (c.goTo.empty() && time > 0) c.goTo.push_back (u);
                        if (time < (int) c.goTo.size()) c.goTo[(size_t) time] = to;
                        else c.goTo.push_back (to);
                    });
                });
            }
            return list;
        };
        auto ordinal = [] (int k) {
            const int t = k % 100;
            return juce::String (k) + ((t >= 11 && t <= 13) ? "th" : k % 10 == 1 ? "st" : k % 10 == 2 ? "nd" : k % 10 == 3 ? "rd" : "th");
        };
        auto then = choices (-1);
        const auto list = loop.goTo.empty() ? std::vector<uint32_t> { usual } : loop.goTo;
        juce::PopupMenu each;
        for (int t = 0; t < (int) list.size(); ++t)
        {
            auto sub = choices (t);
            if (list.size() > 1)
            {
                sub.addSeparator();
                sub.addItem ("Remove this one", [apply, t] {
                    apply ([t] (PlayDirection&, CustomLoop& c) { if (t < (int) c.goTo.size()) c.goTo.erase (c.goTo.begin() + t); });
                });
            }
            each.addSubMenu (ordinal (t + 1) + " time" + (t > 0 && t + 1 == (int) list.size() ? " and after" : "") + ":  " + nameOf (list[(size_t) t]), sub);
        }
        each.addSeparator();
        each.addSubMenu ("Add (" + ordinal ((int) list.size() + 1) + " time)", choices ((int) list.size()));
        then.addSeparator();
        then.addSubMenu ("Different each time", each, true, nullptr, list.size() > 1);
        m.addSubMenu ("After its passes:  " + (loop.passes == 0 ? juce::String ("-") : list.size() > 1 ? juce::String ("different each time") : nameOf (list[0])),
                      then, loop.passes != 0);
    }
};
