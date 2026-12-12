#include "staffpaper/Project.h"

#include <chrono>

#include <algorithm>
#include <cctype>
#include <sstream>

namespace staffpaper
{

const char* launchQuantizeName (LaunchQuantize q)
{
    switch (q)
    {
        case LaunchQuantize::Free: return "Free (at once)";
        case LaunchQuantize::N128: return "128th";
        case LaunchQuantize::N64: return "64th";
        case LaunchQuantize::N32: return "32nd";
        case LaunchQuantize::N16: return "16th";
        case LaunchQuantize::N8: return "8th";
        case LaunchQuantize::Quarter: return "Quarter";
        case LaunchQuantize::Half: return "Half";
        case LaunchQuantize::Whole: return "Whole";
        case LaunchQuantize::DoubleWhole: return "Double whole";
        case LaunchQuantize::Measure: return "Measure";
        case LaunchQuantize::Clip: return "Clip length (when the playing clip ends)";
        default: return "?";
    }
}

Project Project::makeDefault()
{
    Project p;
    Clip c;
    c.name = "Clip 1";
    c.mode = PlayMode::Once;
    c.score = Score::makeEmpty (8);
    p.clips.push_back (c);
    p.fixIds();
    return p;
}

bool Project::fixIds()
{
    bool changed = false;
    std::vector<uint32_t> seen;
    static uint32_t counter = 0;
    for (auto& c : clips)
    {
        if (c.id == 0 || std::find (seen.begin(), seen.end(), c.id) != seen.end())
        {
            // ids only need to differ within one project; mix the time and a counter so they rarely repeat
            uint32_t id;
            do
            {
                const auto t = (uint64_t) std::chrono::steady_clock::now().time_since_epoch().count();
                id = (uint32_t) ((t ^ (t >> 29) ^ (++counter * 2654435761u)) & 0x7fffffffu);
            } while (id == 0 || std::find (seen.begin(), seen.end(), id) != seen.end());
            c.id = id;
            changed = true;
        }
        seen.push_back (c.id);
    }
    return changed;
}

int Project::indexOfId (uint32_t id) const
{
    if (id == 0) return -1;
    for (size_t i = 0; i < clips.size(); ++i)
        if (clips[i].id == id) return (int) i;
    return -1;
}

void Clip::setMode (PlayMode m, PlayDirection d)
{
    if (mode == PlayMode::Custom) custom.direction = score.direction;
    mode = m;
    score.direction = d;
    if (m == PlayMode::Custom) custom.direction = d;
}

void Clip::nextMode()
{
    switch (mode)
    {
        case PlayMode::Loop:
            if (score.direction == PlayDirection::PingPong) setMode (PlayMode::Once);
            else setMode (PlayMode::Loop, nextDirection (score.direction));
            break;
        case PlayMode::Once: setMode (PlayMode::Next); break;
        case PlayMode::Next: setMode (PlayMode::Custom, custom.direction); break;
        default: setMode (PlayMode::Loop); break;
    }
}

std::vector<int> Project::route (int start) const
{
    std::vector<int> out;
    if (start < 0 || start >= (int) clips.size()) return out;
    std::vector<int> passes (clips.size(), 0);
    // the clip and every clip's pass (held at its last one): the same again = round for ever
    std::vector<std::pair<int, std::vector<int>>> seen;
    int cur = start;
    while (cur >= 0 && out.size() < 4096)
    {
        const auto& c = clips[(size_t) cur];
        std::vector<int> held (clips.size());
        for (size_t k = 0; k < clips.size(); ++k) held[k] = std::min (passes[k], std::max (0, (int) clips[k].goToList().size() - 1));
        auto state = std::make_pair (cur, std::move (held));
        if (std::find (seen.begin(), seen.end(), state) != seen.end()) break;
        seen.push_back (std::move (state));
        out.push_back (cur);
        if (! c.goesOn()) break;
        const int next = nextAfter (cur, passes[(size_t) cur]);
        passes[(size_t) cur]++;
        cur = next;
    }
    return out;
}

int Project::nextAfter (int clip, int pass) const
{
    if (clip < 0 || clip >= (int) clips.size()) return -1;
    const auto& c = clips[(size_t) clip];
    if (! c.goesOn()) return -1;
    const auto& list = c.goToList();
    const uint32_t to = list.empty() ? Clip::kGoNext : list[(size_t) std::clamp (pass, 0, (int) list.size() - 1)];
    if (to == Clip::kGoNext) return clip + 1 < (int) clips.size() ? clip + 1 : -1;
    return indexOfId (to); // Stop, or a clip that was deleted: it stops
}

// ---------------------------------------------------------------- token I/O

namespace
{
    struct Writer
    {
        std::ostringstream o;
        Writer& tok (const std::string& s) { o << s << ' '; return *this; }
        Writer& num (long long v) { o << v << ' '; return *this; }
        Writer& real (double v) { o << v << ' '; return *this; }
        Writer& str (const std::string& s)
        {
            o << '"';
            for (char c : s)
            {
                if (c == '"' || c == '\\') o << '\\';
                if (c == '\n') { o << "\\n"; continue; }
                o << c;
            }
            o << "\" ";
            return *this;
        }
        Writer& nl() { o << '\n'; return *this; }
    };

    struct Reader
    {
        const std::string& s;
        size_t p = 0;
        bool ok = true;
        std::string err;

        explicit Reader (const std::string& text) : s (text) {}

        void skip()
        {
            while (p < s.size() && std::isspace ((unsigned char) s[p])) ++p;
        }
        bool atEnd() { skip(); return p >= s.size(); }
        std::string tok()
        {
            skip();
            size_t a = p;
            while (p < s.size() && ! std::isspace ((unsigned char) s[p])) ++p;
            if (a == p) fail ("unexpected end");
            return s.substr (a, p - a);
        }
        long long num()
        {
            auto t = tok();
            try { return std::stoll (t); }
            catch (...) { fail ("bad number '" + t + "'"); return 0; }
        }
        double real()
        {
            auto t = tok();
            try { return std::stod (t); }
            catch (...) { fail ("bad number '" + t + "'"); return 0; }
        }
        std::string str()
        {
            skip();
            if (p >= s.size() || s[p] != '"') { fail ("expected string"); return {}; }
            ++p;
            std::string out;
            while (p < s.size() && s[p] != '"')
            {
                if (s[p] == '\\' && p + 1 < s.size())
                {
                    ++p;
                    out += (s[p] == 'n') ? '\n' : s[p];
                }
                else
                    out += s[p];
                ++p;
            }
            ++p;
            return out;
        }
        void expect (const char* word)
        {
            auto t = tok();
            if (t != word) fail (std::string ("expected '") + word + "', got '" + t + "'");
        }
        void fail (const std::string& e)
        {
            if (ok) err = e;
            ok = false;
            p = s.size();
        }
    };

    template <typename E>
    E clampEnum (long long v, E count)
    {
        if (v < 0 || v >= (long long) count) return (E) 0;
        return (E) v;
    }

    // a typed meter's text as one token ("-" for a plain one); it never holds spaces
    std::string meterToken (const TimeSig& t) { return t.text.empty() ? "-" : t.text; }
    void readMeterToken (Reader& r, TimeSig& t)
    {
        const auto text = r.tok();
        if (text == "-") return;
        TimeSig parsed;
        std::string error;
        if (parseMeter (text, parsed, error) && parsed.num == t.num && parsed.den == t.den) t = parsed;
    }

    // the custom loop of a bracket or a clip
    void writeCustom (Writer& w, const CustomLoop& c)
    {
        w.num (c.passes).num ((int) c.direction).num ((long long) c.goTo.size());
        for (auto g : c.goTo) w.num (g);
    }

    void readCustom (Reader& r, CustomLoop& c)
    {
        c.passes = (int) std::clamp<long long> (r.num(), 0, kMaxPasses);
        c.direction = clampEnum (r.num(), PlayDirection::Count);
        const auto n = r.num();
        if (n < 0 || n > 4096) r.fail ("bad pass count");
        for (long long k = 0; k < n && r.ok; ++k) c.goTo.push_back ((uint32_t) r.num());
    }

    void writeScore (Writer& w, const Score& s)
    {
        w.tok ("score").num (11).nl();
        w.tok ("title").str (s.title).nl();
        w.tok ("meter").num (s.timeSig.num).num (s.timeSig.den).tok (meterToken (s.timeSig)).tok ("key").num (s.keyFifths).num (s.keyName).nl();
        w.tok ("spread").num (s.velocitySpread).nl();
        // version 9: the clip's direction and its loop brackets (version 8 had one bracket); version 10: where in
        // its first and last measure a bracket starts and ends; version 11: the loop button (brackets shown and playing)
        w.tok ("loops").num ((int) s.direction).num ((long long) s.loops.size()).num (s.loopsOn).nl();
        for (const auto& l : s.loops)
        {
            w.tok ("lb").num (l.on).num (l.from).num (l.to).num (l.passes).num ((int) l.direction).num (l.fromTick).num (l.toTick);
            // version 11: its id, mode and where Next goes
            w.num (l.id).num ((int) l.mode).num ((long long) l.goTo.size());
            for (auto g : l.goTo) w.num (g);
            writeCustom (w, l.custom);
            w.nl();
        }
        const auto& pb = s.playback;
        w.tok ("playback").real (pb.normalLength).real (pb.staccatoLength).num (pb.staccatoVelocity)
            .real (pb.tenutoLength).real (pb.legatoOverlap).real (pb.slurEndLength)
            .num (pb.slurStartVelocity).num (pb.slurEndVelocity).num (pb.velocity).num (pb.accentBoost).nl();
        w.tok ("dynamics");
        for (int v : pb.dynamicVelocity) w.num (v);
        w.nl();
        w.tok ("measures").num (s.numMeasures()).nl();
        for (const auto& m : s.measures)
        {
            w.tok ("m");
            if (m.timeSig) w.num (m.timeSig->num).num (m.timeSig->den).tok (meterToken (*m.timeSig));
            else w.num (0).num (0).tok ("-");
            if (m.keyFifths) w.num (m.keyName >= 0 ? 2 + m.keyName : 1).num (*m.keyFifths); else w.num (0).num (0);
            w.num ((int) m.barline).num (m.repeatStart).num (m.repeatEnd).num (m.repeatTimes)
                .num (m.endingMask).num (m.pickupLength).nl();
        }
        w.tok ("staves").num ((long long) s.staves.size()).nl();
        for (const auto& st : s.staves)
        {
            w.tok ("staff").num ((int) st.clef).num (st.midiChannel).nl();
            for (const auto& sm : st.measures)
            {
                w.tok ("sm").num (sm.clefChange ? (int) *sm.clefChange : -1).num (kLayers).nl();
                for (const auto& layer : sm.layers)
                {
                    w.tok ("layer").num ((long long) layer.size()).nl();
                    for (const auto& e : layer)
                    {
                        unsigned flags = 0;
                        int bit = 0;
                        for (bool f : { e.tupletStart, e.rest, e.hidden, e.grace, e.flatBeam, e.staccato, e.tenuto, e.accent, e.slurStart, e.slurEnd, e.graceSlash })
                            flags |= (f ? 1u : 0u) << bit++;
                        w.tok ("e").num (e.value).num (e.dots).num (e.tuplet.actual).num (e.tuplet.normal)
                            .num (flags).num ((int) e.stem).num ((int) e.beam)
                            .num (e.clefBefore ? (int) *e.clefBefore : -1)
                            .num (e.dynamic ? (int) *e.dynamic : -1).num (e.velocity)
                            .num (e.octaveStart).num (e.octaveEnd).num (e.noAutoOctave)
                            .num ((long long) e.notes.size());
                        for (const auto& n : e.notes)
                            w.num (n.pitch.dia).num (n.pitch.alter).num (n.tieToNext).num ((int) n.accidental).num (n.parentheses);
                        w.nl();
                    }
                }
            }
        }
        w.tok ("endscore").nl();
    }

    void readScore (Reader& r, Score& s)
    {
        s = Score {};
        r.expect ("score");
        const auto version = r.num();
        if (version < 1 || version > 11) r.fail ("unsupported score version");
        r.expect ("title");
        s.title = r.str();
        r.expect ("meter");
        s.timeSig.num = (int) std::max (1LL, r.num());
        s.timeSig.den = (int) std::max (1LL, r.num());
        if (version >= 7) readMeterToken (r, s.timeSig);
        r.expect ("key");
        s.keyFifths = (int) r.num();
        if (version >= 5) s.keyName = std::max (-1, (int) r.num());
        if (version >= 6)
        {
            r.expect ("spread");
            s.velocitySpread = (int) std::clamp<long long> (r.num(), 0, Score::kSpreadSteps);
        }
        if (version == 8)
        {
            // one bracket: kept (on or off) once it was ever set
            r.expect ("loop");
            Score::LoopBracket l;
            l.on = r.num() != 0;
            l.from = (int) std::max (0LL, r.num());
            l.to = (int) std::max ((long long) l.from, r.num());
            l.passes = (int) std::clamp<long long> (r.num(), 0, kMaxPasses);
            if (l.on || l.to > l.from || l.from > 0) s.loops.push_back (l);
        }
        else if (version >= 9)
        {
            r.expect ("loops");
            s.direction = clampEnum (r.num(), PlayDirection::Count);
            const auto n = std::clamp<long long> (r.num(), 0, 999);
            if (version >= 11) s.loopsOn = r.num() != 0;
            for (long long i = 0; i < n; ++i)
            {
                r.expect ("lb");
                Score::LoopBracket l;
                l.on = r.num() != 0;
                l.from = (int) std::max (0LL, r.num());
                l.to = (int) std::max ((long long) l.from, r.num());
                l.passes = (int) std::clamp<long long> (r.num(), 0, kMaxPasses);
                l.direction = clampEnum (r.num(), PlayDirection::Count);
                if (version >= 10)
                {
                    l.fromTick = (Tick) std::max (0LL, r.num());
                    l.toTick = (Tick) std::max (0LL, r.num());
                }
                if (version >= 11)
                {
                    l.id = (uint32_t) r.num();
                    l.mode = clampEnum (r.num(), Score::BracketMode::Count);
                    const auto ng = r.num();
                    if (ng < 0 || ng > 4096) r.fail ("bad pass count");
                    for (long long k = 0; k < ng && r.ok; ++k) l.goTo.push_back ((uint32_t) r.num());
                    readCustom (r, l.custom);
                }
                s.loops.push_back (l);
            }
        }
        r.expect ("playback");
        auto& pb = s.playback;
        pb.normalLength = r.real();
        pb.staccatoLength = r.real();
        pb.staccatoVelocity = (int) r.num();
        pb.tenutoLength = r.real();
        pb.legatoOverlap = r.real();
        pb.slurEndLength = r.real();
        pb.slurStartVelocity = (int) r.num();
        pb.slurEndVelocity = (int) r.num();
        pb.velocity = (int) r.num();
        pb.accentBoost = (int) r.num();
        if (version >= 3)
        {
            r.expect ("dynamics");
            for (auto& v : pb.dynamicVelocity) v = std::clamp ((int) r.num(), 1, 127);
        }
        r.expect ("measures");
        const auto nm = r.num();
        if (nm < 1 || nm > 100000) r.fail ("bad measure count");
        for (long long i = 0; i < nm && r.ok; ++i)
        {
            r.expect ("m");
            MeasureInfo m;
            const int tn = (int) r.num(), td = (int) r.num();
            if (tn > 0 && td > 0)
            {
                TimeSig t;
                t.num = tn;
                t.den = td;
                m.timeSig = t;
            }
            if (version >= 7)
            {
                TimeSig t = m.timeSig.value_or (TimeSig {});
                readMeterToken (r, t);
                if (m.timeSig) m.timeSig = t;
            }
            const auto keyFlag = r.num();
            const int k = (int) r.num();
            if (keyFlag != 0) m.keyFifths = k;
            if (keyFlag >= 2) m.keyName = (int) (keyFlag - 2);
            m.barline = clampEnum ((long long) r.num(), Barline::Count);
            m.repeatStart = r.num() != 0;
            m.repeatEnd = r.num() != 0;
            m.repeatTimes = (int) r.num();
            m.endingMask = (unsigned) r.num();
            m.pickupLength = r.num();
            s.measures.push_back (m);
        }
        r.expect ("staves");
        const auto ns = r.num();
        if (ns < 1 || ns > 16) r.fail ("bad staff count");
        for (long long si = 0; si < ns && r.ok; ++si)
        {
            r.expect ("staff");
            Staff st;
            st.clef = clampEnum (r.num(), Clef::Count);
            st.midiChannel = (int) r.num();
            for (long long mi = 0; mi < nm && r.ok; ++mi)
            {
                r.expect ("sm");
                StaffMeasure sm;
                const auto c = r.num();
                if (c >= 0) sm.clefChange = clampEnum (c, Clef::Count);
                const auto nl = (version >= 3) ? r.num() : 1;
                for (long long li = 0; li < nl && r.ok; ++li)
                {
                    if (version >= 3) r.expect ("layer");
                    const auto ne = r.num();
                    for (long long ei = 0; ei < ne && r.ok; ++ei)
                    {
                        r.expect ("e");
                        Entry e;
                        e.value = std::clamp ((int) r.num(), 1, 8);
                        e.dots = std::clamp ((int) r.num(), 0, 3);
                        e.tuplet.actual = (int) r.num();
                        e.tuplet.normal = (int) r.num();
                        const auto flags = (unsigned) r.num();
                        int bit = 0;
                        for (bool* f : { &e.tupletStart, &e.rest, &e.hidden, &e.grace, &e.flatBeam, &e.staccato, &e.tenuto, &e.accent, &e.slurStart, &e.slurEnd, &e.graceSlash })
                            *f = (flags >> bit++) & 1u;
                        e.stem = (StemDir) std::clamp ((int) r.num(), 0, 2);
                        e.beam = (BeamMode) std::clamp ((int) r.num(), 0, 2);
                        const auto cb = r.num();
                        if (cb >= 0) e.clefBefore = clampEnum (cb, Clef::Count);
                        if (version >= 3)
                        {
                            const auto dyn = r.num();
                            if (dyn >= 0) e.dynamic = clampEnum (dyn, Dynamic::Count);
                            e.velocity = std::clamp ((int) r.num(), 0, 127);
                        }
                        if (version >= 4)
                        {
                            e.octaveStart = std::clamp ((int) r.num(), -2, 2);
                            e.octaveEnd = r.num() != 0;
                            e.noAutoOctave = r.num() != 0;
                        }
                        const auto nn = r.num();
                        for (long long k = 0; k < nn && r.ok; ++k)
                        {
                            Note n;
                            n.pitch.dia = (int) r.num();
                            n.pitch.alter = (int) r.num();
                            n.tieToNext = r.num() != 0;
                            n.accidental = (AccidentalMode) std::clamp ((int) r.num(), 0, 2);
                            n.parentheses = r.num() != 0;
                            e.notes.push_back (n);
                        }
                        if (li < kLayers) sm.layers[(size_t) li].push_back (e);
                    }
                }
                st.measures.push_back (sm);
            }
            s.staves.push_back (st);
        }
        r.expect ("endscore");
        s.tidyLoops();
    }
} // namespace

std::string scoreToText (const Score& s)
{
    Writer w;
    writeScore (w, s);
    return w.o.str();
}

bool scoreFromText (const std::string& text, Score& out, std::string* error)
{
    Reader r (text);
    Score s;
    readScore (r, s);
    if (! r.ok)
    {
        if (error) *error = r.err;
        return false;
    }
    out = s;
    return true;
}

std::string Project::toText() const
{
    Writer w;
    w.tok ("staffpaper-project").num (10).nl();
    w.tok ("settings").num (selectedClip).num (songClip).num ((int) quantize).num (followHostTempo)
        .num (followHostMeter).real (offsetBars).num (midiThru).nl();
    w.tok ("settings2").num (audition).num (auditionMove).num (cueOnly).nl();
    w.tok ("colours").num (colourNumber).num (selectNumber).num (playheadNumber).num (loopNumber).nl(); // version 10: the last two
    // version 9: the track this one follows (its tempo and play / stop), 0 = none
    w.tok ("follow").tok (std::to_string (followTrack)).nl();
    w.tok ("clips").num ((long long) clips.size()).nl();
    for (const auto& c : clips)
    {
        w.tok ("clip").str (c.name).num (c.colour).num ((int) c.mode).nl();
        // version 8: the clip's id, where Next goes, and the clips in other instances it starts
        w.tok ("clipplay").num (c.id).num ((long long) c.goTo.size());
        for (auto g : c.goTo) w.num (g);
        w.num ((long long) c.links.size());
        for (const auto& l : c.links) w.tok (std::to_string (l.track)).num (l.clip);
        writeCustom (w, c.custom); // version 10
        w.nl();
        writeScore (w, c.score);
    }
    return w.o.str();
}

bool Project::fromText (const std::string& text, Project& out, std::string* error)
{
    Reader r (text);
    Project p;
    r.expect ("staffpaper-project");
    const auto pv = r.num();
    if (pv < 1 || pv > 10) r.fail ("unsupported project version");
    r.expect ("settings");
    p.selectedClip = (int) r.num();
    p.songClip = (int) r.num();
    {
        const auto q = r.num();
        // before version 6: off, 1 beat, 1, 2 or 4 bars
        if (pv < 6) p.quantize = q == 0 ? LaunchQuantize::Free : q == 1 ? LaunchQuantize::Quarter : LaunchQuantize::Measure;
        else p.quantize = clampEnum (q, LaunchQuantize::Count);
    }
    p.followHostTempo = r.num() != 0;
    p.followHostMeter = r.num() != 0;
    p.offsetBars = r.real();
    p.midiThru = r.num() != 0;
    if (pv >= 2)
    {
        r.expect ("settings2");
        p.audition = r.num() != 0;
        if (pv >= 6) p.auditionMove = r.num() != 0;
        if (pv >= 7) p.cueOnly = r.num() != 0;
        if (pv < 5) { r.num(); r.num(); } // versions 2-4: Bitwig track colour on/off and an own colour, no longer used
    }
    if (pv == 3 || pv == 4)
    {
        r.expect ("settings3");
        r.num(); // an own selection colour, replaced by the numbered colours
    }
    if (pv >= 4)
    {
        r.expect (pv == 4 ? "settings4" : "colours");
        p.colourNumber = (int) std::clamp<long long> (r.num(), 0, 19);
        p.selectNumber = (int) std::clamp<long long> (r.num(), 0, 19);
        if (pv >= 10)
        {
            p.playheadNumber = (int) std::clamp<long long> (r.num(), 0, 19);
            p.loopNumber = (int) std::clamp<long long> (r.num(), 0, 19);
        }
    }
    if (pv >= 9)
    {
        r.expect ("follow");
        const auto t = r.tok();
        try { p.followTrack = (uint64_t) std::stoull (t); }
        catch (...) { p.followTrack = 0; }
    }
    r.expect ("clips");
    const auto nc = r.num();
    if (nc < 1 || nc > 1024) r.fail ("bad clip count");
    for (long long i = 0; i < nc && r.ok; ++i)
    {
        r.expect ("clip");
        Clip c;
        c.name = r.str();
        c.colour = (uint32_t) r.num();
        // 0 once, 1 loop (from version 8, 2 next; from version 10, 3 custom)
        c.mode = clampEnum (r.num(), PlayMode::Count);
        if (pv >= 8)
        {
            r.expect ("clipplay");
            c.id = (uint32_t) r.num();
            const auto ng = r.num();
            if (ng < 0 || ng > 4096) r.fail ("bad pass count");
            for (long long k = 0; k < ng && r.ok; ++k) c.goTo.push_back ((uint32_t) r.num());
            const auto nl = r.num();
            if (nl < 0 || nl > 4096) r.fail ("bad link count");
            for (long long k = 0; k < nl && r.ok; ++k)
            {
                ClipLink l;
                const auto t = r.tok();
                try { l.track = (uint64_t) std::stoull (t); }
                catch (...) { r.fail ("bad track id"); }
                l.clip = (uint32_t) r.num();
                c.links.push_back (l);
            }
            if (pv >= 10) readCustom (r, c.custom);
        }
        readScore (r, c.score);
        p.clips.push_back (c);
    }
    if (! r.ok)
    {
        if (error) *error = r.err;
        return false;
    }
    p.selectedClip = std::clamp (p.selectedClip, 0, (int) p.clips.size() - 1);
    if (p.songClip >= (int) p.clips.size()) p.songClip = -1;
    p.fixIds();
    out = std::move (p);
    return true;
}

} // namespace staffpaper
