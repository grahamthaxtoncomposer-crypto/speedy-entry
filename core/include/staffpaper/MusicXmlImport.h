// MusicXML import (partwise, as Dorico, Sibelius, MuseScore and Finale write it).
// Each part becomes its own score (two staves for a piano-style part). What the
// plugin has no place for (lyrics, chord symbols, layout, page settings...) is skipped.
#pragma once

#include "staffpaper/Score.h"

#include <string>
#include <vector>

namespace staffpaper
{

struct ImportedPart
{
    std::string id, name;
    Score score;
};

struct MusicXmlFile
{
    std::string title;
    double tempo = 0;  // first tempo mark in quarter notes per minute, 0 = none
    std::vector<ImportedPart> parts;
    std::string error; // set when nothing could be read
};

MusicXmlFile fromMusicXml (const std::string& xml);

// The score file named in a compressed .mxl's META-INF/container.xml ("" if none).
std::string musicXmlRootFile (const std::string& containerXml);

} // namespace staffpaper
