#pragma once
#include "SharedMemoryBus.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace arrangemix
{

class SongComposer
{
public:
    static void composeWholeSong(SharedMemoryBus& bus, Genre genre, ComposeTemplate tmpl);

    // Exports a single Slave's full composed song track (.mid or .wav) to destDir
    static juce::File exportSingleSlaveClip(SharedMemoryBus& bus, int slotId, const juce::File& destDir);

    // Exports all composed MIDI & Audio tracks + a Master Tempo/Marker MIDI file
    static juce::StringArray exportAllComposedClips(SharedMemoryBus& bus, const juce::File& destDir);

private:
    static TrackRole resolveRole(const SlaveSharedSlot& s);
    static uint8_t computeMaskForRole(Genre genre, TrackRole role, ComposeSectionType sec, int occurrenceIndex);
};

} // namespace arrangemix
