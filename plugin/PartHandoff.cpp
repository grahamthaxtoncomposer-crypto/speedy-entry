#include "PartHandoff.h"

namespace PartHandoff
{
namespace
{
juce::File queueFolder()
{
    return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("F--k you, Piano Roll! parts");
}

bool sendMessage (const juce::String& text)
{
    juce::StreamingSocket s;
    if (! s.connect ("127.0.0.1", kPort, 600)) return false;
    // the extension's socket reads messages with a 4-byte big-endian length in front
    const auto utf8 = text.toStdString();
    const auto n = (uint32_t) utf8.size();
    const unsigned char head[4] = { (unsigned char) (n >> 24), (unsigned char) (n >> 16), (unsigned char) (n >> 8), (unsigned char) n };
    const bool ok = s.write (head, 4) == 4 && s.write (utf8.data(), (int) n) == (int) n;
    s.close();
    return ok;
}
} // namespace

bool sendToNewTracks (const std::vector<Part>& parts)
{
    if (parts.empty()) return true;
    auto dir = queueFolder();
    dir.createDirectory();
    const auto stamp = juce::String (juce::Time::currentTimeMillis());
    juce::Array<juce::File> written;
    juce::String msg ("addTracks");
    for (size_t i = 0; i < parts.size(); ++i)
    {
        auto f = dir.getChildFile (stamp + "-" + juce::String ((int) i).paddedLeft ('0', 3) + ".part");
        if (! f.replaceWithText (juce::String::fromUTF8 (parts[i].project.toText().c_str())))
        {
            for (auto& w : written) w.deleteFile();
            return false;
        }
        written.add (f);
        msg << "\n" << juce::String::fromUTF8 (parts[i].name.c_str()).replaceCharacters ("\r\n", "  ");
    }
    if (sendMessage (msg)) return true;
    for (auto& w : written) w.deleteFile();
    return false;
}

std::optional<staffpaper::Project> claimPendingPart()
{
    const auto dir = queueFolder();
    if (! dir.isDirectory()) return std::nullopt;
    auto files = dir.findChildFiles (juce::File::findFiles, false, "*.part");
    files.sort(); // names start with the time, then the part's number
    const auto now = juce::Time::getCurrentTime();
    for (auto& f : files)
    {
        if ((now - f.getLastModificationTime()).inSeconds() > kMaxAgeSeconds) { f.deleteFile(); continue; }
        // moving the file first makes it ours: another instance starting at the same moment can't take it too
        auto mine = f.withFileExtension ("taken" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
        if (! f.moveFileTo (mine)) continue;
        const auto text = mine.loadFileAsString().toStdString();
        mine.deleteFile();
        staffpaper::Project p;
        if (staffpaper::Project::fromText (text, p)) return p;
    }
    return std::nullopt;
}
} // namespace PartHandoff
