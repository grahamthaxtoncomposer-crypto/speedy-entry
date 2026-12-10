#include "ClipBus.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>

#if JUCE_MAC || JUCE_LINUX
 #include <fcntl.h>
 #include <sys/mman.h>
 #include <sys/stat.h>
 #include <unistd.h>
 #define CLIPBUS_SHM 1
#else
 #define CLIPBUS_SHM 0
#endif

namespace
{
constexpr int kSlots = 32;
constexpr size_t kData = 160 * 1024; // compressed project text
constexpr size_t kMail = 160 * 1024; // one edited clip, or a whole clip list (compressed)
constexpr size_t kName = 64;
constexpr int64_t kAliveMs = 4000;   // no heartbeat for this long = gone
constexpr uint32_t kMagic = 0x46594b50; // "FYKP"
const char* kShmName = "/fkypr.clipbus.5"; // .2: transport and seek fields; .3: compressed mail, audition; .4: clock; .5: own tempo

static_assert (std::atomic<uint64_t>::is_always_lock_free, "shared atomics must be lock free");
static_assert (std::atomic<int64_t>::is_always_lock_free, "shared atomics must be lock free");

// A sequence lock: the writer makes the count odd while it writes; a reader
// copies and checks the count didn't move.
template <typename Fn>
void seqWrite (std::atomic<uint32_t>& seq, Fn&& write)
{
    seq.fetch_add (1, std::memory_order_acq_rel);
    std::atomic_thread_fence (std::memory_order_release);
    write();
    std::atomic_thread_fence (std::memory_order_release);
    seq.fetch_add (1, std::memory_order_acq_rel);
}

template <typename Fn>
bool seqRead (const std::atomic<uint32_t>& seq, Fn&& read)
{
    for (int attempt = 0; attempt < 50; ++attempt)
    {
        const uint32_t a = seq.load (std::memory_order_acquire);
        if (a & 1u) continue;
        read();
        std::atomic_thread_fence (std::memory_order_acquire);
        if (seq.load (std::memory_order_acquire) == a) return true;
    }
    return false;
}

std::string gzip (const std::string& text)
{
    juce::MemoryOutputStream mo;
    {
        juce::GZIPCompressorOutputStream z (mo, 6);
        z.write (text.data(), text.size());
    }
    return std::string ((const char*) mo.getData(), mo.getDataSize());
}

std::string gunzip (const char* data, size_t size)
{
    juce::MemoryInputStream mi (data, size, false);
    juce::GZIPDecompressorInputStream z (mi);
    juce::MemoryOutputStream mo;
    mo.writeFromInputStream (z, -1);
    return std::string ((const char*) mo.getData(), mo.getDataSize());
}
} // namespace

struct ClipBus::Slot
{
    std::atomic<uint64_t> owner;      // the instance's uid, 0 = free
    std::atomic<int64_t> heartbeat;   // ms
    std::atomic<int64_t> rank;        // place in the score; anyone may write it

    std::atomic<uint32_t> statusSeq;
    char name[kName];
    uint32_t colour;
    int32_t playClip;
    double playTick;
    double playTickStopped;
    uint32_t transportGen;
    uint8_t synced, transportPlaying;
    int32_t launchedClip, queuedClip; // the launcher: playing clip (-1 none, -2 stopped) and cued clip (-2 none)
    uint8_t ownRunning;               // its own transport is running
    double clockOriginMs, allPlayAtMs;
    double ownTempo;                  // its own BPM (used while not synced)
    double bpm, runStartMs;           // the tempo it plays at; when it started playing (-1: stopped)

    // a seek request from anyone: the tick is written, then the count moves on
    std::atomic<uint32_t> seekGen;
    std::atomic<double> seekTick;

    // notes to sound once on this track (typed on its staff in another window)
    std::atomic<uint32_t> auditionSeq;
    uint32_t auditionGen;
    int32_t auditionChannel;
    int32_t auditionCount;
    int32_t auditionNotes[16];

    std::atomic<uint32_t> dataSeq;
    uint32_t gen;
    uint32_t dataLen;
    char data[kData];

    // mailbox: 0 empty, 1 being written, 2 full
    std::atomic<uint32_t> mailState;
    int32_t mailClip;
    uint32_t mailLen;
    char mail[kMail];
};

struct ClipBus::Board
{
    std::atomic<uint32_t> magic;
    uint32_t slotSize;
    Slot slots[kSlots];
};

int64_t ClipBus::nowMs()
{
    // wall clock, so separate processes agree
    return std::chrono::duration_cast<std::chrono::milliseconds> (std::chrono::system_clock::now().time_since_epoch()).count();
}

ClipBus::ClipBus()
{
    const size_t size = sizeof (Board);
#if CLIPBUS_SHM
    const int fd = shm_open (kShmName, O_RDWR | O_CREAT, 0600);
    if (fd >= 0)
    {
        struct stat st {};
        if (fstat (fd, &st) == 0 && (size_t) st.st_size < size)
            (void) ftruncate (fd, (off_t) size); // a second process racing here fails harmlessly on macOS
        if (fstat (fd, &st) == 0 && (size_t) st.st_size >= size)
        {
            void* p = mmap (nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            if (p != MAP_FAILED)
            {
                board = static_cast<Board*> (p);
                mappedSize = size;
                isShared = true;
            }
        }
        close (fd);
    }
#endif
    if (! board)
    {
        // no shared memory: instances in this process still find each other
        static Board* local = [] {
            auto* b = static_cast<Board*> (std::calloc (1, sizeof (Board)));
            return b;
        }();
        board = local;
    }
    uint32_t expected = 0;
    board->magic.compare_exchange_strong (expected, kMagic);
    if (board->magic.load() != kMagic) { board = nullptr; return; }

    juce::Random r;
    myUid = (uint64_t) r.nextInt64() | 1u;
    myRank = nowMs();
    claim();
}

ClipBus::~ClipBus()
{
    if (auto* s = mine())
    {
        uint64_t me = myUid;
        s->owner.compare_exchange_strong (me, 0);
    }
#if CLIPBUS_SHM
    if (isShared && board) munmap (board, mappedSize);
#endif
}

ClipBus::Slot* ClipBus::mine() const
{
    if (! board || slotIndex < 0) return nullptr;
    auto* s = &board->slots[slotIndex];
    return s->owner.load() == myUid ? s : nullptr;
}

const ClipBus::Slot* ClipBus::find (uint64_t uid) const
{
    if (! board || uid == 0) return nullptr;
    const auto now = nowMs();
    for (auto& s : board->slots)
        if (s.owner.load() == uid && now - s.heartbeat.load() < kAliveMs) return &s;
    return nullptr;
}

void ClipBus::claim()
{
    if (! board) return;
    const auto now = nowMs();
    for (int i = 0; i < kSlots; ++i)
    {
        auto& s = board->slots[i];
        uint64_t cur = s.owner.load();
        const bool free = cur == 0 || now - s.heartbeat.load() > kAliveMs;
        if (! free) continue;
        if (! s.owner.compare_exchange_strong (cur, myUid)) continue;
        slotIndex = i;
        s.heartbeat.store (now);
        s.rank.store (myRank);
        s.mailState.store (0);
        seqWrite (s.statusSeq, [&] {
            s.name[0] = 0; s.colour = 0; s.playClip = -1; s.playTick = -1; s.playTickStopped = -1;
            s.transportGen = 0; s.synced = 1; s.transportPlaying = 0; s.launchedClip = -1; s.queuedClip = -2; s.ownRunning = 0;
            s.clockOriginMs = -1; s.allPlayAtMs = -1; s.ownTempo = 120; s.bpm = 120; s.runStartMs = -1; });
        lastSeekGen = s.seekGen.load(); // old requests were for the slot's last owner
        lastAuditionGen = s.auditionGen;
        seqWrite (s.dataSeq, [&] { s.gen = ++myGen; s.dataLen = 0; });
        return;
    }
    slotIndex = -1; // board full: we can still read the others
}

void ClipBus::setIdentity (uint64_t uid, int64_t rank)
{
    if (uid == 0) return;
    myRank = rank;
    if (auto* s = mine())
    {
        uint64_t old = myUid;
        myUid = uid;
        if (! s->owner.compare_exchange_strong (old, uid)) { myUid = old; return; }
        s->rank.store (rank);
        s->mailState.store (0);
    }
    else
    {
        myUid = uid;
        claim();
    }
}

bool ClipBus::uidTakenByOther (uint64_t uid) const
{
    if (! board) return false;
    const auto now = nowMs();
    for (int i = 0; i < kSlots; ++i)
        if (i != slotIndex && board->slots[i].owner.load() == uid && now - board->slots[i].heartbeat.load() < kAliveMs)
            return true;
    return false;
}

void ClipBus::publishStatus (const Status& st)
{
    auto* s = mine();
    if (! s)
    {
        claim(); // our slot was taken over after a long stall
        s = mine();
        if (! s) return;
    }
    s->heartbeat.store (nowMs());
    const auto utf8 = st.trackName.toStdString();
    seqWrite (s->statusSeq, [&] {
        std::memset (s->name, 0, kName);
        std::memcpy (s->name, utf8.data(), std::min (utf8.size(), kName - 1));
        s->colour = st.colour;
        s->playClip = st.playClip;
        s->playTick = st.playTick;
        s->playTickStopped = st.playTickStopped;
        s->transportGen = st.transportGen;
        s->synced = st.synced ? 1 : 0;
        s->transportPlaying = st.transportPlaying ? 1 : 0;
        s->launchedClip = st.launchedClip;
        s->queuedClip = st.queuedClip;
        s->ownRunning = st.running ? 1 : 0;
        s->clockOriginMs = st.clockOriginMs;
        s->allPlayAtMs = st.allPlayAtMs;
        s->ownTempo = st.ownTempo;
        s->bpm = st.bpm;
        s->runStartMs = st.runStartMs;
    });
}

void ClipBus::requestSeek (uint64_t toUid, double tick)
{
    if (! board) return;
    for (auto& s : board->slots)
        if (s.owner.load() == toUid)
        {
            s.seekTick.store (tick);
            s.seekGen.fetch_add (1);
            return;
        }
}

bool ClipBus::takeSeek (double& tick)
{
    auto* s = mine();
    if (! s) return false;
    const auto g = s->seekGen.load();
    if (g == lastSeekGen) return false;
    lastSeekGen = g;
    tick = s->seekTick.load();
    return true;
}

void ClipBus::publishProject (const std::string& text)
{
    auto* s = mine();
    if (! s) return;
    const auto z = gzip (text);
    const bool fits = z.size() <= kData;
    seqWrite (s->dataSeq, [&] {
        s->gen = ++myGen;
        s->dataLen = fits ? (uint32_t) z.size() : 0;
        if (fits) std::memcpy (s->data, z.data(), z.size());
    });
}

std::vector<ClipBus::Peer> ClipBus::peers() const
{
    std::vector<Peer> out;
    if (! board) return out;
    const auto now = nowMs();
    for (int i = 0; i < kSlots; ++i)
    {
        const auto& s = board->slots[i];
        const auto uid = s.owner.load();
        if (uid == 0 || uid == myUid || now - s.heartbeat.load() >= kAliveMs) continue;
        Peer p;
        p.uid = uid;
        p.rank = s.rank.load();
        char name[kName];
        uint32_t colour = 0;
        int32_t clip = -1;
        double tick = -1, stoppedTick = -1;
        uint32_t tgen = 0;
        uint8_t synced = 1, tplaying = 0, running = 0;
        int32_t launched = -1, queued = -2;
        double origin = -1, allAt = -1, bpm = 120, nowBpm = 120, runStart = -1;
        if (! seqRead (s.statusSeq, [&] {
                std::memcpy (name, s.name, kName); colour = s.colour; clip = s.playClip; tick = s.playTick;
                stoppedTick = s.playTickStopped; tgen = s.transportGen; synced = s.synced; tplaying = s.transportPlaying;
                launched = s.launchedClip; queued = s.queuedClip; running = s.ownRunning;
                origin = s.clockOriginMs; allAt = s.allPlayAtMs; bpm = s.ownTempo; nowBpm = s.bpm; runStart = s.runStartMs; }))
            continue;
        p.status.playTickStopped = stoppedTick;
        p.status.transportGen = tgen;
        p.status.synced = synced != 0;
        p.status.transportPlaying = tplaying != 0;
        p.status.launchedClip = launched;
        p.status.queuedClip = queued;
        p.status.running = running != 0;
        p.status.clockOriginMs = origin;
        p.status.allPlayAtMs = allAt;
        p.status.ownTempo = bpm;
        p.status.bpm = nowBpm;
        p.status.runStartMs = runStart;
        name[kName - 1] = 0;
        p.status.trackName = juce::String::fromUTF8 (name);
        p.status.colour = colour;
        p.status.playClip = clip;
        p.status.playTick = tick;
        uint32_t gen = 0;
        seqRead (s.dataSeq, [&] { gen = s.gen; });
        p.gen = gen;
        out.push_back (p);
    }
    return out;
}

bool ClipBus::readProject (uint64_t uid, uint32_t& gen, std::string& text) const
{
    const auto* s = find (uid);
    if (! s) return false;
    std::string z;
    uint32_t g = 0;
    if (! seqRead (s->dataSeq, [&] {
            g = s->gen;
            const auto len = std::min<size_t> (s->dataLen, kData);
            z.assign (s->data, len);
        }))
        return false;
    if (z.empty()) return false;
    gen = g;
    text = gunzip (z.data(), z.size());
    return ! text.empty();
}

void ClipBus::setRank (uint64_t uid, int64_t rank)
{
    if (uid == myUid) myRank = rank;
    if (auto* s = const_cast<Slot*> (find (uid))) s->rank.store (rank);
    else if (auto* m = mine(); m && uid == myUid) m->rank.store (rank);
}

int64_t ClipBus::sharedRank() const
{
    if (auto* s = mine()) return s->rank.load();
    return myRank;
}

bool ClipBus::sendEdit (uint64_t toUid, int clip, const std::string& scoreText)
{
    auto* s = const_cast<Slot*> (find (toUid));
    if (! s) return false;
    const auto z = gzip (scoreText);
    if (z.size() > kMail) return true; // far too big: dropped rather than retried forever
    uint32_t empty = 0;
    if (! s->mailState.compare_exchange_strong (empty, 1)) return false;
    s->mailClip = clip;
    s->mailLen = (uint32_t) z.size();
    std::memcpy (s->mail, z.data(), z.size());
    s->mailState.store (2, std::memory_order_release);
    return true;
}

bool ClipBus::peekEdit (int& clip, std::string& scoreText) const
{
    auto* s = mine();
    if (! s || s->mailState.load (std::memory_order_acquire) != 2) return false;
    clip = s->mailClip;
    scoreText = gunzip (s->mail, std::min<size_t> (s->mailLen, kMail));
    return true;
}

void ClipBus::requestAudition (uint64_t toUid, const std::vector<int>& notes, int channel)
{
    auto* s = const_cast<Slot*> (find (toUid));
    if (! s || notes.empty()) return;
    seqWrite (s->auditionSeq, [&] {
        s->auditionChannel = channel;
        s->auditionCount = (int32_t) std::min<size_t> (notes.size(), 16);
        for (int i = 0; i < s->auditionCount; ++i) s->auditionNotes[i] = notes[(size_t) i];
        s->auditionGen++;
    });
}

bool ClipBus::takeAudition (std::vector<int>& notes, int& channel)
{
    auto* s = mine();
    if (! s) return false;
    uint32_t gen = 0;
    int32_t count = 0, ch = 1;
    int32_t n[16] {};
    if (! seqRead (s->auditionSeq, [&] {
            gen = s->auditionGen; ch = s->auditionChannel; count = std::clamp (s->auditionCount, 0, 16);
            std::memcpy (n, s->auditionNotes, sizeof (n)); }))
        return false;
    if (gen == lastAuditionGen) return false;
    lastAuditionGen = gen;
    notes.assign (n, n + count);
    channel = ch;
    return count > 0;
}

void ClipBus::finishEdit()
{
    if (auto* s = mine()) s->mailState.store (0, std::memory_order_release);
}
