#pragma once
#include "MixModels.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

namespace arrangemix
{

constexpr uint32_t kBusMagic = 0x41524D58; // "ARMX"
constexpr uint32_t kBusVersion = 3;

struct SlaveSharedSlot
{
    std::atomic<int> active { 0 };
    std::atomic<int64_t> lastHeartbeatMs { 0 };

    std::atomic<int> role { static_cast<int>(TrackRole::Auto) };
    std::atomic<int> mode { static_cast<int>(SlaveMode::AudioAndMidi) };

    char trackName[64] {};
    std::atomic<uint32_t> nameVersion { 0 };

    // Live Telemetry (Slave -> Master)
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

    // 4-Bar Analysis Timeline
    std::array<std::atomic<float>, kMaxSections> sectionEnergy {};
    std::array<std::atomic<float>, kMaxSections> sectionMidiDensity {};
    std::array<std::atomic<float>, kMaxSections> sectionAvgPitch {};
    std::atomic<int> highestSectionSeen { -1 };

    // Captured Clip Data (Slave -> Master for Compose & Export)
    std::atomic<int> clipCaptureState { 0 }; // 0=Empty, 1=Armed, 2=Recording, 3=Ready
    std::atomic<int> clipBars { 4 };
    std::atomic<float> clipBarsCaptured { 0.0f }; // progress of the take in bars
    std::atomic<bool> hasAudioClip { false };
    std::atomic<int> clipMidiCount { 0 };
    std::array<CapturedMidiEvent, kMaxClipMidiEvents> clipMidi {};

    // Previous take, kept so a fresh capture can be undone (Master -> Slave).
    std::atomic<bool> hasPreviousTake { false };
    std::atomic<int> previousMidiCount { 0 };
    std::atomic<int> previousClipBars { 4 };
    std::array<CapturedMidiEvent, kMaxClipMidiEvents> previousMidi {};
    std::atomic<uint32_t> restoreTakeSeq { 0 }; // Master bumps to request a restore

    // Correction Commands (Master -> Slave)
    std::atomic<float> cmdGainTrimDb { 0.0f };
    std::atomic<float> cmdLowMidCutDb { 0.0f };
    std::atomic<float> cmdHighShelfDb { 0.0f };
    std::atomic<float> cmdStereoWidthScale { 1.0f };
    std::atomic<float> cmdMasterCeilingDb { -1.0f };
    std::atomic<bool> cmdEnableMasterLimiter { false };
};

struct ComposeSectionSlot
{
    std::atomic<int> type { static_cast<int>(ComposeSectionType::Intro) };
    std::atomic<int> startBar { 0 };
    std::atomic<int> lengthBars { 8 };
    std::array<std::atomic<uint8_t>, kMaxSlaves> slaveFlags {};
};

struct SongArrangementPlan
{
    std::atomic<bool> liveComposePlayback { false };
    std::atomic<double> songBpm { 120.0 };
    std::atomic<int> numSections { 0 };
    std::atomic<int> totalBars { 0 };
    std::array<ComposeSectionSlot, kMaxComposeSections> sections {};
};

struct SharedSongMemory
{
    std::atomic<uint32_t> magic { 0 };
    std::atomic<uint32_t> version { 0 };

    std::atomic<int64_t> masterHeartbeatMs { 0 };
    std::atomic<int> selectedGenre { static_cast<int>(Genre::Pop) };
    std::atomic<int> selectedPurpose { static_cast<int>(UsePurpose::Streaming) };
    std::atomic<bool> globalAutoCorrect { false };

    // Incremented by Master to arm all Slaves simultaneously
    std::atomic<uint32_t> captureAllCommandSeq { 0 };
    std::atomic<int> captureAllBars { 4 };

    SongArrangementPlan composePlan;
    std::array<SlaveSharedSlot, kMaxSlaves> slaves {};
};

static_assert(std::atomic<float>::is_always_lock_free, "atomic<float> must be lock-free");
static_assert(std::atomic<int>::is_always_lock_free, "atomic<int> must be lock-free");
static_assert(std::atomic<uint8_t>::is_always_lock_free, "atomic<uint8_t> must be lock-free");

class SharedMemoryBus
{
public:
    SharedMemoryBus();
    ~SharedMemoryBus() = default;

    bool isConnected() const noexcept { return memory != nullptr; }
    SharedSongMemory* getMemory() noexcept { return memory; }
    const SharedSongMemory* getMemory() const noexcept { return memory; }

    int claimSlaveSlot(const juce::String& initialName);
    void releaseSlaveSlot(int slotId);
    void setSlaveTrackName(int slotId, const juce::String& name);
    juce::String getSlaveTrackName(int slotId) const;

    void pruneStaleSlaves(int64_t timeoutMs = 5000);
    void clearTimeline();

    static juce::File getClipAudioTempFile(int slotId);

private:
    std::unique_ptr<juce::MemoryMappedFile> mappedFile;
    SharedSongMemory* memory = nullptr;
};

} // namespace arrangemix