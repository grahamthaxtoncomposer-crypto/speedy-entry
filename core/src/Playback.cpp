#include "staffpaper/Playback.h"

#include <algorithm>
#include <set>
#include <cmath>
#include <map>

namespace staffpaper
{

std::vector<int> playbackOrder (const Score& s)
{
    std::vector<int> order;
    const int n = s.numMeasures();
    int i = 0, pass = 1, sectionStart = 0;
    bool pendingReset = false, jumpedHere = false;
    int guard = 0;
    while (i < n && guard++ < 100000)
    {
        const auto& m = s.measures[i];
        if (pendingReset && m.endingMask == 0)
        {
            pass = 1;
            pendingReset = false;
            sectionStart = i;
        }
        if (m.repeatStart && ! jumpedHere)
        {
            sectionStart = i;
            pass = 1;
        }
        jumpedHere = false;

        if (m.endingMask != 0 && ! (m.endingMask & (1u << std::min (pass - 1, 31))))
        {
            if (m.repeatEnd) pendingReset = true;
            ++i;
            continue;
        }
        order.push_back (i);
        if (m.repeatEnd)
        {
            if (pass < std::max (2, m.repeatTimes))
            {
                ++pass;
                i = sectionStart;
                jumpedHere = true;
                continue;
            }
            pendingReset = true;
        }
        ++i;
    }
    return order;
}

namespace
{
    struct Pending
    {
        Tick start, written;
        int note, channel, velocity;
        bool staccato, tenuto, slurred, slurLast;
        bool tieOpen;
    };
} // namespace

VelocityTable computeVelocities (const Score& s)
{
    const auto& pb = s.playback;
    VelocityTable table (s.staves.size());
    for (size_t st = 0; st < s.staves.size(); ++st)
    {
        const auto& staff = s.staves[st];
        // dynamic marks of this staff by written time (any layer)
        std::vector<std::pair<Tick, int>> marks;
        for (int m = 0; m < s.numMeasures(); ++m)
            for (int l = 0; l < kLayers; ++l)
            {
                Tick t = s.measureStart (m);
                for (const auto& e : staff.measures[(size_t) m].layers[(size_t) l])
                {
                    if (e.dynamic) marks.push_back ({ t, pb.dynamicVelocity[(size_t) *e.dynamic] });
                    t += e.duration();
                }
            }
        std::stable_sort (marks.begin(), marks.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });
        auto levelAt = [&] (Tick t) {
            int v = pb.velocity;
            for (const auto& [mt, mv] : marks)
            {
                if (mt > t) break;
                v = mv;
            }
            return v;
        };

        table[st].resize ((size_t) s.numMeasures());
        for (int l = 0; l < kLayers; ++l)
        {
            bool inSlur = false;
            for (int m = 0; m < s.numMeasures(); ++m)
            {
                const auto& es = staff.measures[(size_t) m].layers[(size_t) l];
                auto& out = table[st][(size_t) m][(size_t) l];
                out.assign (es.size(), 0);
                Tick t = s.measureStart (m);
                for (size_t i = 0; i < es.size(); ++i)
                {
                    const auto& e = es[i];
                    if (! e.rest)
                    {
                        const bool slurFirst = e.slurStart;
                        if (e.slurStart) inSlur = true;
                        const bool slurLast = inSlur && e.slurEnd;
                        if (e.slurEnd) inSlur = false;
                        int vel = levelAt (t);
                        if (e.accent) vel += pb.accentBoost;
                        if (slurFirst) vel += pb.slurStartVelocity;
                        if (slurLast) vel += pb.slurEndVelocity;
                        if (e.staccato) vel += pb.staccatoVelocity;
                        if (e.velocity > 0) vel = e.velocity;
                        out[i] = std::clamp (vel, 1, 127);
                    }
                    t += e.duration();
                }
            }
        }
    }
    return table;
}

bool measureRange (const Score& s, int from, int to, Tick& start, Tick& end, Tick fromTick, Tick toTick)
{
    if (s.numMeasures() == 0) return false;
    from = std::clamp (from, 0, s.numMeasures() - 1);
    to = std::clamp (to, from, s.numMeasures() - 1);
    Tick at = 0;
    bool in = false;
    for (int mi : playbackOrder (s))
    {
        const Tick cap = s.measureCapacity (mi);
        if (! in && mi == from)
        {
            in = true;
            start = at + std::clamp<Tick> (fromTick, 0, cap);
        }
        at += cap;
        if (in && mi == to)
        {
            end = toTick > 0 ? at - cap + std::min (toTick, cap) : at;
            return end > start;
        }
    }
    if (! in) return false;
    end = at; // its last measure never came after its first: to the end of the clip
    return end > start;
}

std::vector<LoopSpan> loopSpans (const Score& s)
{
    std::vector<LoopSpan> out;
    if (! s.loopsOn) return out; // the loop button is off
    for (int i = 0; i < (int) s.loops.size(); ++i)
    {
        const auto& l = s.loops[(size_t) i];
        LoopSpan sp;
        sp.index = i;
        if (! l.on || ! measureRange (s, l.from, l.to, sp.start, sp.end, l.fromTick, l.toTick)) continue;
        // (with repeat signs a later bracket can unroll before an earlier one; one that overlaps is left out)
        if (! out.empty() && sp.start < out.back().end) continue;
        sp.passes = l.mode == Score::BracketMode::Once ? 1 : l.mode == Score::BracketMode::Next ? std::max (1, l.passes)
                  : l.mode == Score::BracketMode::Custom ? l.custom.passes : l.passes;
        sp.direction = l.direction;
        out.push_back (sp);
    }
    return out;
}

Sequence reverseSequence (const Sequence& seq, Tick from, Tick to)
{
    Sequence r;
    r.length = std::max<Tick> (0, to - from);
    for (const auto& e : seq.events)
    {
        if (e.start < from || e.start >= to) continue;
        const Tick written = std::max<Tick> (1, e.written > 0 ? e.written : e.length);
        NoteEvent n = e;
        n.start = to - e.start - written;
        if (n.start < 0)
        {
            // it runs past the end: it starts the reversed part, as long as it fits
            n.length = std::max<Tick> (10, n.length + n.start);
            n.written = std::max<Tick> (1, written + n.start);
            n.start = 0;
        }
        n.length = std::min (n.length, std::max<Tick> (10, r.length - n.start));
        r.events.push_back (n);
    }
    std::stable_sort (r.events.begin(), r.events.end(), [] (const NoteEvent& a, const NoteEvent& b) { return a.start < b.start; });
    return r;
}

std::vector<PlayBracket> playBrackets (const Score& s)
{
    std::vector<PlayBracket> out;
    const auto spans = loopSpans (s);
    if (spans.empty()) return out;
    const auto written = buildSequence (s);
    const Tick len = written.length;
    const Tick whole = s.direction == PlayDirection::PingPong ? 2 * len : len;
    // after its passes: on past it, stop, or another bracket (its start, the way the clip goes there)
    auto after = [&] (PlayBracket& b, size_t k, bool back) {
        const auto& l = s.loops[(size_t) spans[k].index];
        using L = Score::LoopBracket;
        b.id = l.id;
        if (l.mode == Score::BracketMode::Loop) return;
        if (l.mode == Score::BracketMode::Once) { b.goTo = { PlayBracket::kStop }; return; }
        auto startOf = [&] (Tick start, Tick end) { return back ? whole - end : start; };
        const bool custom = l.mode == Score::BracketMode::Custom;
        if (custom && l.custom.goTo.empty()) return; // on past it
        for (auto g : custom ? l.custom.goTo : l.goTo.empty() ? std::vector<uint32_t> { L::kGoNext } : l.goTo)
        {
            Tick to = PlayBracket::kOn;
            if (g == L::kGoStop) to = PlayBracket::kStop;
            else if (g == L::kGoNext)
            {
                if (back ? k > 0 : k + 1 < spans.size()) to = startOf (spans[back ? k - 1 : k + 1].start, spans[back ? k - 1 : k + 1].end);
            }
            else if (g != L::kGoOn)
                for (const auto& o : s.loops)
                {
                    Tick start = 0, end = 0;
                    if (o.id == g && measureRange (s, o.from, o.to, start, end, o.fromTick, o.toTick)) { to = startOf (start, end); break; }
                }
            b.goTo.push_back (to);
        }
    };
    if (s.direction != PlayDirection::Backwards)
        for (size_t k = 0; k < spans.size(); ++k)
        {
            const auto& sp = spans[k];
            PlayBracket b;
            b.start = sp.start;
            b.end = sp.end;
            b.passes = sp.passes;
            b.direction = sp.direction;
            after (b, k, false);
            if (b.direction != PlayDirection::Forward) b.against = reverseSequence (written, sp.start, sp.end);
            out.push_back (std::move (b));
        }
    if (s.direction != PlayDirection::Forward)
    {
        // going back: from the last bracket to the first, each from its end to its start
        for (auto it = spans.rbegin(); it != spans.rend(); ++it)
        {
            PlayBracket b;
            b.start = whole - it->end;
            b.end = whole - it->start;
            b.passes = it->passes;
            b.direction = it->direction;
            after (b, (size_t) (spans.rend() - it) - 1, true);
            if (it->direction == PlayDirection::Forward) b.direction = PlayDirection::Backwards;
            else if (it->direction == PlayDirection::Backwards) b.direction = PlayDirection::Forward;
            if (b.direction != PlayDirection::Forward)
            {
                b.against.length = it->end - it->start;
                for (auto e : written.events)
                    if (e.start >= it->start && e.start < it->end)
                    {
                        e.length = std::min (e.length, it->end - e.start); // what sounds at its end stops there
                        e.start -= it->start;
                        b.against.events.push_back (e);
                    }
            }
            out.push_back (std::move (b));
        }
    }
    return out;
}

Sequence performedSequence (const Score& s)
{
    const auto base = playSequence (s);
    Sequence out;
    Tick at = 0;
    // cut: what still sounds at `to` stops there (playback jumps), as it does live
    auto copy = [&] (const Sequence& seq, Tick from, Tick to, bool cut) {
        if (to <= from) return;
        for (auto e : seq.events)
            if (e.start >= from && e.start < to)
            {
                if (cut) e.length = std::min (e.length, to - e.start);
                e.start += at - from;
                out.events.push_back (e);
            }
        at += to - from;
    };
    Tick src = 0;
    const auto brackets = playBrackets (s);
    std::vector<int> done (brackets.size(), 0);       // how often each was played
    // where a bracket was reached from, with those counts: the same again goes round for ever
    std::set<std::pair<std::pair<size_t, Tick>, std::vector<int>>> seen;
    bool stopped = false;
    for (size_t k = 0; k < brackets.size();)
    {
        const auto& b = brackets[k];
        if (b.start < src) { ++k; continue; }
        const bool round = seen.count ({ { k, src }, done }) > 0 || seen.size() > 4000;
        if (round) { stopped = true; break; }
        seen.insert ({ { k, src }, done });
        seen.insert ({ { k, b.start }, done });
        copy (base, src, b.start, b.direction == PlayDirection::Backwards);
        const auto& go = b.goTo;
        const Tick to = go.empty() ? PlayBracket::kOn : go[(size_t) std::min (done[k], (int) go.size() - 1)];
        done[k] = std::min (done[k] + 1, std::max (0, (int) go.size() - 1)); // (past the last entry nothing changes)
        const int n = std::max (1, b.passes);
        for (int p = 0; p < n; ++p)
        {
            if (b.direction == PlayDirection::Backwards || (b.direction == PlayDirection::PingPong && p % 2 == 1))
                copy (b.against, 0, b.end - b.start, true);
            else
                copy (base, b.start, b.end, p + 1 < n || to != PlayBracket::kOn);
        }
        src = b.end;
        if (to == PlayBracket::kStop) { stopped = true; break; }
        if (to >= 0) { src = to; k = 0; }
        else ++k;
    }
    if (! stopped) copy (base, src, base.length, false);
    std::stable_sort (out.events.begin(), out.events.end(), [] (const NoteEvent& a, const NoteEvent& b) { return a.start < b.start; });
    out.length = at;
    return out;
}

Sequence playSequence (const Score& s)
{
    auto seq = buildSequence (s);
    if (s.direction == PlayDirection::Backwards) return reverseSequence (seq, 0, seq.length);
    if (s.direction == PlayDirection::PingPong && seq.length > 0)
    {
        auto back = reverseSequence (seq, 0, seq.length);
        for (auto e : back.events)
        {
            e.start += seq.length;
            seq.events.push_back (e);
        }
        seq.length *= 2;
    }
    return seq;
}

Sequence buildSequence (const Score& s)
{
    Sequence seq;
    const auto order = playbackOrder (s);
    const auto& pb = s.playback;
    const auto velocities = computeVelocities (s);

    std::vector<Pending> all;
    for (int st = 0; st < (int) s.staves.size(); ++st)
    for (int layer = 0; layer < kLayers; ++layer)
    {
        const auto& staff = s.staves[st];
        const int channel = std::clamp (staff.midiChannel, 1, 16);
        std::map<int, size_t> openTies; // midi note -> index in `all`
        bool inSlur = false;
        Tick t = 0;
        for (int mi : order)
        {
            Tick pos = t;
            const auto& es = staff.measures[mi].layers[layer];
            for (size_t ei = 0; ei < es.size(); ++ei)
            {
                const auto& e = es[ei];
                const int entryVel = velocities[(size_t) st][(size_t) mi][(size_t) layer][ei];
                const Tick d = e.duration();
                if (e.grace)
                {
                    for (const auto& n : e.notes)
                    {
                        const Tick gl = PPQ / 10;
                        all.push_back ({ std::max<Tick> (0, pos - gl), gl, n.pitch.midi(), channel, entryVel,
                                         false, false, false, false, false });
                    }
                    continue;
                }
                if (e.rest)
                {
                    openTies.clear();
                    pos += d;
                    continue;
                }
                if (e.slurStart) inSlur = true;
                const bool slurLast = inSlur && e.slurEnd;
                const bool slurred = inSlur && ! e.slurEnd;
                if (e.slurEnd) inSlur = false;

                std::map<int, size_t> nextTies;
                for (const auto& n : e.notes)
                {
                    const int midi = std::clamp (n.pitch.midi(), 0, 127);
                    auto it = openTies.find (midi);
                    size_t idx;
                    if (it != openTies.end())
                    {
                        idx = it->second;
                        all[idx].written += d;
                        // the articulation of the last tied note decides the release
                        all[idx].staccato = e.staccato;
                        all[idx].tenuto = e.tenuto;
                        all[idx].slurred = slurred;
                        all[idx].slurLast = slurLast;
                    }
                    else
                    {
                        all.push_back ({ pos, d, midi, channel, std::clamp (entryVel, 1, 127),
                                         e.staccato, e.tenuto, slurred, slurLast, false });
                        idx = all.size() - 1;
                    }
                    if (n.tieToNext) nextTies[midi] = idx;
                }
                openTies = std::move (nextTies);
                pos += d;
            }
            t += s.measureCapacity (mi);
        }
    }

    seq.events.reserve (all.size());
    for (const auto& p : all)
    {
        double f = pb.normalLength;
        if (p.staccato) f = pb.staccatoLength;
        else if (p.tenuto) f = pb.tenutoLength;
        else if (p.slurred) f = 1.0 + pb.legatoOverlap;
        else if (p.slurLast) f = pb.slurEndLength;
        if (p.slurred && p.staccato) f = std::max (pb.staccatoLength, 0.75); // portato under a slur
        const Tick len = std::max<Tick> (10, (Tick) std::llround ((double) p.written * f));
        seq.events.push_back ({ p.start, len, p.written, (uint8_t) p.note, (uint8_t) p.velocity, (uint8_t) p.channel });
    }
    std::stable_sort (seq.events.begin(), seq.events.end(), [] (const NoteEvent& a, const NoteEvent& b) { return a.start < b.start; });

    Tick total = 0;
    for (int mi : order) total += s.measureCapacity (mi);
    seq.length = total;
    return seq;
}

// ---------------------------------------------------------------- Scheduler

Scheduler::Scheduler() = default;

void Scheduler::allNotesOff (int sampleOffset, const Out& out)
{
    for (int i = 0; i < count; ++i)
        out (sampleOffset, false, sounding[i].channel, sounding[i].note, 0);
    count = 0;
}

void Scheduler::process (const Sequence* seq, const Block& b, const Out& out)
{
    if (! b.playing || b.numSamples <= 0 || b.beatsPerSample <= 0)
    {
        if (wasPlaying || count > 0) allNotesOff (0, out);
        wasPlaying = false;
        return;
    }

    const double start = b.beat;
    const double end = start + b.numSamples * b.beatsPerSample;

    if (wasPlaying && std::abs (start - expectedBeat) > 1e-4)
        allNotesOff (0, out); // the playhead jumped

    if (b.loopActive && b.loopEnd > b.loopStart && start < b.loopEnd && end > b.loopEnd + 1e-9)
    {
        const int split = std::clamp ((int) std::floor ((b.loopEnd - start) / b.beatsPerSample), 0, b.numSamples);
        segment (seq, b, start, b.loopEnd, 0, out);
        allNotesOff (split, out);
        const double rest = end - b.loopEnd;
        segment (seq, b, b.loopStart, b.loopStart + rest, split, out);
        expectedBeat = b.loopStart + rest;
    }
    else
    {
        segment (seq, b, start, end, 0, out);
        expectedBeat = end;
    }
    wasPlaying = true;
}

void Scheduler::segment (const Sequence* seq, const Block& b, double start, double end, int sampleBase, const Out& out)
{
    auto sampleAt = [&] (double beat) {
        const int s = sampleBase + (int) std::floor ((beat - start) / b.beatsPerSample);
        return std::clamp (s, 0, b.numSamples - 1);
    };

    // note offs due in this segment
    for (int i = 0; i < count;)
    {
        if (sounding[i].offBeat < end)
        {
            out (sampleAt (std::max (sounding[i].offBeat, start)), false, sounding[i].channel, sounding[i].note, 0);
            sounding[i] = sounding[--count];
        }
        else
            ++i;
    }

    if (! seq || seq->events.empty()) return;

    // Score time of this segment. In clip mode the sequence repeats.
    double s0 = start - b.offsetBeats, s1 = end - b.offsetBeats;
    if (s1 <= 0) return;
    double cycleBase = 0;
    if (b.loopSequence && b.sequenceLoopBeats > 0)
    {
        cycleBase = std::floor (s0 / b.sequenceLoopBeats) * b.sequenceLoopBeats;
        s0 -= cycleBase;
        s1 -= cycleBase;
    }

    for (int pass = 0; pass < 2; ++pass)
    {
        const Tick t0 = (Tick) std::ceil (std::max (0.0, s0) * PPQ - 1e-6);
        const double endTicks = s1 * PPQ;
        auto it = std::lower_bound (seq->events.begin(), seq->events.end(), t0,
                                    [] (const NoteEvent& e, Tick t) { return e.start < t; });
        for (; it != seq->events.end() && (double) it->start < endTicks - 1e-6; ++it)
        {
            const double onBeat = b.offsetBeats + cycleBase + (double) it->start / PPQ;
            const double offBeat = onBeat + (double) it->length / PPQ;
            // retrigger: end a sounding note of the same pitch first
            for (int i = 0; i < count; ++i)
                if (sounding[i].note == it->note && sounding[i].channel == it->channel)
                {
                    out (sampleAt (onBeat), false, it->channel, it->note, 0);
                    sounding[i] = sounding[--count];
                    break;
                }
            out (sampleAt (onBeat), true, it->channel, it->note, it->velocity);
            if (offBeat < end)
                out (sampleAt (offBeat), false, it->channel, it->note, 0);
            else if (count < kMaxSounding)
                sounding[count++] = { it->note, it->channel, offBeat };
        }

        // clip mode: the segment may cross the end of the sequence
        if (! (b.loopSequence && b.sequenceLoopBeats > 0 && s1 > b.sequenceLoopBeats)) break;
        cycleBase += b.sequenceLoopBeats;
        s0 = 0;
        s1 -= b.sequenceLoopBeats;
    }
}

} // namespace staffpaper
