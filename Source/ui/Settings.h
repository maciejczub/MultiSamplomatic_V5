#pragma once
#include <JuceHeader.h>

namespace ui
{
// The user's own file for the size of the window and the like. Never part of a project.
inline juce::PropertiesFile::Options settingsOptions()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "MultiSamplomatic V5"; // the former name, which keeps the settings made before
    o.filenameSuffix = "settings";
    o.folderName = "Open Audio Tools";
    return o;
}
}
