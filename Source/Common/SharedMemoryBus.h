#pragma once
#include "MixModels.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

namespace arrangemix
{

constexpr uint32_t kBusMagic = 0x41524D58; // "ARMX"
constexpr uint32_t kBusVersion = 2;

struct SlaveSharedSlot
{
    // 0 = free, 1 = occupied
    std::atomic<int> active { 0 };
    std::atomic<int64_t> lastHeartbeatMs { 0 };

    std::atomic<int> role { static_cast<int>(TrackRole::Auto) };
    std::atomic<int> mode { static_cast<int>(SlaveMode::AudioAndMidi) };

    char trackName[64] {};
    std::atomic<uint32_t> nameVersion { 0 };

    // Telemetry written ONLY by this Slave
    std::atomic<float> rmsDb { -100.0f };
    std::atomic<float> peakDb { -100.0f };
    std::atomic<float> bandSubDb { -100.0f };
    std::atomic<float> bandLowMidDb { -100.0f };
    std::atomic<float> bandHighMidDb { -100.0f };
    std::atomic<float> bandHighDb { -100.0f };
    std::atomic<float> stereoWidth { 0.0f };
    std::atomic<float> stereoCorrelation { 1.0f };

    std::atomic<float> midiNotesPerSec { 0.0f };
    std::atomic<float> midiAvgPitch { 60.0f };
    std::atomic<float> midiPolyphony { 0.0f };
    std::atomic<float> midiAvgVelocity { 0.0f };
    std::atomic<bool> hasSeenMidi { false };

    // 4-Bar Section Arrangement Timeline
    std::array<std::atomic<float>, kMaxSections> sectionEnergy {};
    std::array<std::atomic<float>, kMaxSections> sectionMidiDensity {};
    std::array<std::atomic<float>, kMaxSections> sectionAvgPitch {};
    std::atomic<int> highestSectionSeen { -1 };

    // Correction Commands written ONLY by the Master Plugin
    std::atomic<float> cmdGainTrimDb { 0.0f };
    std::atomic<float> cmdLowMidCutDb { 0.0f };
    std::atomic<float> cmdHighShelfDb { 0.0f };
    std::atomic<float> cmdStereoWidthScale { 1.0f };
    std::atomic<float> cmdMasterCeilingDb { -1.0f };
    std::atomic<bool> cmdEnableMasterLimiter { false };
};

struct SharedSongMemory
{
    std::atomic<uint32_t> magic { 0 };
    std::atomic<uint32_t> version { 0 };

    // Master Plugin Heartbeat & Global Controls
    std::atomic<int64_t> masterHeartbeatMs { 0 };
    std::atomic<int> selectedGenre { static_cast<int>(Genre::Pop) };
    std::atomic<int> selectedPurpose { static_cast<int>(UsePurpose::Streaming) };
    std::atomic<bool> globalAutoCorrect { false };

    std::array<SlaveSharedSlot, kMaxSlaves> slaves {};
};

static_assert(std::atomic<float>::is_always_lock_free, "atomic<float> must be lock-free");
static_assert(std::atomic<int>::is_always_lock_free, "atomic<int> must be lock-free");
static_assert(std::atomic<int64_t>::is_always_lock_free, "atomic<int64_t> must be lock-free");

class SharedMemoryBus
{
public:
    SharedMemoryBus();
    ~SharedMemoryBus() = default;

    bool isConnected() const noexcept { return memory != nullptr; }
    SharedSongMemory* getMemory() noexcept { return memory; }
    const SharedSongMemory* getMemory() const noexcept { return memory; }

    // Slave helpers
    int claimSlaveSlot(const juce::String& initialName);
    void releaseSlaveSlot(int slotId);
    void setSlaveTrackName(int slotId, const juce::String& name);
    juce::String getSlaveTrackName(int slotId) const;

    // Clears dead/crashed slots whose heartbeat is older than timeoutMs
    void pruneStaleSlaves(int64_t timeoutMs = 4500);
    void clearTimeline();

private:
    std::unique_ptr<juce::MemoryMappedFile> mappedFile;
    SharedSongMemory* memory = nullptr;
};

} // namespace arrangemix