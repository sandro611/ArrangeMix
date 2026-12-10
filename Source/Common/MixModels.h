#pragma once
#include <juce_core/juce_core.h>
#include <cstdint>

namespace arrangemix
{

constexpr int kMaxSlaves = 64;
constexpr int kMaxSections = 64;         // 64 x 4-bar blocks = 256 bars
constexpr int kMaxComposeSections = 12;
constexpr int kMaxClipMidiEvents = 256;

enum class Genre : int
{
    Rock = 0, Pop, Electronic, Techno, House, Trance,
    RnB, Dubstep, DrumAndBass, Electro, HipHop, Hardcore
};

enum class UsePurpose : int
{
    Streaming = 0, Club, Broadcast, Demo
};

enum class TrackRole : int
{
    Auto = 0, KickDrums, BassSub, ChordsKeys,
    LeadSynth, Vocals, FXAmbience, MasterBus
};

enum class SlaveMode : int
{
    AudioAndMidi = 0, MidiTapPreFX, MasterBusOutput
};

enum class ComposeTemplate : int
{
    QuickSketch = 0,  // 32 bars
    StandardSong,     // 64 bars
    ClubExtended      // 96 bars
};

enum class ComposeSectionType : int
{
    Intro = 0,
    Verse,
    Build,
    DropChorus,
    Breakdown,
    Outro
};

// Bitmask flags per Slave per Compose Section
namespace SectionFlags
{
    constexpr uint8_t Active      = 1 << 0; // Clip plays in this section
    constexpr uint8_t BuildHPF    = 1 << 1; // 320 Hz build sweep filter
    constexpr uint8_t OctaveLift  = 1 << 2; // +12 semitones MIDI variation
    constexpr uint8_t PreDropMute = 1 << 3; // Mute final bar of section for transition impact
}

struct CapturedMidiEvent
{
    float startBeat = 0.0f;
    float durationBeats = 0.25f;
    uint8_t note = 60;
    uint8_t velocity = 100;
    uint8_t channel = 1;
    uint8_t reserved = 0;
};

struct GenreTargetProfile
{
    const char* name;
    float targetSubRatio;
    float targetLowMidRatio;
    float targetHighMidRatio;
    float targetAirRatio;
    float idealCrestDb;
    float maxLowMidMudDb;
    bool requiresTightMonoSub;
};

inline GenreTargetProfile getGenreProfile(Genre g)
{
    switch (g)
    {
        case Genre::Rock:        return { "Rock",        0.21f, 0.24f, 0.35f, 0.20f, 10.0f, -19.0f, false };
        case Genre::Pop:         return { "Pop",         0.27f, 0.20f, 0.28f, 0.25f,  9.0f, -20.5f, true  };
        case Genre::Electronic:  return { "Electronic",  0.32f, 0.18f, 0.25f, 0.25f,  7.5f, -21.0f, true  };
        case Genre::Techno:      return { "Techno",      0.37f, 0.19f, 0.22f, 0.22f,  7.0f, -21.5f, true  };
        case Genre::House:       return { "House",       0.34f, 0.18f, 0.24f, 0.24f,  7.5f, -21.0f, true  };
        case Genre::Trance:      return { "Trance",      0.31f, 0.17f, 0.26f, 0.26f,  7.0f, -21.5f, true  };
        case Genre::RnB:         return { "R&B",         0.33f, 0.21f, 0.24f, 0.22f,  9.0f, -20.0f, true  };
        case Genre::Dubstep:     return { "Dubstep",     0.38f, 0.17f, 0.24f, 0.21f,  5.5f, -22.0f, true  };
        case Genre::DrumAndBass: return { "Drum & Bass", 0.36f, 0.17f, 0.24f, 0.23f,  6.0f, -21.5f, true  };
        case Genre::Electro:     return { "Electro",     0.33f, 0.18f, 0.25f, 0.24f,  6.5f, -21.0f, true  };
        case Genre::HipHop:      return { "Hip-Hop",     0.37f, 0.20f, 0.22f, 0.21f,  8.0f, -20.5f, true  };
        case Genre::Hardcore:    return { "Hardcore",    0.34f, 0.21f, 0.26f, 0.19f,  5.0f, -21.0f, true  };
        default:                 return { "Pop",         0.27f, 0.20f, 0.28f, 0.25f,  9.0f, -20.5f, true  };
    }
}

inline juce::StringArray getGenreNames()
{
    return {
        "Rock", "Pop", "Electronic", "Techno", "House", "Trance",
        "R&B", "Dubstep", "Drum & Bass", "Electro", "Hip-Hop", "Hardcore"
    };
}

inline const char* getSectionName(ComposeSectionType t)
{
    switch (t)
    {
        case ComposeSectionType::Intro:      return "Intro";
        case ComposeSectionType::Verse:      return "Verse";
        case ComposeSectionType::Build:      return "Build";
        case ComposeSectionType::DropChorus: return "Drop/Chorus";
        case ComposeSectionType::Breakdown:  return "Breakdown";
        case ComposeSectionType::Outro:      return "Outro";
        default:                             return "Section";
    }
}

struct PurposeTarget
{
    const char* name;
    float targetLufsApprox;
    float limiterCeilingDb;
};

inline PurposeTarget getPurposeTarget(UsePurpose p)
{
    switch (p)
    {
        case UsePurpose::Club:      return { "Club / DJ (-7 LUFS)",    -7.0f,  -0.3f };
        case UsePurpose::Broadcast: return { "Broadcast (-23 LUFS)",  -23.0f,  -1.0f };
        case UsePurpose::Demo:      return { "Rough Demo (-12 LUFS)", -12.0f,  -0.5f };
        case UsePurpose::Streaming:
        default:                    return { "Streaming (-14 LUFS)",  -14.0f,  -1.0f };
    }
}

struct SuggestionItem
{
    enum class Category { Arrangement, Mixing, Mastering };
    Category category;
    juce::String title;
    juce::String detail;
};

} // namespace arrangemix
