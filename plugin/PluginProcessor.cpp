#include "PluginProcessor.h"
#include "NumberedColours.h"
#include <limits>

#include "PluginEditor.h"

#include <cmath>

using namespace staffpaper;

StaffPaperProcessor::StaffPaperProcessor()
    : AudioProcessor (BusesProperties())
{
    project = Project::makeDefault();
    // the standalone app has no track: a name can be given for trying the score with several copies
    if (juce::JUCEApplicationBase::isStandaloneApp())
        trackName = juce::SystemStats::getEnvironmentVariable ("STAFFPAPER_TRACK", {});
    scoreUid = bus.uid();
    scoreRank = bus.sharedRank();
    reloadKeyMap();
    projectChanged();
    startTimerHz (15);
}

StaffPaperProcessor::~StaffPaperProcessor()
{
    stopTimer();
}

// ---------------------------------------------------------------- the clip board (message thread)

void StaffPaperProcessor::allCommand (bool play)
{
    // a newer command than any instance has given, so every instance follows it
    uint32_t newest = transportGen;
    for (const auto& p : bus.peers()) newest = std::max (newest, p.status.transportGen);
    transportGen = newest + 1;
    genAdopted = true;
    allPlaying = play;
    // nothing plays yet: every track starts together, a moment from now (so every window hears of it in time);
    // something plays: each track starts at the next step of the clock
    allPlayAtMs = play && ! anythingPlays() ? ClipBus::clockMs() + 150.0 : -1.0;
    applyAll (play, allPlayAtMs);
}

bool StaffPaperProcessor::anythingPlays() const
{
    if (hostRunning.load() || ownPlaying.load()) return true;
    for (const auto& p : bus.peers())
        if (p.status.running) return true;
    return false;
}

void StaffPaperProcessor::applyAll (bool play, double atMs)
{
    if (! project.followHostTempo)
    {
        if (play)
        {
            // from where the playhead is
            if (! ownPlaying.load()) startOwn (atMs);
        }
        else
        {
            // All stop pressed while already stopped: back to the start
            if (! ownPlaying.load()) ownRewind();
            stopOwnAlone();
        }
    }
    else if (play)
        launchClip (project.selectedClip, true); // synced: cued until Bitwig plays
    else
        stopClips();
}

// a linked clip launch travels to the other instance as a seek below this
constexpr double kLaunchMail = -1000.0;

void StaffPaperProcessor::launchLinked (int index, bool start)
{
    if (index < 0 || index >= (int) project.clips.size()) return;
    for (const auto& l : project.clips[(size_t) index].links)
        if (l.track != scoreUid && l.clip != 0)
            bus.requestSeek (l.track, kLaunchMail - ((double) l.clip * 4.0 + (start ? 1.0 : 0.0)));
}

void StaffPaperProcessor::timerCallback()
{
    // test aid (Linux test machine without an audio device): drive the audio callback from here
    if (std::getenv ("FKYPR_FAKE_AUDIO") != nullptr)
    {
        juce::AudioBuffer<float> buf (2, (int) (sampleRate / 15.0));
        buf.clear();
        juce::MidiBuffer m;
        processBlock (buf, m);
    }
    // someone may have moved our staff in the score
    const auto shared = bus.sharedRank();
    if (shared != scoreRank)
    {
        scoreRank = shared;
        cacheState();
        if (onScoreOrder) onScoreOrder();
    }

    // our numbered colour: a new instance goes three on from the newest one; two instances never share one
    // (if they do, e.g. a duplicated track, the newer one moves on)
    {
        const auto others = bus.peers();
        auto takenByOlder = [&] (int n) {
            for (const auto& p : others)
                if (NumberedColours::numberOf (p.status.colour) == n
                    && (p.rank < scoreRank || (p.rank == scoreRank && p.uid < bus.uid())))
                    return true;
            return false;
        };
        auto takenByAny = [&] (int n) {
            for (const auto& p : others)
                if (NumberedColours::numberOf (p.status.colour) == n) return true;
            return false;
        };
        if (project.colourNumber < 1)
        {
            int newest = 0;
            int64_t newestRank = std::numeric_limits<int64_t>::min();
            for (const auto& p : others)
                if (const int n = NumberedColours::numberOf (p.status.colour); n > 0 && p.rank >= newestRank) { newest = n; newestRank = p.rank; }
            project.colourNumber = NumberedColours::forNewInstance (newest, takenByAny);
            colourChanged = true;
        }
        else if (takenByOlder (project.colourNumber))
        {
            project.colourNumber = NumberedColours::forNewInstance (project.colourNumber - 3, takenByAny);
            colourChanged = true;
        }
        if (colourChanged) { cacheState(); projectDirty = true; }
    }

    // All play / All stop from any window reaches every instance; seeks and linked launches from other windows
    const bool synced = project.followHostTempo;
    for (const auto& p : bus.peers())
        if (p.status.transportGen > transportGen)
        {
            transportGen = p.status.transportGen;
            allPlaying = p.status.transportPlaying;
            allPlayAtMs = p.status.allPlayAtMs;
            // a newly opened instance doesn't act on a command given before it was there
            if (genAdopted) applyAll (allPlaying, allPlayAtMs);
        }
    genAdopted = true;
    {
        // the clock of the unsynced tracks that play: the one that started first
        double origin = -1;
        for (const auto& p : bus.peers())
            if (p.status.running && ! p.status.synced && p.status.clockOriginMs >= 0)
                origin = origin < 0 ? p.status.clockOriginMs : std::min (origin, p.status.clockOriginMs);
        sharedOriginMs.store (origin);
    }
    if (double t; bus.takeSeek (t))
    {
        if (t <= kLaunchMail)
        {
            // one of our clips launched from another window, or by a clip linked to it there
            // (a linked launch is not passed on, so links never go round in a circle)
            const auto code = (uint64_t) std::llround (kLaunchMail - t);
            const int index = project.indexOfId ((uint32_t) (code / 4));
            if (index >= 0) launchClip (index, (code & 1) != 0, (code & 2) != 0);
        }
        else if (t == ClipBus::kStopClips) stopClips();
        else if (t == ClipBus::kCancelCue) cancelCue();
        else if (t == ClipBus::kBackToSong) returnToSong();
        else if (t <= ClipBus::kSetSync + 0.5 && t >= ClipBus::kSetSync - 1.5)
        {
            // another window turned this track's sync on or off
            project.followHostTempo = std::lround (ClipBus::kSetSync - t) == 1;
            if (project.followHostTempo) { stopOwnAlone(); project.followTrack = 0; } // Bitwig leads it now
            projectChanged();
            syncChanged.store (true);
        }
        else if (t <= ClipBus::kSetSelection + 0.5 && t >= ClipBus::kSetSelection - 19.5)
        {
            // another window picked this track's selection colour
            project.selectNumber = (int) std::lround (ClipBus::kSetSelection - t);
            colourChanged = true;
            projectChanged();
        }
        else if (t <= ClipBus::kSetPlayheadColour + 0.5 && t >= ClipBus::kSetPlayheadColour - 19.5)
        {
            // another window picked this track's playhead colour
            project.playheadNumber = (int) std::lround (ClipBus::kSetPlayheadColour - t);
            projectChanged();
        }
        else if (t <= ClipBus::kSetLoopColour + 0.5 && t >= ClipBus::kSetLoopColour - 19.5)
        {
            // another window picked this track's loop bracket colour
            project.loopNumber = (int) std::lround (ClipBus::kSetLoopColour - t);
            projectChanged();
        }
        else if (t <= ClipBus::kSetColour - 0.5 && t >= ClipBus::kSetColour - 19.5)
        {
            // another window picked this track's colour
            project.colourNumber = (int) std::lround (ClipBus::kSetColour - t);
            colourChanged = true;
            projectChanged();
        }
        else if (synced) {}
        else if (t == ClipBus::kToggleAlone) togglePlayAlone();
        else if (t >= 0) seekTo (t);
    }

    // following another track: its tempo, and it starts and stops this one (the time signature stays our own)
    if (project.followTrack != 0)
    {
        for (const auto& p : bus.peers())
            if (p.uid == project.followTrack)
            {
                if (project.followHostTempo) { project.followHostTempo = false; projectChanged(); syncChanged.store (true); }
                if (std::abs (ownTempo.load() - p.status.bpm) > 0.001) ownTempo.store (juce::jlimit (20.0, 400.0, p.status.bpm));
                const bool running = p.status.running;
                if (running && ! leaderWasRunning && ! ownPlaying.load())
                {
                    // just started: with it, from our playhead, caught up to when it began
                    const double since = ClipBus::clockMs() - p.status.runStartMs;
                    startOwn (p.status.runStartMs >= 0 && since < 1000.0 ? p.status.runStartMs : -1.0);
                }
                else if (! running && leaderWasRunning && ownPlaying.load())
                    stopOwnAlone();
                leaderWasRunning = running;
            }
    }

    // follow Bitwig's time signature (independently of the tempo sync), also while the window is closed;
    // a clip with music in it keeps its own (its measures would come out too short or too full)
    if (project.followHostMeter && hostHasMeter.load())
    {
        const staffpaper::TimeSig host { hostNum.load(), hostDen.load() };
        bool changed = false;
        for (auto& c : project.clips)
            if (c.score.timeSig != host && ! hasWrittenNotes (c.score))
            {
                c.score.timeSig = host;
                // rests filled in for the old meter go: the measures start empty in the new one
                for (auto& st : c.score.staves)
                    for (auto& m : st.measures)
                        for (auto& layer : m.layers) layer.clear();
                changed = true;
            }
        if (changed)
        {
            projectChanged();
            meterChanged.store (true);
        }
    }

    // notes typed on our staff in another window sound here, on our instrument
    if (std::vector<int> notes; true)
        if (int ch = 1; bus.takeAudition (notes, ch)) audition (notes, ch); // that window's own hear settings decided

    ClipBus::Status st;
    st.trackName = trackName; // empty: each window names it "Track n" by track order
    st.colour = NumberedColours::colour (project.colourNumber).getARGB();
    const double tick = playheadTick.load();
    st.playClip = tick >= 0 || playheadTickStopped.load() >= 0 ? playheadClip.load() : -1;
    st.playTick = tick;
    st.playTickStopped = playheadTickStopped.load();
    st.synced = synced;
    st.transportGen = transportGen;
    st.transportPlaying = allPlaying;
    st.launchedClip = playingClip.load();
    st.queuedClip = queuedClip.load();
    st.running = hostPlaying.load();
    st.clockOriginMs = synced ? -1.0 : clockOriginMs.load();
    st.allPlayAtMs = allPlayAtMs;
    st.ownTempo = ownTempo.load();
    st.bpm = hostTempo.load();
    st.runStartMs = runStartMs.load();
    bus.publishStatus (st);

    // an edit another window made to one of our clips
    int clip = -1;
    std::string text;
    if (bus.peekEdit (clip, text) && clip == kNewClipMail)
    {
        // a whole clip sent from another window: "loop colour", the name, then the score
        staffpaper::Clip c;
        const auto nl1 = text.find ('\n');
        const auto nl2 = nl1 == std::string::npos ? std::string::npos : text.find ('\n', nl1 + 1);
        bool ok = nl2 != std::string::npos;
        if (ok)
        {
            unsigned long colour = 0;
            int mode = 1;
            int passes = c.custom.passes, way = 0;
            std::sscanf (text.substr (0, nl1).c_str(), "%d %lu %d %d", &mode, &colour, &passes, &way);
            c.custom.passes = juce::jlimit (0, staffpaper::kMaxPasses, passes); // (where it goes stays behind: those are the other track's clips)
            c.custom.direction = (staffpaper::PlayDirection) juce::jlimit (0, (int) staffpaper::PlayDirection::Count - 1, way);
            c.mode = (staffpaper::PlayMode) juce::jlimit (0, (int) staffpaper::PlayMode::Count - 1, mode);
            c.colour = (uint32_t) colour;
            c.name = text.substr (nl1 + 1, nl2 - nl1 - 1);
            ok = staffpaper::scoreFromText (text.substr (nl2 + 1), c.score);
        }
        if (ok)
        {
            project.clips.push_back (std::move (c));
            projectChanged();
            publishProject();
        }
        bus.finishEdit();
        if (ok && onClipReceived) onClipReceived();
    }
    else if (bus.peekEdit (clip, text) && clip == kClipsMail)
    {
        // our clip list, changed in another window: take its clips, song clip and launch quantize
        staffpaper::Project p;
        const bool ok = staffpaper::Project::fromText (text, p);
        if (ok)
        {
            // what plays and what shows follow their clip (by id) to its new place
            const int playing = playingClip.load();
            const uint32_t playingId = playing >= 0 && playing < (int) project.clips.size() ? project.clips[(size_t) playing].id : 0;
            const uint32_t shownId = project.current().id;
            project.clips = std::move (p.clips);
            project.songClip = p.songClip;
            project.quantize = p.quantize;
            const int shown = project.indexOfId (shownId);
            project.selectedClip = shown >= 0 ? shown : std::clamp (project.selectedClip, 0, (int) project.clips.size() - 1);
            if (playingId != 0)
            {
                const int now = project.indexOfId (playingId);
                if (now < 0) stopClips();
                else if (now != playing) clipMoved (playing, now);
            }
            projectChanged();
            publishProject();
        }
        bus.finishEdit();
        if (ok && onClipReceived) onClipReceived();
    }
    else if (bus.peekEdit (clip, text) && clip == kSettingsMail)
    {
        // our settings, changed in another window
        if (TrackSettings t; t.fromText (text))
        {
            applySettings (t);
            syncChanged.store (true); // the window shows them
        }
        bus.finishEdit();
    }
    else if (bus.peekEdit (clip, text))
    {
        staffpaper::Score s;
        const bool ok = clip >= 0 && clip < (int) project.clips.size() && staffpaper::scoreFromText (text, s);
        if (ok)
        {
            project.clips[(size_t) clip].score = std::move (s);
            projectChanged();
        }
        if (projectDirty) publishProject();
        bus.finishEdit(); // after publishing, so the sender never sees the older text as new
        if (ok && onRemoteEdit) onRemoteEdit (clip);
    }
    // clips on their way to other windows, one per mailbox at a time
    while (! outbox.empty())
    {
        const auto& o = outbox.front();
        bool alive = false;
        for (const auto& p : bus.peers()) alive = alive || p.uid == o.uid;
        if (alive && ! bus.sendEdit (o.uid, o.code, o.text)) break; // its mailbox is busy: next tick
        outbox.pop_front();
    }
    if (projectDirty) publishProject();
}

void StaffPaperProcessor::sendClipList (uint64_t toUid, const staffpaper::Project& changed)
{
    // only the newest list for a track is worth sending
    for (auto it = outbox.begin(); it != outbox.end();)
        it = (it->uid == toUid && it->code == kClipsMail) ? outbox.erase (it) : std::next (it);
    outbox.push_back ({ toUid, kClipsMail, changed.toText() });
}

std::string TrackSettings::toText() const
{
    char buf[160];
    std::snprintf (buf, sizeof buf, "%.3f %d %d %d %d %d %.3f %llu", tempo, (int) cueOnly, (int) followMeter, (int) midiThru,
                   (int) audition, (int) auditionMove, offsetBars, (unsigned long long) follow);
    return buf;
}

bool TrackSettings::fromText (const std::string& text)
{
    int c = 0, m = 0, t = 0, a = 0, am = 0;
    double bpm = 0, off = 0;
    unsigned long long f = 0;
    if (std::sscanf (text.c_str(), "%lf %d %d %d %d %d %lf %llu", &bpm, &c, &m, &t, &a, &am, &off, &f) < 7) return false;
    follow = (uint64_t) f;
    tempo = juce::jlimit (20.0, 400.0, bpm);
    cueOnly = c != 0;
    followMeter = m != 0;
    midiThru = t != 0;
    audition = a != 0;
    auditionMove = am != 0;
    offsetBars = std::max (0.0, off);
    return true;
}

TrackSettings StaffPaperProcessor::settings() const
{
    TrackSettings t;
    t.tempo = ownTempo.load();
    t.cueOnly = project.cueOnly;
    t.followMeter = project.followHostMeter;
    t.midiThru = project.midiThru;
    t.audition = project.audition;
    t.auditionMove = project.auditionMove;
    t.offsetBars = project.offsetBars;
    t.follow = project.followTrack;
    return t;
}

void StaffPaperProcessor::applySettings (const TrackSettings& t)
{
    ownTempo.store (t.tempo);
    project.cueOnly = t.cueOnly;
    project.followHostMeter = t.followMeter;
    project.midiThru = t.midiThru;
    project.audition = t.audition;
    project.auditionMove = t.auditionMove;
    project.offsetBars = t.offsetBars;
    if (t.follow != project.followTrack)
    {
        project.followTrack = t.follow;
        leaderWasRunning = false;
        if (t.follow != 0) project.followHostTempo = false; // a follower runs on its own transport
        syncChanged.store (true);
    }
    projectChanged();
}

void StaffPaperProcessor::sendSettings (uint64_t toUid, const TrackSettings& t)
{
    // only the newest settings for a track are worth sending
    for (auto it = outbox.begin(); it != outbox.end();)
        it = (it->uid == toUid && it->code == kSettingsMail) ? outbox.erase (it) : std::next (it);
    outbox.push_back ({ toUid, kSettingsMail, t.toText() });
}

void StaffPaperProcessor::launchOther (uint64_t uid, uint32_t clipId, bool start)
{
    if (clipId == 0) return;
    // as if pressed in its own window: its links start with it
    bus.requestSeek (uid, kLaunchMail - ((double) clipId * 4.0 + (start ? 1.0 : 0.0) + 2.0));
}

void StaffPaperProcessor::sendClip (uint64_t toUid, const staffpaper::Clip& c)
{
    std::string name = c.name;
    for (auto& ch : name) if (ch == '\n' || ch == '\r') ch = ' ';
    outbox.push_back ({ toUid, kNewClipMail, std::to_string ((int) c.mode) + " " + std::to_string ((unsigned long) c.colour) + " " + std::to_string (c.custom.passes) + " "
                             + std::to_string ((int) c.custom.direction) + "\n" + name + "\n"
                                   + staffpaper::scoreToText (c.score) });
}

void StaffPaperProcessor::publishProject()
{
    projectDirty = false;
    bus.publishProject (project.toText());
}

void StaffPaperProcessor::moveStaff (uint64_t uid, int64_t rank)
{
    bus.setRank (uid, rank);
    if (uid == scoreUid)
    {
        scoreRank = rank;
        cacheState();
    }
}

void StaffPaperProcessor::setStaffHidden (uint64_t uid, bool hidden)
{
    if (hidden) hiddenStaves.insert (uid);
    else hiddenStaves.erase (uid);
    cacheState();
}

// ---------------------------------------------------------------- message thread

juce::File StaffPaperProcessor::keyMapFile() const
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile (PLUGIN_DISPLAY_NAME)
        .getChildFile ("keymap.txt");
}

void StaffPaperProcessor::reloadKeyMap()
{
    keyMap = KeyMap::defaults();
    keyMapProblems.clear();
    const auto f = keyMapFile();
    if (f.existsAsFile())
    {
        // the user's file overrides individual keys of the defaults
        const auto problems = keyMap.load (f.loadFileAsString().toStdString());
        for (const auto& p : problems) keyMapProblems << p << "\n";
    }
}

void StaffPaperProcessor::projectChanged()
{
    project.fixIds(); // new, copied and imported clips get their own id
    auto set = std::make_unique<PlaySet>();
    for (size_t i = 0; i < project.clips.size(); ++i)
    {
        const auto& c = project.clips[i];
        const auto forward = buildSequence (c.score);
        set->sequences.push_back (playSequence (c.score));
        set->lengthBeats.push_back ((double) set->sequences.back().length / (double) PPQ);
        const double passBeats = (double) forward.length / (double) PPQ;
        set->loop.push_back (c.loops() || c.mode == PlayMode::Custom);
        set->passBeats.push_back (passBeats);
        set->plays.push_back (c.loops() ? 0.0 : c.mode == PlayMode::Custom ? passBeats * c.passes() : set->lengthBeats.back());
        set->direction.push_back (c.score.direction);
        std::vector<PlaySet::Bracket> brackets;
        for (auto& pb : playBrackets (c.score))
        {
            PlaySet::Bracket b;
            b.start = (double) pb.start / (double) PPQ;
            b.end = (double) pb.end / (double) PPQ;
            b.passes = pb.passes;
            b.direction = pb.direction;
            b.reversed = std::move (pb.against);
            b.id = pb.id;
            for (auto t : pb.goTo) b.goTo.push_back (t >= 0 ? (double) t / (double) PPQ : t == PlayBracket::kStop ? -2.0 : -1.0);
            brackets.push_back (std::move (b));
        }
        set->brackets.push_back (std::move (brackets));
        set->forwardBeats.push_back (c.score.direction == PlayDirection::Backwards ? 0.0 : (double) forward.length / (double) PPQ);
        std::vector<int> go;
        if (c.goesOn())
            for (int pass = 0; pass < std::max (1, (int) c.goToList().size()); ++pass)
                go.push_back (project.nextAfter ((int) i, pass));
        set->goTo.push_back (std::move (go));
    }
    set->songClip = project.songClip;
    set->selectedClip = project.selectedClip;
    set->cueOnly = project.cueOnly;
    set->offsetBars = project.offsetBars;
    set->sync = project.followHostTempo;
    midiThru.store (project.midiThru);

    PlaySet* raw = set.get();
    keepAlive[keepIndex] = std::move (set); // the set that was here is 16 edits old
    keepIndex = (keepIndex + 1) % keepAlive.size();
    current.store (raw, std::memory_order_release);

    projectDirty = true;
    cacheState();
}

void StaffPaperProcessor::cacheState()
{
    juce::XmlElement xml ("StaffPaper");
    xml.setAttribute ("version", 1);
    xml.setAttribute ("dark", darkMode);
    xml.setAttribute ("tool", tool);
    xml.setAttribute ("grid", grid);
    xml.setAttribute ("overflow", overflow);
    xml.setAttribute ("delete", deleteMode);
    xml.setAttribute ("lengthMode", lengthMode);
    xml.setAttribute ("zoom", zoom);
    xml.setAttribute ("spacing", noteSpacing);
    xml.setAttribute ("tempo", ownTempo.load());
    xml.setAttribute ("uid", juce::String::toHexString ((juce::int64) scoreUid));
    xml.setAttribute ("rank", juce::String (scoreRank));
    juce::StringArray hidden;
    for (auto h : hiddenStaves) hidden.add (juce::String::toHexString ((juce::int64) h));
    xml.setAttribute ("hidden", hidden.joinIntoString (","));
    juce::StringArray order;
    for (auto k : staffOrder) order.add (juce::String::toHexString ((juce::int64) k));
    xml.setAttribute ("order", order.joinIntoString (","));
    xml.createNewChildElement ("project")->addTextElement (juce::String (project.toText()));
    const juce::ScopedLock sl (stateLock);
    cachedState = xml.toString();
}

void StaffPaperProcessor::launchClip (int index, bool start, bool withLinks)
{
    launchStart.store (start);
    launchRequest.store (index);
    if (withLinks) launchLinked (index, start);
}
void StaffPaperProcessor::stopClips() { launchRequest.store (-1); }
void StaffPaperProcessor::returnToSong() { launchRequest.store (-2); }

std::vector<int> StaffPaperProcessor::heldNotes() const
{
    std::vector<int> notes;
    for (int w = 0; w < 4; ++w)
    {
        const uint32_t bits = held[(size_t) w].load();
        for (int b = 0; b < 32; ++b)
            if (bits & (1u << b)) notes.push_back (w * 32 + b);
    }
    return notes;
}

void StaffPaperProcessor::audition (const std::vector<int>& notes, int channel)
{
    for (int n : notes)
    {
        const auto scope = auditionFifo.write (1);
        if (scope.blockSize1 > 0) auditionQueue[(size_t) scope.startIndex1] = { n, channel };
        else if (scope.blockSize2 > 0) auditionQueue[(size_t) scope.startIndex2] = { n, channel };
    }
}

void StaffPaperProcessor::updateTrackProperties (const TrackProperties& props)
{
    const auto name = props.name.value_or (juce::String());
    juce::MessageManager::callAsync ([this, name] {
        trackName = name;
        if (onTrackInfo) onTrackInfo();
    });
}

// ---------------------------------------------------------------- state

void StaffPaperProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::String text;
    {
        const juce::ScopedLock sl (stateLock);
        text = cachedState;
    }
    if (auto xml = juce::parseXML (text))
        copyXmlToBinary (*xml, dest);
}

void StaffPaperProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (! xml) return;
    const auto text = xml->toString();
    if (juce::MessageManager::getInstance()->isThisTheMessageThread())
        applyState (text);
    else
        juce::MessageManager::callAsync ([this, text] { applyState (text); });
}

void StaffPaperProcessor::applyState (const juce::String& text)
{
    auto xml = juce::parseXML (text);
    if (! xml || ! xml->hasTagName ("StaffPaper")) return;
    Project p;
    std::string err;
    if (auto* pe = xml->getChildByName ("project"))
        if (! Project::fromText (pe->getAllSubText().toStdString(), p, &err)) return;
    darkMode = xml->getBoolAttribute ("dark", true);
    // saved settings are checked once, here, so the rest of the plug-in can trust them
    tool = juce::jlimit (0, 1, xml->getIntAttribute ("tool", 0)); // the old Staff tool (2) is gone: its tabs are in Entry
    grid = juce::jlimit (0, 10, xml->getIntAttribute ("grid", 0));
    overflow = juce::jlimit (0, 4, xml->getIntAttribute ("overflow", 0));
    deleteMode = juce::jlimit (0, 3, xml->getIntAttribute ("delete", 0));
    lengthMode = juce::jlimit (0, 1, xml->getIntAttribute ("lengthMode", 0));
    zoom = (float) xml->getDoubleAttribute ("zoom", 9.0);
    noteSpacing = juce::jlimit (0.3f, 3.0f, (float) xml->getDoubleAttribute ("spacing", 1.0));
    ownTempo.store (xml->getDoubleAttribute ("tempo", 120.0));
    if (xml->hasAttribute ("uid"))
    {
        const auto uid = (uint64_t) xml->getStringAttribute ("uid").getHexValue64();
        const auto rank = xml->getStringAttribute ("rank").getLargeIntValue();
        // a duplicated track arrives with the same id as its original: it becomes a new staff
        if (uid != 0 && ! bus.uidTakenByOther (uid))
        {
            scoreUid = uid;
            if (rank != 0) scoreRank = rank;
            bus.setIdentity (scoreUid, scoreRank);
        }
    }
    hiddenStaves.clear();
    for (auto& h : juce::StringArray::fromTokens (xml->getStringAttribute ("hidden"), ",", ""))
        if (h.isNotEmpty()) hiddenStaves.insert ((uint64_t) h.getHexValue64());
    staffOrder.clear();
    for (auto& h : juce::StringArray::fromTokens (xml->getStringAttribute ("order"), ",", ""))
        if (h.isNotEmpty()) staffOrder.push_back ((uint64_t) h.getHexValue64());
    project = std::move (p);
    projectChanged();
    if (onProjectReplaced) onProjectReplaced();
}

// ---------------------------------------------------------------- audio thread

void StaffPaperProcessor::prepareToPlay (double sr, int)
{
    sampleRate = sr > 0 ? sr : 44100.0;
    out.ensureSize (16384);
    scheduler.reset();
}

void StaffPaperProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) { process (b, m); }
void StaffPaperProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer& m) { process (b, m); }

template <typename Sample>
void StaffPaperProcessor::process (juce::AudioBuffer<Sample>& buffer, juce::MidiBuffer& midi)
{
    const int n = buffer.getNumSamples();
    buffer.clear();
    out.clear();

    // ---- MIDI input: track held keys (for MIDI-keyboard entry), optional thru
    const bool thru = midiThru.load();
    for (const auto meta : midi)
    {
        const auto msg = meta.getMessage();
        if (msg.isNoteOn())
            held[(size_t) (msg.getNoteNumber() / 32)].fetch_or (1u << (msg.getNoteNumber() % 32));
        else if (msg.isNoteOff())
            held[(size_t) (msg.getNoteNumber() / 32)].fetch_and (~(1u << (msg.getNoteNumber() % 32)));
        if (thru) out.addEvent (msg, meta.samplePosition);
    }

    PlaySet* set = current.load (std::memory_order_acquire);
    if (! set || n <= 0)
    {
        midi.swapWith (out);
        return;
    }

    // ---- transport
    bool playing = false, looping = false;
    bool hostIsPlaying = false;
    double hostPpq = 0, hostBpm = 120;
    const double nowMs = ClipBus::clockMs();
    const double blockMs = 1000.0 * n / sampleRate;
    double beat = 0, bpm = 120, loopStart = 0, loopEnd = 0;
    int num = 4, den = 4;
    // Bitwig's meter is read even when the tempo is not synced: the two follow independently.
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto ts = pos->getTimeSignature())
            {
                hostNum.store (ts->numerator);
                hostDen.store (ts->denominator);
                hostHasMeter.store (true);
            }
            hostIsPlaying = pos->getIsPlaying();
            hostPpq = pos->getPpqPosition().orFallback (0.0);
            hostBpm = pos->getBpm().orFallback (120.0);
            if (set->sync)
            {
                playing = pos->getIsPlaying();
                beat = pos->getPpqPosition().orFallback (0.0);
                bpm = pos->getBpm().orFallback (120.0);
                if (auto ts = pos->getTimeSignature())
                {
                    num = ts->numerator;
                    den = ts->denominator;
                }
                if (auto lp = pos->getLoopPoints(); lp && pos->getIsLooping())
                {
                    looping = true;
                    loopStart = lp->ppqStart;
                    loopEnd = lp->ppqEnd;
                }
            }
        }
    if (! set->sync)
    {
        if (rewindRequest.exchange (false))
        {
            ownBeat = 0;
            if (activeClip >= 0) clipStartBeat = 0;
            resetLoops();
            scheduler.allNotesOff (0, [this] (int s, bool, int ch, int note, int) { out.addEvent (juce::MidiMessage::noteOff (ch, note), s); });
            scheduler.reset();
        }
        if (double t = seekRequest.exchange (-1.0); t >= 0)
        {
            // a clip going backwards: that tick of the written music is that far from the end
            const int sc = activeClip >= 0 ? activeClip : set->selectedClip;
            if (sc >= 0 && sc < (int) set->direction.size() && set->direction[(size_t) sc] == PlayDirection::Backwards)
                t = std::max (0.0, set->lengthBeats[(size_t) sc] * PPQ - t);
            // to that tick of what is playing: the launched clip, else the clip that is showing
            if (activeClip >= 0) ownBeat = clipStartBeat + t / PPQ;
            else ownBeat = t / PPQ;
            resetLoops();
            scheduler.allNotesOff (0, [this] (int s, bool, int ch, int note, int) { out.addEvent (juce::MidiMessage::noteOff (ch, note), s); });
            scheduler.reset();
        }
        playing = ownPlaying.load();
        // stopped (All stop, or this track alone): the launched clip hands its place to the playhead, which
        // waits there in the clip that is showing; a clip waiting to launch is cued for the next start
        if (! playing && wasPlaying && activeClip >= 0 && activeClip < (int) set->sequences.size())
        {
            const double len = set->lengthBeats[(size_t) activeClip];
            double rel = revActive ? revFrom : std::max (0.0, ownBeat - clipStartBeat - loopShift);
            resetLoops();
            if (set->loop[(size_t) activeClip] && len > 0) rel = std::fmod (rel, len);
            else if (rel >= len) rel = 0;
            ownBeat = rel;
            activeClip = -1;
            clipStartBeat = 0;
            stopped = false;
            if (autoPending || pendingClip < 0)
            {
                pendingClip = -3;
                queuedClip.store (-2);
            }
            else
                pendingOnPlay = true;
            autoPending = false;
        }
        // Play pressed again after the launcher's Stop: the clip that is showing plays
        if (playing && ! wasPlaying && activeClip < 0) stopped = false;
        beat = ownBeat;
        bpm = ownTempo.load();
        num = hostHasMeter.load() ? hostNum.load() : 4;
        den = hostHasMeter.load() ? hostDen.load() : 4;
    }
    bpm = juce::jlimit (1.0, 999.0, bpm);
    hostPlaying.store (playing);
    hostTempo.store (bpm);
    const double bps = bpm / 60.0 / sampleRate;
    const double beatsPerBar = (double) num * 4.0 / (double) juce::jmax (1, den);
    double blockEnd = beat + n * bps;
    hostRunning.store (hostIsPlaying);

    // ---- the clip's direction was changed: it goes on from the same place in the music, the new way. Inside a
    // loop bracket nothing changes yet: the bracket's own direction counts there.
    if (const int c = activeClip >= 0 ? activeClip : (set->sync ? -1 : set->selectedClip);
        c >= 0 && c == dirClip && c < (int) set->direction.size() && set->direction[(size_t) c] != dirWas && dirLen > 0)
    {
        const auto ci = (size_t) c;
        const double base = activeClip >= 0 ? clipStartBeat : 0.0, len = set->lengthBeats[ci];
        const bool inPass = revActive && playing;
        double t = inPass ? juce::jlimit (revFrom, revTo, revTo - (beat - revStart)) : beat - base - loopShift;
        const double rounds = inPass ? std::round (cycleBeats / dirLen) : set->loop[ci] && t > 0 ? std::floor ((t + 1e-7) / dirLen) : 0.0;
        if (! inPass && set->loop[ci] && t > 0) t = std::fmod (t, dirLen);
        if (t >= 0 && t <= dirLen)
        {
            const bool back = dirWas == PlayDirection::Backwards || (dirWas == PlayDirection::PingPong && t >= dirForward);
            const double at = back ? dirLen - t : t; // in the written music
            const bool goingBack = back != inPass;
            const bool backNow = set->direction[ci] == PlayDirection::Backwards || (set->direction[ci] == PlayDirection::PingPong && back);
            double now = juce::jlimit (0.0, len, backNow ? len - at : at);
            if (! playing && t < 1e-9) now = 0; // waiting at its start: it starts at the new start
            const PlaySet::Bracket* in = nullptr;
            for (const auto& br : set->brackets[ci])
                if (now > br.start + 1e-9 && now < br.end - 1e-9) { in = &br; break; }
            revActive = playing && in != nullptr && goingBack != backNow;
            revCredit = 0;
            // (the rounds it has done still count for a custom loop)
            cycleBeats = set->loop[ci] ? std::floor (rounds * dirLen / len + 1e-6) * len : 0.0;
            loopShift = beat - base - now - cycleBeats;
            if (revActive)
            {
                revFrom = in->start;
                revTo = in->end;
                revStart = beat - (revTo - now);
                revCredit = revTo - revFrom;
            }
            else if (goingBack != backNow)
            {
                scheduler.allNotesOff (0, [this] (int s, bool, int ch, int note, int) { out.addEvent (juce::MidiMessage::noteOff (ch, note), s); });
                scheduler.reset();
            }
            if (in != nullptr) loopCounted = in->start; // (its passes so far still count)
            else { loopCounted = -1; loopPassesDone = 0; }
            loopGuard = -1;
            if (autoPending) pendingAt = base + set->plays[ci] + loopShift + revCredit;
            if (! playing && activeClip < 0)
            {
                // stopped, on its own transport: the playhead waits there
                beat = ownBeat = now;
                blockEnd = beat + n * bps;
                resetLoops();
            }
        }
    }

    // the launch quantize in beats (0 = at once); "clip length" counts as a measure where no clip plays
    auto quantBeats = [&] (double barBeats) {
        const auto lq = project.quantize;
        const int qi = (int) lq;
        if (lq == LaunchQuantize::Free) return 0.0;
        if (qi >= 1 && qi <= 9) return std::ldexp (1.0 / 32.0, qi - 1); // 128th = 1/32 of a quarter
        return barBeats;
    };
    // when this (unsynced, stopped) track starts: at once when nothing plays anywhere (its clock starts then);
    // else at the next quantize step of the other tracks' clock, or of Bitwig's transport
    auto startTime = [&] {
        const double q = quantBeats (beatsPerBar);
        if (q <= 0) return nowMs;
        if (const double origin = sharedOriginMs.load(); origin >= 0)
        {
            const double period = q * 60000.0 / bpm;
            return origin + std::max (0.0, std::ceil ((nowMs - origin) / period - 1e-6)) * period;
        }
        if (hostIsPlaying)
        {
            const double hostBar = hostHasMeter.load() ? hostNum.load() * 4.0 / juce::jmax (1, hostDen.load()) : 4.0;
            const double qh = quantBeats (hostBar);
            const double next = std::ceil (hostPpq / qh - 1e-6) * qh;
            return nowMs + (next - hostPpq) * 60000.0 / juce::jlimit (1.0, 999.0, hostBpm);
        }
        return nowMs;
    };
    if (! set->sync)
    {
        if (! playing) clockOriginMs.store (-1.0);
        const double r = startRequest.exchange (-2.0);
        if (r == -3.0) { pendingStartMs = -1; pendingStartClip = -3; }
        else if (r != -2.0 && ! playing && pendingStartMs < 0) { pendingStartMs = r >= 0 ? r : startTime(); pendingStartClip = -3; }
    }
    else
        pendingStartMs = -1;

    // ---- a clip moved in the launcher: the playing and waiting clips follow it
    if (const int mv = clipMove.exchange (-1); mv >= 0)
    {
        const int from = mv / 65536, to = mv % 65536;
        auto follow = [from, to] (int i) {
            if (i < 0) return i;
            if (i == from) return to;
            if (from < to && i > from && i <= to) return i - 1;
            if (from > to && i >= to && i < from) return i + 1;
            return i;
        };
        activeClip = follow (activeClip);
        pendingClip = follow (pendingClip);
        pendingStartClip = follow (pendingStartClip);
        passes.fill (0);
        if (const int q = queuedClip.load(); q >= 0) queuedClip.store (follow (q));
        if (const int p = playheadClip.load(); p >= 0) playheadClip.store (follow (p));
    }

    // ---- launcher requests
    const int req = launchRequest.exchange (-3);
    const bool startReq = req >= 0 && launchStart.exchange (false);
    if (req >= 0)
    {
        // launched by hand: the passes of Go to count from here
        passes.fill (0);
        autoPending = false;
    }
    if (req == -4)
    {
        // a cue taken back (a Next clip going on stays); a stopped track waiting to start with it doesn't
        if (pendingStartClip >= 0)
        {
            pendingStartMs = -1;
            pendingStartClip = -3;
            queuedClip.store (-2);
        }
        if (! autoPending && pendingClip != -3)
        {
            pendingClip = -3;
            pendingOnPlay = false;
            queuedClip.store (-2);
        }
    }
    else if (startReq && ! set->sync && ! playing)
    {
        // a clip's play button while this track is stopped: the track starts with this clip, on its own (no
        // All play needed): at once if nothing plays anywhere, else at the next step of the clock
        pendingStartMs = startTime();
        pendingStartClip = req;
        pendingClip = -3;
        pendingOnPlay = false;
        queuedClip.store (req);
    }
    else if (req != -3)
    {
        autoPending = false; // a launch or stop by hand replaces a Next clip going on
        double q = 0;
        const auto lq = project.quantize; // read-only use of a plain enum; edits are rare and benign
        const int qi = (int) lq;
        if (lq == LaunchQuantize::Free) q = 0;
        else if (lq == LaunchQuantize::Measure) q = beatsPerBar;
        else if (lq == LaunchQuantize::Clip) q = -1;
        else if (qi >= 1 && qi <= 9) q = std::ldexp (1.0 / 32.0, qi - 1); // 128th = 1/32 of a quarter
        else q = beatsPerBar;
        pendingClip = req;
        if (q < 0) // Clip: when the playing clip gets to its end (or its loop's end); with none playing, the next measure
        {
            q = beatsPerBar;
            if (playing && activeClip >= 0 && activeClip < (int) set->lengthBeats.size() && set->lengthBeats[(size_t) activeClip] > 0)
            {
                const double len = set->lengthBeats[(size_t) activeClip];
                const double played = std::max (0.0, beat - clipStartBeat - loopShift - revCredit);
                q = 0;
                pendingAt = clipStartBeat + std::max (1.0, std::ceil (played / len - 1e-9)) * len;
            }
        }
        if (q > 0 && ! set->sync) pendingAt = beat + (std::ceil (gridBeat / q - 1e-9) * q - gridBeat); // on the clock's grid
        else if (q > 0) pendingAt = std::ceil (beat / q - 1e-9) * q;
        else if (q == 0 && lq != LaunchQuantize::Clip) pendingAt = beat;
        else if (q == 0 && ! (playing && activeClip >= 0)) pendingAt = beat;
        // stopped: a launched clip is cued and starts right where playback starts
        pendingOnPlay = ! playing && req >= 0;
        queuedClip.store (req == -2 ? -3 : req);
    }

    // this track's start time has come: its own transport starts (from the playhead), on the clock
    if (! set->sync && ! playing && pendingStartMs >= 0 && nowMs + blockMs * 0.5 >= pendingStartMs)
    {
        ownPlaying.store (true);
        playing = true;
        hostPlaying.store (true);
        // a start that should have been a moment ago (a track it follows began then): catch up with it
        if (const double late = nowMs - pendingStartMs; late > blockMs && late < 1000.0)
        {
            beat = ownBeat = ownBeat + late * bpm / 60000.0;
            blockEnd = beat + n * bps;
        }
        runStartMs.store (std::min (nowMs, pendingStartMs)); // its followers catch up to the same moment
        const double origin = sharedOriginMs.load();
        clockOriginMs.store (origin >= 0 ? origin : pendingStartMs);
        gridBeat = std::max (0.0, (nowMs - clockOriginMs.load()) * bpm / 60000.0);
        if (pendingStartClip >= 0 && pendingStartClip < (int) set->sequences.size())
        {
            pendingClip = pendingStartClip;
            pendingAt = -1.0e9;
            pendingOnPlay = false;
        }
        pendingStartMs = -1;
        pendingStartClip = -3;
    }
    if (! set->sync && playing && clockOriginMs.load() < 0)
    {
        clockOriginMs.store (nowMs);
        gridBeat = 0;
    }

    // the own transport starting with nothing launched: the clip that is showing is launched from the playhead,
    // so showing another clip while it plays doesn't change what plays
    if (! set->sync && playing && ! wasPlaying && activeClip < 0 && pendingClip < 0
        && set->selectedClip >= 0 && set->selectedClip < (int) set->sequences.size())
    {
        const auto a = (size_t) set->selectedClip;
        passes.fill (0);
        if (pendingClip != -3) { pendingClip = -3; queuedClip.store (-2); }
        // a clip that plays once, started at or past its end, starts from the top
        if (set->plays[a] > 0 && beat >= set->plays[a])
        {
            beat = 0;
            ownBeat = 0;
            blockEnd = n * bps;
        }
        activeClip = set->selectedClip;
        clipStartBeat = 0;
        resetLoops();
        stopped = false;
        scheduler.reset();
    }

    // the play mode can be changed while the clip plays: what happens at its end is decided afresh
    if (autoPending)
    {
        pendingClip = -3;
        autoPending = false;
        queuedClip.store (-2);
    }
    if (playing && activeClip >= 0 && activeClip == dirClip && dirLoop && activeClip < (int) set->loop.size() && ! set->loop[(size_t) activeClip]
        && set->lengthBeats[(size_t) activeClip] > 1e-6)
    {
        // it looped until now: the pass it is in is its last
        const double len = set->lengthBeats[(size_t) activeClip];
        if (revActive) loopShift += cycleBeats;
        else loopShift += std::floor (std::max (0.0, beat - clipStartBeat - loopShift) / len) * len;
        cycleBeats = 0;
    }

    // a clip that doesn't loop: at its end (a custom loop: after its passes) it goes on to the next clip (Next, per
    // pass) or stops (Once)
    if (pendingClip == -3 && playing && activeClip >= 0 && activeClip < (int) set->sequences.size()
        && set->plays[(size_t) activeClip] > 1e-6)
    {
        const auto a = (size_t) activeClip;
        const auto& go = set->goTo[a];
        int next = -1;
        if (! go.empty()) next = go[(size_t) std::min ((int) passes[std::min (a, passes.size() - 1)], (int) go.size() - 1)];
        pendingClip = next >= 0 && next < (int) set->sequences.size() ? next : -1;
        // (fewer passes picked than it has played: the one it is in is its last)
        const double played = beat - clipStartBeat - loopShift - revCredit;
        const double ends = set->loop[a] ? std::max (set->plays[a], std::ceil ((played - 2.0 * bps) / set->passBeats[a]) * set->passBeats[a]) : set->plays[a];
        pendingAt = clipStartBeat + ends + loopShift + revCredit;
        pendingOnPlay = false;
        autoPending = true;
        if (pendingClip >= 0) queuedClip.store (pendingClip);
    }

    bool stopOwn = false; // the own transport stops after this block (a launched clip stopped)

    auto emit = [this] (int base) {
        return [this, base] (int s, bool on, int ch, int note, int vel) {
            if (on) out.addEvent (juce::MidiMessage::noteOn (ch, note, (juce::uint8) vel), base + s);
            else out.addEvent (juce::MidiMessage::noteOff (ch, note), base + s);
        };
    };

    auto applyPending = [&] (double at, int sample) {
        scheduler.allNotesOff (sample, emit (0));
        // a clip that ended counts a pass (Go to can differ per pass)
        if (autoPending && activeClip >= 0 && activeClip < (int) passes.size() && passes[(size_t) activeClip] < 60000)
            passes[(size_t) activeClip]++;
        autoPending = false;
        if (pendingClip >= 0 && pendingClip < (int) set->sequences.size())
        {
            activeClip = pendingClip;
            clipStartBeat = at;
            resetLoops();
            stopped = false;
        }
        else if (pendingClip == -1)
        {
            activeClip = -1;
            stopped = true;
            // own transport: this track stops and its playhead goes back to the start
            if (! set->sync) stopOwn = true;
        }
        else if (pendingClip == -2)
        {
            activeClip = -1;
            stopped = false;
        }
        pendingClip = -3;
        pendingOnPlay = false;
        queuedClip.store (-2);
    };

    // the clip that plays when nothing is launched: the own transport plays the clip that is showing,
    // Bitwig's transport plays the song clip (unless only cued clips start with it)
    const int fallbackClip = ! set->sync ? set->selectedClip : (set->cueOnly ? -1 : set->songClip);
    const bool fallbackOk = fallbackClip >= 0 && fallbackClip < (int) set->sequences.size();
    const double fallbackStart = (set->sync && fallbackOk) ? set->offsetBars * beatsPerBar : 0.0;

    auto runSegment = [&] (int start, int count, double segBeat) {
        Scheduler::Block b;
        b.playing = playing;
        b.beat = segBeat;
        b.beatsPerSample = bps;
        b.numSamples = count;
        b.loopActive = looping && activeClip < 0;
        b.loopStart = loopStart;
        b.loopEnd = loopEnd;
        const Sequence* seq = nullptr;
        if (! stopped)
        {
            if (activeClip >= 0 && activeClip < (int) set->sequences.size())
            {
                seq = &set->sequences[(size_t) activeClip];
                b.offsetBeats = clipStartBeat + loopShift;
                b.loopSequence = set->loop[(size_t) activeClip];
                b.sequenceLoopBeats = set->lengthBeats[(size_t) activeClip];
                b.loopActive = false;
            }
            else if (fallbackOk)
            {
                seq = &set->sequences[(size_t) fallbackClip];
                b.offsetBeats = fallbackStart + (set->sync ? 0.0 : loopShift);
                if (! set->sync)
                {
                    b.loopSequence = set->loop[(size_t) fallbackClip];
                    b.sequenceLoopBeats = set->lengthBeats[(size_t) fallbackClip];
                    b.loopActive = false;
                }
            }
        }
        scheduler.process (seq, b, emit (start));
    };

    // the loop brackets of the clip that plays: when the playhead gets to one, it does what the bracket says,
    // its passes counted, then plays on past it, the clip's way. Forward: at its end, back to its start. Backwards: from its
    // start, its notes back to front. PingPong: at its end, back to front, then forwards again, and so on.
    // The brackets are read afresh every time, so they can be made, moved, switched or deleted while playing.
    // Not on Bitwig's timeline (the song clip follows Bitwig there).
    auto cut = [&] (int sample) {
        scheduler.allNotesOff (sample, emit (0));
        scheduler.reset();
    };
    // going forwards again: a clip end that waits (Once, Next) comes later by as much as the clip was held back
    auto shiftTo = [&] (double newShift) {
        if (autoPending) pendingAt += newShift - loopShift - revCredit;
        loopShift = newShift;
        revCredit = 0;
        revActive = false;
    };
    // a pass backwards takes its length without the clip moving on
    auto backwardsPass = [&] (const PlaySet::Bracket& br, double at) {
        revActive = true;
        revStart = at;
        revFrom = br.start;
        revTo = br.end;
        if (autoPending) pendingAt += br.end - br.start;
        revCredit += br.end - br.start;
    };
    auto runBackwards = [&] (const PlaySet::Bracket& br, int start, int count, double segBeat) {
        Scheduler::Block b;
        b.playing = playing;
        b.beat = segBeat;
        b.beatsPerSample = bps;
        b.numSamples = count;
        b.offsetBeats = revStart;
        scheduler.process (&br.reversed, b, emit (start));
    };
    // a bracket's passes are done: where it goes now. False: on past it.
    auto leaveBracket = [&] (const PlaySet::Bracket& br, double base, double at, int sample) {
        if (br.goTo.empty()) return false;
        int times = 0;
        for (auto& t : loopTimes)
            if (t.first == br.id + 1 || t.first == 0)
            {
                t.first = br.id + 1;
                times = t.second;
                if (t.second < 60000) ++t.second;
                break;
            }
        const double go = br.goTo[(size_t) std::min (times, (int) br.goTo.size() - 1)];
        if (go > -1.5 && go < 0) return false;
        cut (sample);
        if (go < 0)
        {
            // the clip stops here, as a Once clip does at its end (a clip that is cued still comes)
            resetLoops();
            if (pendingClip != -3 && ! autoPending)
            {
                activeClip = -1;
                stopped = true;
            }
            else
            {
                pendingClip = -1;
                autoPending = false;
                applyPending (at, sample);
            }
            return true;
        }
        shiftTo (at - base - go - cycleBeats);
        loopGuard = go; // (a bracket that ends where this one starts)
        loopPassesDone = 0;
        loopCounted = -1;
        return true;
    };
    // plays a part of the block; stops early after a jump to another bracket (a clip end that waits may come sooner
    // then). Returns how many samples it played.
    auto playSegment = [&] (int start, int count, double segBeat) {
        const int total = count, first = start;
        for (int steps = 0; count > 0 && steps < 256; ++steps)
        {
            int c = -1;
            double base = 0;
            if (! stopped && activeClip >= 0 && activeClip < (int) set->sequences.size()) { c = activeClip; base = clipStartBeat; }
            else if (! stopped && ! set->sync && fallbackOk) { c = fallbackClip; base = fallbackStart; }
            if (! playing || c < 0 || c >= (int) set->brackets.size())
            {
                // stopped in a pass backwards: it waits at the bracket's start
                if (revActive && c >= 0) shiftTo (segBeat - base - revFrom - cycleBeats);
                revActive = false;
                break;
            }
            const auto ci = (size_t) c;
            const auto& brs = set->brackets[ci];
            const double segEnd = segBeat + count * bps;

            if (revActive)
            {
                // a pass backwards: the bracket that is there now (it may have moved or changed)
                const PlaySet::Bracket* br = nullptr;
                for (const auto& x : brs)
                    if (x.direction != PlayDirection::Forward && x.start < revTo - 1e-9 && x.end > revFrom + 1e-9) { br = &x; break; }
                if (br == nullptr)
                {
                    // switched off, deleted or now Forward: on forwards from where the playhead is
                    const double here = juce::jlimit (revFrom, revTo, revTo - (segBeat - revStart));
                    cut (start);
                    shiftTo (segBeat - base - here - cycleBeats);
                    loopGuard = here;
                    loopPassesDone = 0;
                    loopCounted = -1;
                    continue;
                }
                revFrom = br->start;
                revTo = br->end;
                const double passEnd = revStart + (br->end - br->start);
                if (passEnd > segEnd + 1e-7) // (one that ends right at the end of this part ends here)
                {
                    runBackwards (*br, start, count, segBeat);
                    return total;
                }
                const int split = juce::jlimit (0, count, (int) std::ceil ((passEnd - segBeat) / bps - 1e-4));
                if (split > 0) runBackwards (*br, start, split, segBeat);
                cut (start + split);
                ++loopPassesDone;
                const bool more = br->passes == 0 || loopPassesDone < br->passes;
                if (more && br->direction == PlayDirection::Backwards)
                    backwardsPass (*br, passEnd);
                else if (more)
                {
                    shiftTo (passEnd - base - br->start - cycleBeats); // ping-pong: forwards again from its start
                    loopGuard = br->start;
                }
                else if (leaveBracket (*br, base, passEnd, start + split))
                    return start + split - first;
                else
                {
                    shiftTo (passEnd - base - br->end - cycleBeats); // its passes are done: on from its end
                    loopGuard = br->end;
                    loopPassesDone = 0;
                    loopCounted = -1;
                }
                // a clip end that waits came closer with that: it may be right here
                if (autoPending && ! revActive) return start + split - first;
                start += split;
                count -= split;
                segBeat += split * bps;
                continue;
            }

            if (brs.empty()) break;
            double pos = segBeat - base - loopShift;
            if (pos < -1e-9) break;
            const double len = set->lengthBeats[ci];
            const bool cycles = set->loop[ci] && len > 0;
            // (a hair before the next round, from rounding, is that round's start)
            cycleBeats = cycles ? std::floor ((std::max (0.0, pos) + 1e-7) / len) * len : 0.0;
            if (cycles) pos = std::max (0.0, pos - cycleBeats);
            // inside a bracket that goes the other way (it was switched on or turned round just now, or the playhead
            // was put there): it counts at once, from where the playhead is
            const PlaySet::Bracket* turn = nullptr;
            for (const auto& x : brs)
                if (x.direction == PlayDirection::Backwards && pos > x.start + 1e-6 && pos < x.end - 1e-6) { turn = &x; break; }
            if (turn != nullptr)
            {
                cut (start);
                if (loopCounted < 0 || std::abs (loopCounted - turn->start) > 1e-9) loopPassesDone = 0;
                loopCounted = turn->start;
                shiftTo (segBeat - base - pos - cycleBeats);
                backwardsPass (*turn, segBeat - (turn->end - pos));
                loopGuard = -1;
                continue;
            }
            const double span = count * bps;
            // the first bracket point this part reaches: a Backwards bracket's start, any other's end
            int best = -1, bestCycle = 0;
            double bestD = 1.0e18;
            for (int k = 0; k < (int) brs.size(); ++k)
            {
                const auto& br = brs[(size_t) k];
                const double point = br.direction == PlayDirection::Backwards ? br.start : br.end;
                for (int cyc = 0; cyc < (cycles ? 2 : 1); ++cyc)
                {
                    const double d = point + cyc * len - pos;
                    // (a point right at the end of this part counts here, before a clip end that waits there)
                    if (d < -1e-7 || d > span + 1e-7) continue;
                    // (a clip that ends here doesn't go into a bracket that starts here)
                    if (autoPending && br.direction == PlayDirection::Backwards && segBeat + d >= pendingAt - 1e-7) continue;
                    // an end right where the playhead was just put (or just went on past) was dealt with already
                    if (d < 1e-7 && br.direction != PlayDirection::Backwards && loopGuard >= 0 && std::abs (point - loopGuard) < 1e-7) continue;
                    // (at the clip's turn one bracket can end where the next round's begins: the one that ends goes first)
                    const bool ends = br.direction != PlayDirection::Backwards;
                    const bool tied = best >= 0 && std::abs (d - bestD) < 1e-7;
                    if (tied ? ends && brs[(size_t) best].direction == PlayDirection::Backwards : d < bestD) { bestD = d; best = k; bestCycle = cyc; }
                }
            }
            if (best < 0)
            {
                runSegment (start, count, segBeat);
                loopGuard = -1;
                return total;
            }
            const auto& br = brs[(size_t) best];
            // (a point a hair after a sample starts there: what follows it must not begin a sample late)
            const int split = juce::jlimit (0, count, (int) std::ceil (std::max (0.0, bestD) / bps - 1e-4));
            if (split > 0)
            {
                runSegment (start, split, segBeat);
                loopGuard = -1;
            }
            const double at = segBeat + std::max (0.0, bestD);
            cycleBeats += bestCycle * len;
            if (loopCounted < 0 || std::abs (loopCounted - br.start) > 1e-9)
            {
                loopCounted = br.start;
                loopPassesDone = 0;
            }
            if (br.direction == PlayDirection::Backwards)
            {
                // into it: its passes go back to front
                cut (start + split);
                loopPassesDone = 0;
                backwardsPass (br, at);
            }
            else
            {
                ++loopPassesDone; // a pass forwards ended
                const bool more = br.passes == 0 || loopPassesDone < br.passes;
                if (more && br.direction == PlayDirection::PingPong)
                {
                    cut (start + split);
                    backwardsPass (br, at);
                }
                else if (more)
                {
                    // back to its start: what sounds stops, and a clip's own end (Once, Next) comes later by as much
                    cut (start + split);
                    shiftTo (loopShift + (br.end - br.start));
                    loopGuard = br.start; // (a bracket just before this one ends here)
                }
                else if (leaveBracket (br, base, at, start + split))
                    return start + split - first;
                else
                {
                    loopPassesDone = 0; // its passes are done: on past it (next time round it loops again)
                    loopCounted = -1;
                    loopGuard = br.end;
                }
            }
            start += split;
            count -= split;
            segBeat += split * bps;
        }
        if (count > 0) runSegment (start, count, segBeat);
        return total;
    };

    // the own transport playing the showing clip once: at its end, it stops and goes back to the start
    // (Play pressed past the end starts it from the top)
    const bool pastEnd = ! set->sync && playing && activeClip < 0 && pendingClip < 0 && ! stopped && fallbackOk
                         && set->plays[(size_t) fallbackClip] > 0 && ! revActive
                         && beat - loopShift - revCredit >= set->plays[(size_t) fallbackClip];
    if (pastEnd)
    {
        resetLoops();
    }
    if (pastEnd && ! wasPlaying)
    {
        scheduler.reset();
        beat = 0;
        ownBeat = 0;
        blockEnd = n * bps;
    }
    else if (pastEnd)
    {
        scheduler.allNotesOff (0, emit (0));
        scheduler.reset();
        ownPlaying.store (false);
        playing = false;
        beat = 0;
        ownBeat = 0;
        blockEnd = 0;
    }

    if (pendingClip != -3 && pendingOnPlay)
    {
        // cued while stopped: waits for playback (a stop or back-to-song request is never cued)
        if (playing)
        {
            applyPending (beat, 0);
            if (! set->sync) scheduler.reset();
        }
    }
    // up to a clip end or launch that waits in this block, that change, and on (a bracket can move a clip's end)
    for (int done = 0, steps = 0; done < n && steps < 256; ++steps)
    {
        const double at = beat + done * bps;
        const bool waits = pendingClip != -3 && ! pendingOnPlay;
        int to = n;
        if (waits && pendingAt <= at + 1e-9) to = done;
        else if (waits && playing && pendingAt < blockEnd) to = juce::jlimit (done, n, (int) std::ceil ((pendingAt - beat) / bps - 1e-4));
        if (to > done)
        {
            done += playSegment (done, to - done, at);
            continue;
        }
        applyPending (done == 0 ? beat : pendingAt, done);
        if (done > 0) scheduler.reset();
    }

    // ---- audition: entered notes sound once, short, whether or not anything plays
    {
        const int toEnd = auditionSamplesLeft;
        if (auditionCount > 0 && toEnd < n)
        {
            for (int i = 0; i < auditionCount; ++i)
                out.addEvent (juce::MidiMessage::noteOff (auditionSounding[(size_t) i].channel, auditionSounding[(size_t) i].note), juce::jmax (0, toEnd));
            auditionCount = 0;
        }
        auditionSamplesLeft = juce::jmax (0, auditionSamplesLeft - n);
        const int ready = auditionFifo.getNumReady();
        if (ready > 0)
        {
            // a new note ends the one before it
            for (int i = 0; i < auditionCount; ++i)
                out.addEvent (juce::MidiMessage::noteOff (auditionSounding[(size_t) i].channel, auditionSounding[(size_t) i].note), 0);
            auditionCount = 0;
            const auto scope = auditionFifo.read (ready);
            auto take = [&] (int start, int size) {
                for (int i = 0; i < size; ++i)
                {
                    const auto a = auditionQueue[(size_t) (start + i)];
                    out.addEvent (juce::MidiMessage::noteOn (a.channel, a.note, (juce::uint8) 90), 0);
                    if (auditionCount < (int) auditionSounding.size()) auditionSounding[(size_t) auditionCount++] = a;
                }
            };
            take (scope.startIndex1, scope.blockSize1);
            take (scope.startIndex2, scope.blockSize2);
            auditionSamplesLeft = (int) (sampleRate * 0.28);
        }
    }

    if (stopOwn)
    {
        resetLoops();
        ownPlaying.store (false);
        playing = false;
        stopped = false;
        activeClip = -1;
        beat = 0;
        blockEnd = 0;
    }
    if (! set->sync && playing) gridBeat += n * bps;
    if (! set->sync && playing) ownBeat = blockEnd;
    else if (! set->sync) ownBeat = beat;
    if (playing && ! wasPlaying && runStartMs.load() < 0) runStartMs.store (nowMs);
    if (! playing) runStartMs.store (-1.0);
    wasPlaying = playing;

    dirClip = activeClip >= 0 ? activeClip : (set->sync ? -1 : set->selectedClip);
    if (dirClip >= 0 && dirClip < (int) set->direction.size())
    {
        dirWas = set->direction[(size_t) dirClip];
        dirLen = set->lengthBeats[(size_t) dirClip];
        dirForward = set->forwardBeats[(size_t) dirClip];
        dirLoop = set->loop[(size_t) dirClip];
    }
    else
        dirClip = -1;

    // ---- report for the UI
    playingClip.store (stopped ? -2 : activeClip);
    // where in the written music: a pass backwards and a clip going backwards run the playhead back
    auto written = [&] (size_t ci, double rel) {
        if (revActive && playing) rel = juce::jlimit (revFrom, revTo, revTo - (beat - revStart));
        if (set->direction[ci] == PlayDirection::Backwards && rel >= 0) return std::max (0.0, set->lengthBeats[ci] - rel);
        const double fwd = set->forwardBeats[ci];
        if (set->direction[ci] == PlayDirection::PingPong && rel > fwd) return std::max (0.0, 2.0 * fwd - rel);
        return rel;
    };
    if (activeClip >= 0 && activeClip < (int) set->lengthBeats.size())
    {
        const double len = std::max (1e-6, set->lengthBeats[(size_t) activeClip]);
        double rel = beat - clipStartBeat;
        rel -= loopShift;
        if (set->loop[(size_t) activeClip]) rel = std::fmod (std::max (0.0, rel), len);
        rel = written ((size_t) activeClip, rel);
        playheadTick.store (playing ? rel * PPQ : -1.0);
        playheadTickStopped.store (! playing ? std::max (0.0, rel) * PPQ : -1.0);
        playheadClip.store (activeClip);
    }
    else if ((! stopped || ! set->sync) && fallbackOk)
    {
        // stopped too: the playhead shows where playback will start
        double rel = beat - fallbackStart - (set->sync ? 0.0 : loopShift);
        if (! set->sync && set->loop[(size_t) fallbackClip] && set->lengthBeats[(size_t) fallbackClip] > 0)
            rel = std::fmod (std::max (0.0, rel), set->lengthBeats[(size_t) fallbackClip]);
        rel = written ((size_t) fallbackClip, rel);
        playheadTick.store (playing && ! stopped && rel >= 0 ? rel * PPQ : -1.0);
        playheadTickStopped.store (! playing || stopped ? std::max (0.0, rel) * PPQ : -1.0);
        playheadClip.store (fallbackClip);
    }
    else
    {
        playheadTick.store (-1.0);
        playheadTickStopped.store (-1.0);
    }

    midi.swapWith (out);
}

juce::AudioProcessorEditor* StaffPaperProcessor::createEditor()
{
    return new StaffPaperEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new StaffPaperProcessor();
}
