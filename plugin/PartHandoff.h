// Spreading an imported file's parts over new Bitwig tracks.
// The companion Bitwig extension (bitwig-extension/) listens on a local port. The importing instance
// keeps the first part, writes each other part to a waiting file and asks the extension for one new
// instrument track per part at the end of the track list, each with this plug-in on it and no
// instrument. Every new instance takes the oldest waiting part when it starts (claimPendingPart).
#pragma once

#include "staffpaper/Project.h"

#include <juce_core/juce_core.h>

#include <optional>
#include <string>
#include <vector>

namespace PartHandoff
{
constexpr int kPort = 47391;
constexpr int kMaxAgeSeconds = 180; // a waiting part nobody took in time is dropped

struct Part
{
    std::string name;
    staffpaper::Project project;
};

// True when the extension took the request (the parts then wait for their new instances).
// False (nothing left behind) when the extension isn't running.
bool sendToNewTracks (const std::vector<Part>& parts);

// The oldest waiting part, removed from the queue so no other instance takes it.
std::optional<staffpaper::Project> claimPendingPart();
} // namespace PartHandoff
