#include "SharedMemoryBus.h"
#include <cstring>
#include <new>

namespace arrangemix
{

SharedMemoryBus::SharedMemoryBus()
{
    const auto busFile = juce::File::getSpecialLocation(juce::File::tempDirectory)
                             .getChildFile("PlasticGen_SongBus_v3.bin");

    juce::InterProcessLock initLock("PlasticGen_SharedBus_InitLock_v3");
    const juce::InterProcessLock::ScopedLockType sl(initLock);

    const int64_t requiredSize = static_cast<int64_t>(sizeof(SharedSongMemory));
    bool needZeroInit = false;

    if (!busFile.existsAsFile() || busFile.getSize() != requiredSize)
    {
        busFile.deleteFile();
        busFile.create();
        if (auto out = busFile.createOutputStream())
        {
            out->writeRepeatedByte(0, static_cast<size_t>(requiredSize));
            out->flush();
        }
        needZeroInit = true;
    }

    mappedFile = std::make_unique<juce::MemoryMappedFile>(
        busFile, juce::MemoryMappedFile::AccessMode::readWrite, false);

    if (mappedFile && mappedFile->getData() != nullptr && mappedFile->getSize() >= sizeof(SharedSongMemory))
    {
        memory = reinterpret_cast<SharedSongMemory*>(mappedFile->getData());
        if (needZeroInit || memory->magic.load() != kBusMagic || memory->version.load() != kBusVersion)
        {
            new (memory) SharedSongMemory();
            memory->selectedGenre.store(static_cast<int>(Genre::Pop));
            memory->selectedPurpose.store(static_cast<int>(UsePurpose::Streaming));
            memory->captureAllBars.store(4);
            memory->composePlan.songBpm.store(120.0);
            memory->version.store(kBusVersion);
            memory->magic.store(kBusMagic);
        }
    }
}

int SharedMemoryBus::claimSlaveSlot(const juce::String& initialName)
{
    if (!memory) return -1;

    pruneStaleSlaves(5000);
    const int64_t now = juce::Time::currentTimeMillis();

    for (int i = 0; i < kMaxSlaves; ++i)
    {
        auto& s = memory->slaves[static_cast<size_t>(i)];
        int expected = 0;
        if (s.active.compare_exchange_strong(expected, 1))
        {
            s.lastHeartbeatMs.store(now);
            s.role.store(static_cast<int>(TrackRole::Auto));
            s.mode.store(static_cast<int>(SlaveMode::AudioAndMidi));
            s.rmsDb.store(-100.0f);
            s.peakDb.store(-100.0f);
            s.bandSubDb.store(-100.0f);
            s.bandLowMidDb.store(-100.0f);
            s.bandHighMidDb.store(-100.0f);
            s.bandHighDb.store(-100.0f);
            s.stereoWidth.store(0.0f);
            s.stereoCorrelation.store(1.0f);
            s.hasSeenMidi.store(false);
            s.highestSectionSeen.store(-1);
            s.clipCaptureState.store(0);
            s.clipBars.store(4);
            s.clipBarsCaptured.store(0.0f);
            s.hasAudioClip.store(false);
            s.clipMidiCount.store(0);
            s.hasPreviousTake.store(false);
            s.previousMidiCount.store(0);
            s.previousClipBars.store(4);
            for (int sec = 0; sec < kMaxSections; ++sec)
            {
                s.sectionEnergy[static_cast<size_t>(sec)].store(0.0f);
                s.sectionMidiDensity[static_cast<size_t>(sec)].store(0.0f);
                s.sectionAvgPitch[static_cast<size_t>(sec)].store(0.0f);
            }
            s.cmdGainTrimDb.store(0.0f);
            s.cmdLowMidCutDb.store(0.0f);
            s.cmdHighShelfDb.store(0.0f);
            s.cmdStereoWidthScale.store(1.0f);
            s.cmdEnableMasterLimiter.store(false);

            setSlaveTrackName(i, initialName.isNotEmpty() ? initialName : ("Channel " + juce::String(i + 1)));
            return i;
        }
    }
    return -1;
}

void SharedMemoryBus::releaseSlaveSlot(int slotId)
{
    if (!memory || slotId < 0 || slotId >= kMaxSlaves) return;
    memory->slaves[static_cast<size_t>(slotId)].active.store(0);
}

void SharedMemoryBus::setSlaveTrackName(int slotId, const juce::String& name)
{
    if (!memory || slotId < 0 || slotId >= kMaxSlaves || name.isEmpty()) return;
    auto& s = memory->slaves[static_cast<size_t>(slotId)];
    const auto utf8 = name.toUTF8();
    std::strncpy(s.trackName, utf8.getAddress(), sizeof(s.trackName) - 1);
    s.trackName[sizeof(s.trackName) - 1] = static_cast<char>(0);
    s.nameVersion.fetch_add(1);
}

juce::String SharedMemoryBus::getSlaveTrackName(int slotId) const
{
    if (!memory || slotId < 0 || slotId >= kMaxSlaves) return {};
    return juce::String::fromUTF8(memory->slaves[static_cast<size_t>(slotId)].trackName);
}

void SharedMemoryBus::pruneStaleSlaves(int64_t timeoutMs)
{
    if (!memory) return;
    const int64_t now = juce::Time::currentTimeMillis();
    for (auto& s : memory->slaves)
    {
        if (s.active.load() == 1)
        {
            const int64_t hb = s.lastHeartbeatMs.load();
            if (hb > 0 && (now - hb) > timeoutMs)
                s.active.store(0);
        }
    }
}

void SharedMemoryBus::clearTimeline()
{
    if (!memory) return;
    for (auto& s : memory->slaves)
    {
        s.highestSectionSeen.store(-1);
        for (int sec = 0; sec < kMaxSections; ++sec)
        {
            s.sectionEnergy[static_cast<size_t>(sec)].store(0.0f);
            s.sectionMidiDensity[static_cast<size_t>(sec)].store(0.0f);
            s.sectionAvgPitch[static_cast<size_t>(sec)].store(0.0f);
        }
    }
}

juce::File SharedMemoryBus::getClipAudioTempFile(int slotId)
{
    return juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("PlasticGen_Clip_Slot_" + juce::String(slotId) + ".wav");
}

} // namespace arrangemix