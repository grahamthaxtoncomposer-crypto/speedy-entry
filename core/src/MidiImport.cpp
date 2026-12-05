#include "staffpaper/MidiImport.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <set>

namespace staffpaper
{
namespace
{
struct Group // notes that start together and end (about) together
{
    Tick s = 0, e = 0;
    std::vector<int> midi;
    int velocity = 0;
};

struct Piece
{
    Tick ticks = 0;
    int value = 5, dots = 0;
    bool triplet = false, tripletStart = false;
};

int valueForTicks (Tick base)
{
    for (int v = 1; v <= 8; ++v)
        if (baseTicksForValue (v) == base) return v;
    return 4;
}

Tick beatOf (const TimeSig& ts)
{
    const Tick unit = 4 * PPQ / ts.den;
    return ts.isCompound() ? unit * 3 : unit;
}

// Split [rel, rel+len) of a measure into written values that show the beats.
std::vector<Piece> splitDuration (Tick rel, Tick len, Tick beat)
{
    std::vector<Piece> cands;
    for (int v = 8; v >= 1; --v)
        for (int d = 1; d >= 0; --d)
        {
            if (v == 1 && d == 1) continue;
            const Tick b = baseTicksForValue (v);
            cands.push_back ({ d ? b + b / 2 : b, v, d });
        }
    std::stable_sort (cands.begin(), cands.end(), [] (const Piece& a, const Piece& b) { return a.ticks > b.ticks; });

    auto fits = [beat] (Tick at, const Piece& p) {
        if (p.ticks > beat) return at % beat == 0 && p.ticks % beat == 0;
        const Tick inBeat = at % beat;
        if (inBeat + p.ticks > beat) return false;
        const Tick unit = p.dots ? p.ticks / 3 : p.ticks;
        return unit > 0 && at % unit == 0;
    };

    std::vector<Piece> out;
    const Tick smallest = baseTicksForValue (1);
    while (len > 0)
    {
        const Piece* pick = nullptr;
        for (const auto& c : cands)
            if (c.ticks <= len && fits (rel, c)) { pick = &c; break; }
        if (! pick)
            for (const auto& c : cands)
                if (c.ticks <= len && c.dots == 0 && rel % c.ticks == 0) { pick = &c; break; }
        Piece p = pick ? *pick : Piece { smallest, 1, 0 };
        if (p.ticks > len) p.ticks = len; // only when the grid is finer than a 64th
        out.push_back (p);
        rel += p.ticks;
        len -= p.ticks;
    }
    return out;
}
} // namespace

std::vector<std::pair<int, int>> beatValues (Tick rel, Tick len, const TimeSig& meter)
{
    std::vector<std::pair<int, int>> out;
    if (len <= 0) return out;
    for (const auto& p : splitDuration (rel, len, beatOf (meter))) out.push_back ({ p.value, p.dots });
    return out;
}

Score scoreFromMidiNotes (std::vector<ImportNote> notes, const ImportOptions& opt)
{
    const Tick grid = std::max<Tick> (opt.grid, baseTicksForValue (1));

    // beats, measure by measure, far enough to hold every note
    std::vector<ImportMeter> meters = opt.meters;
    std::sort (meters.begin(), meters.end(), [] (const ImportMeter& a, const ImportMeter& b) { return a.at < b.at; });
    auto meterAt = [&] (Tick t) {
        TimeSig ts;
        for (const auto& m : meters)
            if (m.at <= t && m.sig.num > 0 && m.sig.den > 0) ts = m.sig;
        return ts;
    };
    struct Beat { Tick start, len; bool canTriplet; };
    std::vector<Beat> beats;
    {
        Tick rawEnd = 0;
        for (const auto& n : notes) rawEnd = std::max (rawEnd, n.start + std::max<Tick> (0, n.length));
        for (Tick bar = 0; bar <= rawEnd + grid;)
        {
            const TimeSig ts = meterAt (bar);
            const Tick len = std::max<Tick> (grid, ts.measureLength());
            const Tick beat = beatOf (ts);
            for (Tick b = bar; b < bar + len; b += beat)
                beats.push_back ({ b, std::min (beat, bar + len - b), ! ts.isCompound() && beat % 3 == 0 && beat / 3 >= baseTicksForValue (1) && b + beat <= bar + len });
            bar += len;
        }
    }
    auto beatIndex = [&] (Tick t) {
        const auto it = std::upper_bound (beats.begin(), beats.end(), t, [] (Tick v, const Beat& b) { return v < b.start; });
        return it == beats.begin() ? -1 : (int) (it - beats.begin()) - 1;
    };

    // triplets (and swing): a beat is read in thirds when its notes sit clearly closer to thirds than to the grid
    std::set<Tick> tripletBeats;
    {
        std::vector<double> errStraight (beats.size(), 0.0), errTriplet (beats.size(), 0.0);
        std::vector<bool> offBeat (beats.size(), false);
        auto add = [&] (Tick t, double weight) {
            const int k = beatIndex (t);
            if (k < 0 || k >= (int) beats.size() || ! beats[(size_t) k].canTriplet) return;
            const auto& b = beats[(size_t) k];
            const double rel = (double) (t - b.start);
            const double third = (double) b.len / 3.0;
            const double g = (double) grid;
            errStraight[(size_t) k] += weight * std::abs (rel - std::round (rel / g) * g);
            const double tq = std::round (rel / third);
            errTriplet[(size_t) k] += weight * std::abs (rel - tq * third);
            if (weight >= 1.0 && tq >= 1.0 && tq <= 2.0) offBeat[(size_t) k] = true;
        };
        for (const auto& n : notes)
        {
            add (n.start, 1.0);
            add (n.start + std::max<Tick> (0, n.length), 0.4); // releases count for less
        }
        for (size_t k = 0; k < beats.size(); ++k)
            if (offBeat[k] && errTriplet[k] < errStraight[k] * 0.5) tripletBeats.insert (beats[k].start);
    }
    auto snap = [&] (Tick t) {
        t = std::max<Tick> (0, t);
        const int k = beatIndex (t);
        Tick base = 0, g = grid;
        if (k >= 0 && k < (int) beats.size())
        {
            base = beats[(size_t) k].start;
            if (tripletBeats.count (base)) g = beats[(size_t) k].len / 3;
        }
        return base + (t - base + g / 2) / g * g;
    };
    auto isTriplet = [&] (Tick beatStart) { return tripletBeats.count (beatStart) > 0; };

    // quantize, drop doubles
    std::vector<ImportNote> q;
    for (auto n : notes)
    {
        if (n.midi < 0 || n.midi > 127) continue;
        const Tick s = snap (n.start);
        Tick e = snap (n.start + std::max<Tick> (0, n.length));
        if (e <= s) e = s + grid;
        n.start = s;
        n.length = e - s;
        n.velocity = std::clamp (n.velocity, 1, 127);
        q.push_back (n);
    }
    std::sort (q.begin(), q.end(), [] (const ImportNote& a, const ImportNote& b) {
        return a.start != b.start ? a.start < b.start : a.midi != b.midi ? a.midi < b.midi : a.length > b.length;
    });
    q.erase (std::unique (q.begin(), q.end(), [] (const ImportNote& a, const ImportNote& b) { return a.start == b.start && a.midi == b.midi; }), q.end());

    // a note let go a little early counts as held until the next note after it
    // (played music is rarely held to the full written length): the gap may be
    // at most as long as the note itself
    {
        std::vector<Tick> onsets;
        for (const auto& n : q) onsets.push_back (n.start);
        // the last notes may ring to the end of their measure
        Tick lastEnd = 0;
        for (const auto& n : q) lastEnd = std::max (lastEnd, n.start + n.length);
        Tick bar = 0;
        while (bar < lastEnd)
        {
            TimeSig ts;
            Tick from = -1;
            for (const auto& m : opt.meters)
                if (m.at <= bar && m.at >= from && m.sig.num > 0 && m.sig.den > 0) { ts = m.sig; from = m.at; }
            bar += std::max<Tick> (grid, ts.measureLength());
        }
        onsets.push_back (bar);
        std::sort (onsets.begin(), onsets.end());
        for (auto& n : q)
        {
            const Tick e = n.start + n.length;
            const auto it = std::lower_bound (onsets.begin(), onsets.end(), e);
            if (it != onsets.end() && *it > e && *it - e <= n.length) n.length = *it - n.start;
        }
    }

    Tick endAll = 0;
    for (const auto& n : q) endAll = std::max (endAll, n.start + n.length);

    // measures and meters
    std::vector<Tick> starts;
    std::vector<TimeSig> sigs;
    for (Tick pos = 0; pos < endAll || starts.empty();)
    {
        starts.push_back (pos);
        sigs.push_back (meterAt (pos));
        pos += std::max<Tick> (grid, sigs.back().measureLength());
    }
    const int numMeasures = (int) starts.size();
    auto measureEnd = [&] (int m) { return starts[(size_t) m] + sigs[(size_t) m].measureLength(); };

    // [a, b) inside one measure as written values: triplet beats in thirds, the rest by splitDuration
    auto segment = [&] (Tick a, Tick b, Tick ms, Tick beat) {
        std::vector<Piece> out;
        auto partialTriplet = [&] (Tick bs, Tick from, Tick to) {
            return isTriplet (bs) && ! (from <= bs && to >= bs + beat);
        };
        while (a < b)
        {
            const Tick bs = ms + (a - ms) / beat * beat;
            if (partialTriplet (bs, a, b))
            {
                const Tick end = std::min (b, bs + beat), unit = beat / 3;
                while (a < end)
                {
                    const int u = (end - a >= 2 * unit) ? 2 : 1;
                    Piece p;
                    p.ticks = u * unit;
                    p.value = valueForTicks (u == 2 ? beat : beat / 2);
                    p.triplet = true;
                    p.tripletStart = a == bs;
                    out.push_back (p);
                    a += p.ticks;
                }
                continue;
            }
            // plain values up to the next beat that is only partly in thirds
            Tick end = b;
            for (Tick bb = bs + beat; bb < b; bb += beat)
                if (partialTriplet (bb, a, b)) { end = bb; break; }
            for (const auto& p : splitDuration (a - ms, end - a, beat)) out.push_back (p);
            a = end;
        }
        return out;
    };

    // one staff, or a grand staff split at middle C when the music needs both clefs
    int low = 0, high = 0;
    for (const auto& n : q)
    {
        if (n.midi < 55) ++low;
        if (n.midi > 67) ++high;
    }
    const int total = std::max (1, (int) q.size());
    const bool grand = low * 10 >= total && high * 10 >= total;

    Score score = Score::makeEmpty (numMeasures, grand);
    score.timeSig = sigs.front();
    score.keyFifths = opt.keyFifths;
    for (int m = 1; m < numMeasures; ++m)
        if (sigs[(size_t) m] != sigs[(size_t) m - 1]) score.measures[(size_t) m].timeSig = sigs[(size_t) m];
    if (! grand && ! q.empty())
    {
        std::vector<int> pitches;
        for (const auto& n : q) pitches.push_back (n.midi);
        std::nth_element (pitches.begin(), pitches.begin() + (long) pitches.size() / 2, pitches.end());
        if (pitches[pitches.size() / 2] < 57) score.staves[0].clef = Clef::Bass;
    }

    for (int st = 0; st < (int) score.staves.size(); ++st)
    {
        // chords: same start, ends close together
        std::vector<Group> groups;
        for (size_t i = 0; i < q.size();)
        {
            size_t j = i;
            std::vector<ImportNote> same;
            for (; j < q.size() && q[j].start == q[i].start; ++j)
            {
                const bool top = q[j].midi >= 60;
                if (! grand || (st == 0) == top) same.push_back (q[j]);
            }
            i = j;
            std::sort (same.begin(), same.end(), [] (const ImportNote& a, const ImportNote& b) { return a.length > b.length; });
            for (const auto& n : same)
            {
                Group* into = nullptr;
                for (auto& g : groups)
                    if (g.s == n.start)
                    {
                        const Tick gl = g.e - g.s;
                        if (std::abs ((long long) (gl - n.length)) <= std::max<Tick> (grid, gl / 4)) { into = &g; break; }
                    }
                if (! into)
                {
                    groups.push_back ({ n.start, n.start + n.length, {}, 0 });
                    into = &groups.back();
                }
                into->midi.push_back (n.midi);
                into->velocity = std::max (into->velocity, n.velocity);
            }
        }
        std::stable_sort (groups.begin(), groups.end(), [] (const Group& a, const Group& b) { return a.s < b.s; });

        // layers: a chord goes in the first layer that is free when it starts
        std::array<std::vector<Group>, kLayers> layers;
        for (auto& g : groups)
        {
            int put = -1;
            for (int l = 0; l < kLayers && put < 0; ++l)
                if (layers[(size_t) l].empty() || layers[(size_t) l].back().e <= g.s) put = l;
            if (put < 0)
            {
                // every layer busy: shorten the note that ends first in layer 1
                put = 0;
                auto& last = layers[0].back();
                if (last.s == g.s)
                {
                    last.midi.insert (last.midi.end(), g.midi.begin(), g.midi.end());
                    last.e = std::min (last.e, g.e);
                    continue;
                }
                last.e = g.s;
            }
            layers[(size_t) put].push_back (g);
        }

        // the highest voice is layer 1 (stems up), the next lower layer 2 (stems down), ...
        {
            std::array<double, kLayers> mean {};
            for (int l = 0; l < kLayers; ++l)
            {
                double sum = 0;
                int n = 0;
                for (const auto& g : layers[(size_t) l])
                    for (int mn : g.midi) { sum += mn; ++n; }
                mean[(size_t) l] = n ? sum / n : -1.0;
            }
            std::array<int, kLayers> order { 0, 1, 2, 3 };
            std::stable_sort (order.begin(), order.end(), [&] (int a, int b) { return mean[(size_t) a] > mean[(size_t) b]; });
            std::array<std::vector<Group>, kLayers> sorted;
            for (int l = 0; l < kLayers; ++l) sorted[(size_t) l] = std::move (layers[(size_t) order[(size_t) l]]);
            layers = std::move (sorted);
        }

        for (int l = 0; l < kLayers; ++l)
        {
            const auto& lg = layers[(size_t) l];
            if (lg.empty()) continue;
            Tick layerEnd = 0;
            for (const auto& g : lg) layerEnd = std::max (layerEnd, g.e);
            size_t gi = 0;
            for (int m = 0; m < numMeasures; ++m)
            {
                const Tick ms = starts[(size_t) m], me = measureEnd (m);
                const Tick beat = beatOf (sigs[(size_t) m]);
                while (gi < lg.size() && lg[gi].e <= ms) ++gi;
                bool any = false;
                for (size_t k = gi; k < lg.size() && lg[k].s < me; ++k) any = true;
                if (! any)
                {
                    // layer 1 keeps going with whole-measure rests while music follows
                    if (l == 0 && ms < layerEnd)
                    {
                        Entry r;
                        r.rest = true;
                        for (const auto& p : splitDuration (0, me - ms, beat)) { r.value = p.value; r.dots = p.dots; score.staves[(size_t) st].measures[(size_t) m].layers[0].push_back (r); }
                    }
                    continue;
                }
                auto& out = score.staves[(size_t) st].measures[(size_t) m].layers[(size_t) l];
                Tick pos = ms;
                auto shape = [] (Entry& e, const Piece& p) {
                    e.value = p.value;
                    e.dots = p.dots;
                    if (p.triplet)
                    {
                        e.tuplet = { 3, 2 };
                        e.tupletStart = p.tripletStart;
                    }
                };
                auto rest = [&] (Tick a, Tick b) {
                    for (const auto& p : segment (a, b, ms, beat))
                    {
                        Entry r;
                        r.rest = true;
                        shape (r, p);
                        out.push_back (r);
                    }
                };
                for (size_t k = gi; k < lg.size() && lg[k].s < me; ++k)
                {
                    const auto& g = lg[k];
                    const Tick a = std::max (g.s, ms), b = std::min (g.e, me);
                    if (a > pos) rest (pos, a);
                    const auto pieces = segment (a, b, ms, beat);
                    for (size_t p = 0; p < pieces.size(); ++p)
                    {
                        Entry e;
                        shape (e, pieces[p]);
                        if (opt.keepVelocities) e.velocity = g.velocity;
                        const bool tie = p + 1 < pieces.size() || b < g.e;
                        std::vector<int> seen;
                        for (int mn : g.midi)
                        {
                            if (std::find (seen.begin(), seen.end(), mn) != seen.end()) continue;
                            seen.push_back (mn);
                            Note n;
                            n.pitch = spellMidi (mn, opt.keyFifths);
                            n.tieToNext = tie;
                            if (e.findNote (n.pitch.dia) < 0) e.notes.push_back (n);
                        }
                        e.sortNotes();
                        out.push_back (e);
                    }
                    pos = std::max (pos, b);
                }
                // layer 1 fills its measures; the other layers only rest between their notes
                // (and finish a triplet they are in the middle of)
                if (pos < me && l == 0) rest (pos, me);
                else if (pos < me && (pos - ms) % beat != 0 && isTriplet (ms + (pos - ms) / beat * beat))
                    rest (pos, std::min (me, ms + ((pos - ms) / beat + 1) * beat));
            }
        }
    }
    return score;
}

} // namespace staffpaper
