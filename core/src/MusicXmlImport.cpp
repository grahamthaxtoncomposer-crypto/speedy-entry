#include "staffpaper/MusicXmlImport.h"

#include "staffpaper/MidiImport.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>

namespace staffpaper
{
namespace
{
// ---------------------------------------------------------------- a small XML reader

struct XNode
{
    std::string name, text;
    std::vector<std::pair<std::string, std::string>> attrs;
    std::vector<XNode> kids;

    const XNode* child (const char* n) const
    {
        for (const auto& k : kids)
            if (k.name == n) return &k;
        return nullptr;
    }
    std::string attr (const char* n) const
    {
        for (const auto& a : attrs)
            if (a.first == n) return a.second;
        return {};
    }
    std::string childText (const char* n) const
    {
        const auto* c = child (n);
        return c ? c->text : std::string();
    }
};

void appendUtf8 (std::string& out, unsigned long cp)
{
    if (cp < 0x80) out += (char) cp;
    else if (cp < 0x800) { out += (char) (0xC0 | (cp >> 6)); out += (char) (0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) { out += (char) (0xE0 | (cp >> 12)); out += (char) (0x80 | ((cp >> 6) & 0x3F)); out += (char) (0x80 | (cp & 0x3F)); }
    else { out += (char) (0xF0 | (cp >> 18)); out += (char) (0x80 | ((cp >> 12) & 0x3F)); out += (char) (0x80 | ((cp >> 6) & 0x3F)); out += (char) (0x80 | (cp & 0x3F)); }
}

std::string decode (const std::string& s)
{
    std::string out;
    for (size_t i = 0; i < s.size(); ++i)
    {
        if (s[i] != '&') { out += s[i]; continue; }
        const size_t semi = s.find (';', i);
        if (semi == std::string::npos) { out += s[i]; continue; }
        const std::string ent = s.substr (i + 1, semi - i - 1);
        if (ent == "amp") out += '&';
        else if (ent == "lt") out += '<';
        else if (ent == "gt") out += '>';
        else if (ent == "quot") out += '"';
        else if (ent == "apos") out += '\'';
        else if (! ent.empty() && ent[0] == '#')
            appendUtf8 (out, ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X') ? std::strtoul (ent.c_str() + 2, nullptr, 16)
                                                                                : std::strtoul (ent.c_str() + 1, nullptr, 10));
        else { out += s.substr (i, semi - i + 1); }
        i = semi;
    }
    return out;
}

struct XmlReader
{
    const std::string& s;
    size_t i = 0;
    std::string error;

    bool startsWith (const char* t) const { return s.compare (i, std::strlen (t), t) == 0; }

    void skipMisc() // whitespace, comments, processing instructions, DOCTYPE
    {
        for (;;)
        {
            while (i < s.size() && std::isspace ((unsigned char) s[i])) ++i;
            if (startsWith ("<?")) { const auto e = s.find ("?>", i); i = e == std::string::npos ? s.size() : e + 2; }
            else if (startsWith ("<!--")) { const auto e = s.find ("-->", i); i = e == std::string::npos ? s.size() : e + 3; }
            else if (startsWith ("<!"))
            {
                int depth = 0;
                for (; i < s.size(); ++i)
                {
                    if (s[i] == '[') ++depth;
                    else if (s[i] == ']') --depth;
                    else if (s[i] == '>' && depth <= 0) { ++i; break; }
                }
            }
            else return;
        }
    }

    bool element (XNode& n)
    {
        if (i >= s.size() || s[i] != '<') { error = "expected an element"; return false; }
        ++i;
        size_t b = i;
        while (i < s.size() && ! std::isspace ((unsigned char) s[i]) && s[i] != '>' && s[i] != '/') ++i;
        n.name = s.substr (b, i - b);
        for (;;) // attributes
        {
            while (i < s.size() && std::isspace ((unsigned char) s[i])) ++i;
            if (i >= s.size()) { error = "unexpected end"; return false; }
            if (s[i] == '/') { i = s.find ('>', i); if (i == std::string::npos) { error = "unexpected end"; return false; } ++i; return true; }
            if (s[i] == '>') { ++i; break; }
            b = i;
            while (i < s.size() && s[i] != '=' && ! std::isspace ((unsigned char) s[i])) ++i;
            std::string key = s.substr (b, i - b);
            while (i < s.size() && s[i] != '"' && s[i] != '\'') ++i;
            if (i >= s.size()) { error = "bad attribute"; return false; }
            const char q = s[i++];
            b = i;
            i = s.find (q, i);
            if (i == std::string::npos) { error = "bad attribute"; return false; }
            n.attrs.push_back ({ key, decode (s.substr (b, i - b)) });
            ++i;
        }
        std::string text;
        for (;;) // content
        {
            if (i >= s.size()) { error = "unexpected end in <" + n.name + ">"; return false; }
            if (startsWith ("</"))
            {
                i = s.find ('>', i);
                if (i == std::string::npos) { error = "unexpected end"; return false; }
                ++i;
                break;
            }
            if (startsWith ("<!--")) { const auto e = s.find ("-->", i); i = e == std::string::npos ? s.size() : e + 3; continue; }
            if (startsWith ("<![CDATA["))
            {
                const auto e = s.find ("]]>", i);
                if (e == std::string::npos) { error = "unexpected end"; return false; }
                text += s.substr (i + 9, e - i - 9);
                i = e + 3;
                continue;
            }
            if (startsWith ("<?")) { const auto e = s.find ("?>", i); i = e == std::string::npos ? s.size() : e + 2; continue; }
            if (s[i] == '<')
            {
                n.kids.emplace_back();
                if (! element (n.kids.back())) return false;
                continue;
            }
            b = i;
            while (i < s.size() && s[i] != '<') ++i;
            text += decode (s.substr (b, i - b));
        }
        // trim
        size_t a = 0, e = text.size();
        while (a < e && std::isspace ((unsigned char) text[a])) ++a;
        while (e > a && std::isspace ((unsigned char) text[e - 1])) --e;
        n.text = text.substr (a, e - a);
        return true;
    }
};

// ---------------------------------------------------------------- MusicXML → score

int toInt (const std::string& t, int fallback = 0)
{
    if (t.empty()) return fallback;
    char* end = nullptr;
    const long v = std::strtol (t.c_str(), &end, 10);
    return end == t.c_str() ? fallback : (int) v;
}

double toDouble (const std::string& t, double fallback = 0)
{
    if (t.empty()) return fallback;
    char* end = nullptr;
    const double v = std::strtod (t.c_str(), &end);
    return end == t.c_str() ? fallback : v;
}

int valueForType (const std::string& t)
{
    static const std::pair<const char*, int> types[] = {
        { "1024th", 1 }, { "512th", 1 }, { "256th", 1 }, { "128th", 1 }, { "64th", 1 }, { "32nd", 2 }, { "16th", 3 },
        { "eighth", 4 }, { "quarter", 5 }, { "half", 6 }, { "whole", 7 }, { "breve", 8 }, { "long", 8 }, { "maxima", 8 }
    };
    for (const auto& p : types)
        if (t == p.first) return p.second;
    return 0;
}

std::optional<Dynamic> dynamicFor (const std::string& n)
{
    for (int d = 0; d < (int) Dynamic::Count; ++d)
        if (n == dynamicName ((Dynamic) d)) return (Dynamic) d;
    return std::nullopt;
}

Clef clefFor (const XNode& c)
{
    const std::string sign = c.childText ("sign");
    const int line = toInt (c.childText ("line"), sign == "F" ? 4 : sign == "C" ? 3 : 2);
    const int oct = toInt (c.childText ("clef-octave-change"));
    if (sign == "F")
    {
        if (line == 3) return Clef::Baritone; // the F clef on the middle line reads like the C clef on the top line
        return oct < 0 ? Clef::Bass8vb : oct > 0 ? Clef::Bass8va : Clef::Bass;
    }
    if (sign == "C")
    {
        switch (line)
        {
            case 1: return Clef::Soprano;
            case 2: return Clef::MezzoSoprano;
            case 4: return Clef::Tenor;
            case 5: return Clef::Baritone;
            default: return Clef::Alto;
        }
    }
    if (sign == "percussion") return Clef::Percussion;
    return oct < 0 ? Clef::Treble8vb : oct > 0 ? Clef::Treble8va : Clef::Treble;
}

int stepFor (const std::string& s)
{
    static const char names[] = "CDEFGAB";
    const char* p = s.empty() ? nullptr : std::strchr (names, s[0]);
    return p ? (int) (p - names) : 0;
}

struct RawNote
{
    int staff = 0;
    std::string voice;
    Tick at = 0, dur = 0;
    int value = 0, dots = 0;
    Tuplet tuplet;
    bool tupletStart = false;
    bool rest = false, measureRest = false, hidden = false, grace = false, graceSlash = false;
    std::vector<Note> notes;
    int velocity = 0;
    bool staccato = false, tenuto = false, accent = false, slurStart = false, slurEnd = false;
};

enum class MarkKind { Dynamic, OctaveStart, OctaveStop, Clef };

struct Mark
{
    MarkKind kind;
    int staff = 0;
    std::string voice;
    Tick at = 0;
    int value = 0;
};

struct RawMeasure
{
    std::vector<RawNote> notes;
    std::vector<Mark> marks;
    std::optional<TimeSig> time;
    std::optional<int> fifths;
    int keyName = -1;
    std::map<int, Clef> clefsAtStart; // staff → clef at the start of the measure
    Tick length = 0;                  // furthest point reached
    bool implicit = false;
    Barline barline = Barline::Single;
    bool repeatStart = false, repeatEnd = false;
    int repeatTimes = 2;
    unsigned endingStart = 0;
    bool endingStop = false;
};

std::optional<TimeSig> readTime (const XNode& t)
{
    std::vector<std::pair<std::string, std::string>> pairs;
    std::string beats;
    for (const auto& k : t.kids)
    {
        if (k.name == "beats") beats = k.text;
        else if (k.name == "beat-type") pairs.push_back ({ beats, k.text });
    }
    if (pairs.empty()) return std::nullopt;
    std::string typed;
    if (pairs.size() == 1)
        typed = pairs[0].first.find ('+') != std::string::npos ? "(" + pairs[0].first + ")/" + pairs[0].second : pairs[0].first + "/" + pairs[0].second;
    else
        for (size_t k = 0; k < pairs.size(); ++k) typed += (k ? "+" : "") + pairs[k].first + "/" + pairs[k].second;
    TimeSig ts;
    std::string err;
    if (! parseMeter (typed, ts, err)) return std::nullopt;
    return ts;
}

int keyNameFor (int fifths, const std::string& mode)
{
    if (mode.empty()) return -1;
    for (int sc = 0; sc < kScaleCount; ++sc)
    {
        const char* m = scaleXmlMode (sc);
        if (! m || mode != m) continue;
        for (int root = 0; root < 12; ++root)
            if (keyFifthsFor (root, sc) == fifths) return keyCode (root, sc);
    }
    return -1;
}

ImportedPart readPart (const XNode& part, const std::map<std::string, std::string>& names,
                       const std::map<std::string, int>& channels, double& tempo)
{
    ImportedPart out;
    out.id = part.attr ("id");
    if (auto it = names.find (out.id); it != names.end()) out.name = it->second;

    double divisions = 1;
    int staves = 1;
    int chromatic = 0, diatonic = 0, octaveChange = 0; // a transposing part: written + this = sounding
    std::vector<RawMeasure> ms;

    auto ticks = [&] (double d) { return (Tick) std::llround (d * (double) PPQ / std::max (1e-9, divisions)); };

    for (const auto& mx : part.kids)
    {
        if (mx.name != "measure") continue;
        ms.emplace_back();
        auto& rm = ms.back();
        rm.implicit = mx.attr ("implicit") == "yes";
        Tick cur = 0;
        RawNote* last = nullptr;
        for (const auto& el : mx.kids)
        {
            if (el.name == "attributes")
            {
                if (auto* d = el.child ("divisions")) divisions = std::max (1e-9, toDouble (d->text, 1));
                if (auto* st = el.child ("staves")) staves = std::max (1, toInt (st->text, 1));
                if (auto* tr = el.child ("transpose"))
                {
                    chromatic = toInt (tr->childText ("chromatic"));
                    diatonic = toInt (tr->childText ("diatonic"));
                    octaveChange = toInt (tr->childText ("octave-change"));
                }
                for (const auto& k : el.kids)
                {
                    if (k.name == "key" && k.child ("fifths"))
                    {
                        int f = toInt (k.childText ("fifths"));
                        // a transposing part's key is written: turn it into the sounding key
                        f += (((chromatic * 7) % 12) + 12 + 6) % 12 - 6;
                        while (f > 7) f -= 12;
                        while (f < -7) f += 12;
                        rm.fifths = f;
                        rm.keyName = keyNameFor (f, k.childText ("mode"));
                    }
                    else if (k.name == "time")
                    {
                        if (auto ts = readTime (k)) rm.time = ts;
                    }
                    else if (k.name == "clef")
                    {
                        const int st = std::max (1, toInt (k.attr ("number"), 1)) - 1;
                        if (cur == 0) rm.clefsAtStart[st] = clefFor (k);
                        else rm.marks.push_back ({ MarkKind::Clef, st, {}, cur, (int) clefFor (k) });
                    }
                }
            }
            else if (el.name == "backup") { cur = std::max<Tick> (0, cur - ticks (toDouble (el.childText ("duration")))); }
            else if (el.name == "forward") { cur += ticks (toDouble (el.childText ("duration"))); }
            else if (el.name == "direction" || el.name == "sound")
            {
                const auto* snd = el.name == "sound" ? &el : el.child ("sound");
                if (snd && tempo <= 0 && ! snd->attr ("tempo").empty()) tempo = toDouble (snd->attr ("tempo"));
                if (el.name == "sound") continue;
                const int st = std::max (1, toInt (el.childText ("staff"), 1)) - 1;
                const std::string voice = el.childText ("voice");
                Tick at = cur;
                if (auto* off = el.child ("offset")) at = std::max<Tick> (0, cur + ticks (toDouble (off->text)));
                for (const auto& dt : el.kids)
                {
                    if (dt.name != "direction-type") continue;
                    for (const auto& k : dt.kids)
                    {
                        if (k.name == "dynamics")
                        {
                            for (const auto& d : k.kids)
                                if (auto dyn = dynamicFor (d.name)) rm.marks.push_back ({ MarkKind::Dynamic, st, voice, at, (int) *dyn });
                        }
                        else if (k.name == "octave-shift")
                        {
                            const std::string type = k.attr ("type");
                            const int size = toInt (k.attr ("size"), 8) >= 15 ? 2 : 1;
                            if (type == "down") rm.marks.push_back ({ MarkKind::OctaveStart, st, voice, at, size });
                            else if (type == "up") rm.marks.push_back ({ MarkKind::OctaveStart, st, voice, at, -size });
                            else if (type == "stop") rm.marks.push_back ({ MarkKind::OctaveStop, st, voice, at, 0 });
                        }
                        else if (k.name == "metronome" && tempo <= 0)
                        {
                            const double pm = toDouble (k.childText ("per-minute"));
                            const int v = valueForType (k.childText ("beat-unit"));
                            if (pm > 0 && v > 0)
                            {
                                double q = pm * (double) baseTicksForValue (v) / PPQ;
                                if (k.child ("beat-unit-dot")) q *= 1.5;
                                tempo = q;
                            }
                        }
                    }
                }
            }
            else if (el.name == "barline")
            {
                const std::string loc = el.attr ("location").empty() ? "right" : el.attr ("location");
                const std::string style = el.childText ("bar-style");
                const auto* rep = el.child ("repeat");
                const auto* end = el.child ("ending");
                if (loc == "left")
                {
                    if (rep && rep->attr ("direction") == "forward") rm.repeatStart = true;
                    if (end && end->attr ("type") == "start")
                    {
                        std::string nums = end->attr ("number");
                        for (size_t p = 0; p < nums.size();)
                        {
                            while (p < nums.size() && ! std::isdigit ((unsigned char) nums[p])) ++p;
                            const int n = toInt (nums.substr (p));
                            if (n >= 1 && n <= 8) rm.endingStart |= 1u << (n - 1);
                            while (p < nums.size() && std::isdigit ((unsigned char) nums[p])) ++p;
                        }
                    }
                }
                else if (loc == "right")
                {
                    if (style == "light-light") rm.barline = Barline::Double;
                    else if (style == "light-heavy") rm.barline = Barline::Final;
                    else if (style == "dashed") rm.barline = Barline::Dashed;
                    else if (style == "dotted") rm.barline = Barline::Dotted;
                    else if (style == "heavy" || style == "heavy-heavy") rm.barline = Barline::Thick;
                    else if (style == "none") rm.barline = Barline::Invisible;
                    if (rep && rep->attr ("direction") == "backward")
                    {
                        rm.repeatEnd = true;
                        rm.barline = Barline::Single;
                        rm.repeatTimes = std::max (2, toInt (rep->attr ("times"), 2));
                    }
                    if (end && (end->attr ("type") == "stop" || end->attr ("type") == "discontinue")) rm.endingStop = true;
                }
            }
            else if (el.name == "note")
            {
                const bool chord = el.child ("chord") != nullptr;
                const bool grace = el.child ("grace") != nullptr;
                const bool cue = el.child ("cue") != nullptr;
                const Tick dur = grace ? 0 : ticks (toDouble (el.childText ("duration")));
                const Tick at = chord && last ? last->at : cur;
                if (! chord) cur = at + dur;
                rm.length = std::max (rm.length, cur);
                if (cue) { last = nullptr; continue; }

                Note n;
                bool isRest = false, measureRest = false;
                if (auto* p = el.child ("pitch"))
                {
                    n.pitch.dia = toInt (p->childText ("octave"), 4) * 7 + stepFor (p->childText ("step"));
                    n.pitch.alter = (int) std::lround (toDouble (p->childText ("alter")));
                }
                else if (auto* u = el.child ("unpitched"))
                    n.pitch.dia = toInt (u->childText ("display-octave"), 4) * 7 + stepFor (u->childText ("display-step"));
                else if (auto* r = el.child ("rest"))
                {
                    isRest = true;
                    measureRest = r->attr ("measure") == "yes";
                }
                if (! isRest && (chromatic != 0 || diatonic != 0 || octaveChange != 0))
                {
                    const int sounding = n.pitch.midi() + chromatic + 12 * octaveChange;
                    n.pitch.dia += diatonic + 7 * octaveChange;
                    n.pitch.alter = 0;
                    n.pitch.alter = std::clamp (sounding - n.pitch.midi(), -2, 2);
                }
                n.pitch.alter = std::clamp (n.pitch.alter, -2, 2);
                for (const auto& k : el.kids)
                    if (k.name == "tie" && k.attr ("type") == "start") n.tieToNext = true;
                if (auto* acc = el.child ("accidental"))
                {
                    n.parentheses = acc->attr ("parentheses") == "yes";
                    if (acc->attr ("cautionary") == "yes" || acc->attr ("editorial") == "yes" || n.parentheses)
                        n.accidental = AccidentalMode::Force;
                }

                if (chord && last && ! last->rest && ! isRest)
                {
                    if (last->notes.empty() || std::none_of (last->notes.begin(), last->notes.end(), [&] (const Note& o) { return o.pitch.dia == n.pitch.dia; }))
                        last->notes.push_back (n);
                    continue;
                }

                RawNote rn;
                rn.staff = std::max (1, toInt (el.childText ("staff"), 1)) - 1;
                rn.voice = el.childText ("voice");
                if (rn.voice.empty()) rn.voice = "1";
                rn.at = at;
                rn.dur = dur;
                rn.value = valueForType (el.childText ("type"));
                for (const auto& k : el.kids)
                    if (k.name == "dot") ++rn.dots;
                rn.dots = std::min (rn.dots, 2);
                if (auto* tm = el.child ("time-modification"))
                    rn.tuplet = { toInt (tm->childText ("actual-notes")), toInt (tm->childText ("normal-notes")) };
                rn.rest = isRest;
                rn.measureRest = measureRest;
                rn.hidden = el.attr ("print-object") == "no";
                rn.grace = grace;
                rn.graceSlash = grace && el.child ("grace")->attr ("slash") == "yes";
                if (! isRest) rn.notes.push_back (n);
                if (! el.attr ("dynamics").empty())
                    rn.velocity = std::clamp ((int) std::lround (toDouble (el.attr ("dynamics")) * 90.0 / 100.0), 1, 127);
                for (const auto& nt : el.kids)
                {
                    if (nt.name != "notations") continue;
                    for (const auto& k : nt.kids)
                    {
                        if (k.name == "slur")
                        {
                            if (k.attr ("type") == "start") rn.slurStart = true;
                            else if (k.attr ("type") == "stop") rn.slurEnd = true;
                        }
                        else if (k.name == "tuplet" && k.attr ("type") == "start") rn.tupletStart = true;
                        else if (k.name == "articulations")
                            for (const auto& a : k.kids)
                            {
                                if (a.name == "accent" || a.name == "strong-accent") rn.accent = true;
                                else if (a.name == "staccato" || a.name == "staccatissimo" || a.name == "spiccato") rn.staccato = true;
                                else if (a.name == "tenuto") rn.tenuto = true;
                                else if (a.name == "detached-legato") rn.staccato = rn.tenuto = true;
                            }
                    }
                }
                rm.notes.push_back (std::move (rn));
                last = &rm.notes.back();
            }
        }
    }

    // ---- build the score
    const int nStaves = std::clamp (staves, 1, 2);
    Score s = Score::makeEmpty ((int) std::max<size_t> (1, ms.size()), nStaves == 2);
    s.title = out.name;
    if (auto it = channels.find (out.id); it != channels.end())
        for (auto& st : s.staves) st.midiChannel = std::clamp (it->second, 1, 16);
    if (ms.empty()) { out.score = std::move (s); return out; }

    // opening meter, key and clefs; changes after that
    TimeSig meter = ms[0].time.value_or (TimeSig {});
    s.timeSig = meter;
    s.keyFifths = ms[0].fifths.value_or (0);
    s.keyName = ms[0].fifths ? ms[0].keyName : -1;
    for (int st = 0; st < nStaves; ++st)
        if (auto it = ms[0].clefsAtStart.find (st); it != ms[0].clefsAtStart.end()) s.staves[(size_t) st].clef = it->second;
    unsigned openEnding = 0;
    for (size_t m = 0; m < ms.size(); ++m)
    {
        auto& info = s.measures[m];
        const auto& rm = ms[m];
        if (m > 0)
        {
            if (rm.time && *rm.time != s.timeSigAt ((int) m)) info.timeSig = rm.time;
            if (rm.fifths && (*rm.fifths != s.keyAt ((int) m) || rm.keyName != s.keyNameAt ((int) m)))
            {
                info.keyFifths = rm.fifths;
                info.keyName = rm.keyName;
            }
            for (const auto& [st, clef] : rm.clefsAtStart)
                if (st < nStaves && clef != s.clefAt (st, (int) m)) s.staves[(size_t) st].measures[m].clefChange = clef;
        }
        info.barline = rm.barline;
        info.repeatStart = rm.repeatStart;
        info.repeatEnd = rm.repeatEnd;
        info.repeatTimes = rm.repeatTimes;
        if (rm.endingStart) openEnding = rm.endingStart;
        info.endingMask = openEnding;
        if (rm.endingStop) openEnding = 0;
    }
    // a short first measure is a pickup
    if (ms.size() > 1 && ms[0].length > 0 && ms[0].length < s.measureCapacity (0)) s.measures[0].pickupLength = ms[0].length;

    // voices → layers, per staff, in the order they first appear
    std::vector<std::map<std::string, int>> layerOf ((size_t) nStaves);
    for (const auto& rm : ms)
        for (const auto& rn : rm.notes)
            if (rn.staff < nStaves)
            {
                auto& lm = layerOf[(size_t) rn.staff];
                if (! lm.count (rn.voice) && (int) lm.size() < kLayers) { const int l = (int) lm.size(); lm[rn.voice] = l; }
            }
    auto layerFor = [&] (int st, const std::string& voice) {
        if (st < 0 || st >= nStaves) return -1;
        auto& lm = layerOf[(size_t) st];
        if (auto it = lm.find (voice); it != lm.end()) return it->second;
        return voice.empty() ? 0 : -1;
    };

    const Tick tiny = baseTicksForValue (1) / 2;
    for (size_t m = 0; m < ms.size(); ++m)
    {
        const TimeSig ts = s.timeSigAt ((int) m);
        const Tick cap = s.measureCapacity ((int) m);
        std::vector<RawNote> notes = ms[m].notes;
        std::stable_sort (notes.begin(), notes.end(), [] (const RawNote& a, const RawNote& b) { return a.at < b.at; });
        for (int st = 0; st < nStaves; ++st)
            for (int l = 0; l < kLayers; ++l)
            {
                auto& es = s.staves[(size_t) st].measures[m].layers[(size_t) l];
                Tick pos = 0;
                bool any = false;
                auto rests = [&] (Tick from, Tick len, bool hidden) {
                    for (const auto& [v, d] : beatValues (from, len, ts))
                    {
                        Entry e;
                        e.rest = true;
                        e.value = v;
                        e.dots = d;
                        e.hidden = hidden;
                        es.push_back (e);
                    }
                };
                const RawNote* prevTuplet = nullptr;
                for (const auto& rn : notes)
                {
                    if (rn.staff != st || layerFor (rn.staff, rn.voice) != l) continue;
                    if (rn.at + tiny < pos && ! rn.grace) continue; // overlaps what is already there
                    if (rn.at > pos + tiny) rests (pos, rn.at - pos, l > 0);
                    pos = std::max (pos, rn.at);
                    any = true;
                    if (rn.measureRest)
                    {
                        if (es.empty() && l == 0) { pos = cap; continue; }
                        rests (pos, std::max<Tick> (0, rn.dur), rn.hidden);
                        pos += rn.dur;
                        continue;
                    }

                    Entry e;
                    e.rest = rn.rest;
                    e.notes = rn.notes;
                    e.hidden = rn.hidden;
                    e.grace = rn.grace;
                    e.graceSlash = rn.graceSlash;
                    e.staccato = rn.staccato;
                    e.tenuto = rn.tenuto;
                    e.accent = rn.accent;
                    e.slurStart = rn.slurStart;
                    e.slurEnd = rn.slurEnd;
                    e.velocity = rn.velocity;
                    e.value = rn.value > 0 ? rn.value : 5;
                    e.dots = rn.dots;
                    if (rn.tuplet.active() && rn.tuplet.actual != rn.tuplet.normal)
                    {
                        e.tuplet = rn.tuplet;
                        e.tupletStart = rn.tupletStart || ! prevTuplet || prevTuplet->tuplet.actual != rn.tuplet.actual
                                        || prevTuplet->tuplet.normal != rn.tuplet.normal;
                    }
                    prevTuplet = e.tuplet.active() ? &rn : nullptr;
                    if (rn.grace)
                    {
                        if (rn.value <= 0) e.value = 4;
                        e.sortNotes();
                        es.push_back (e);
                        continue;
                    }
                    // no written value, or one that doesn't match the length: write the length out in tied values
                    const Tick want = rn.dur;
                    if (want > 0 && (rn.value <= 0 || std::llabs (e.duration() - want) > tiny))
                    {
                        const auto pieces = beatValues (pos, want, ts);
                        for (size_t k = 0; k < pieces.size(); ++k)
                        {
                            Entry p = e;
                            p.value = pieces[k].first;
                            p.dots = pieces[k].second;
                            p.tuplet = {};
                            p.tupletStart = false;
                            if (k > 0) { p.slurStart = false; p.dynamic.reset(); }
                            if (k + 1 < pieces.size())
                            {
                                p.slurEnd = false;
                                for (auto& n : p.notes) n.tieToNext = true;
                            }
                            p.sortNotes();
                            es.push_back (p);
                        }
                        pos += want;
                        continue;
                    }
                    e.sortNotes();
                    es.push_back (e);
                    pos += want > 0 ? want : e.duration();
                }
                if (! any) continue;
                // the main layer is filled to the barline; a layer that is only hidden rests is dropped
                if (l == 0 && pos > 0 && pos + tiny < cap) rests (pos, cap - pos, false);
                if (l > 0 && std::all_of (es.begin(), es.end(), [] (const Entry& e) { return e.rest && e.hidden; })) es.clear();
            }
    }

    // ---- marks: dynamics, octave lines, clef changes
    auto entryAt = [&] (int st, int l, int m, Tick at, bool before) -> Entry* {
        auto& es = s.staves[(size_t) st].measures[(size_t) m].layers[(size_t) l];
        Entry* pick = nullptr;
        Tick on = 0;
        for (auto& e : es)
        {
            if (before) { if (on < at && ! e.grace) pick = &e; }
            else if (on >= at && ! e.grace) return &e;
            on += e.duration();
        }
        return pick;
    };
    for (size_t m = 0; m < ms.size(); ++m)
        for (const auto& mk : ms[m].marks)
        {
            if (mk.staff >= nStaves) continue;
            int l = mk.voice.empty() ? 0 : layerFor (mk.staff, mk.voice);
            if (l < 0) l = 0;
            if (mk.kind == MarkKind::OctaveStop)
            {
                Entry* e = nullptr;
                for (int mm = (int) m; mm >= 0 && ! e; --mm)
                    e = entryAt (mk.staff, l, mm, mm == (int) m ? mk.at : PPQ * 1000, true);
                if (e) e->octaveEnd = true;
                continue;
            }
            Entry* e = nullptr;
            for (size_t mm = m; mm < ms.size() && ! e; ++mm)
                e = entryAt (mk.staff, l, (int) mm, mm == m ? mk.at : 0, false);
            if (mk.kind == MarkKind::Clef)
            {
                if (e) e->clefBefore = (Clef) mk.value;
                else if (m + 1 < ms.size()) s.staves[(size_t) mk.staff].measures[m + 1].clefChange = (Clef) mk.value;
                continue;
            }
            if (! e) continue;
            if (mk.kind == MarkKind::Dynamic) e->dynamic = (Dynamic) mk.value;
            else if (mk.kind == MarkKind::OctaveStart) e->octaveStart = mk.value;
        }

    out.score = std::move (s);
    return out;
}
} // namespace

std::string musicXmlRootFile (const std::string& containerXml)
{
    XmlReader r { containerXml, 0, {} };
    r.skipMisc();
    XNode root;
    if (! r.element (root)) return {};
    if (const auto* rfs = root.child ("rootfiles"))
        for (const auto& rf : rfs->kids)
            if (rf.name == "rootfile" && ! rf.attr ("full-path").empty()) return rf.attr ("full-path");
    return {};
}

MusicXmlFile fromMusicXml (const std::string& xml)
{
    MusicXmlFile f;
    XmlReader r { xml, 0, {} };
    r.skipMisc();
    XNode root;
    if (! r.element (root)) { f.error = "This file isn't readable XML (" + r.error + ")."; return f; }
    if (root.name == "score-timewise") { f.error = "This MusicXML file is written measure by measure (timewise). Export it part by part instead."; return f; }
    if (root.name != "score-partwise") { f.error = "This isn't a MusicXML score."; return f; }

    if (auto* w = root.child ("work")) f.title = w->childText ("work-title");
    if (f.title.empty()) f.title = root.childText ("movement-title");

    std::map<std::string, std::string> names;
    std::map<std::string, int> channels;
    if (auto* pl = root.child ("part-list"))
        for (const auto& sp : pl->kids)
        {
            if (sp.name != "score-part") continue;
            const std::string id = sp.attr ("id");
            std::string name = sp.childText ("part-name");
            if (name.empty()) name = sp.childText ("part-abbreviation");
            names[id] = name.empty() ? id : name;
            if (auto* mi = sp.child ("midi-instrument"))
                if (auto* ch = mi->child ("midi-channel")) channels[id] = toInt (ch->text, 1);
        }
    for (const auto& p : root.kids)
        if (p.name == "part") f.parts.push_back (readPart (p, names, channels, f.tempo));
    if (f.parts.empty()) f.error = "This MusicXML file has no parts.";
    return f;
}

} // namespace staffpaper
