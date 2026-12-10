#pragma once
#include <juce_core/juce_core.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <vector>

/**
    Shared analysis model: enums, genre profiles, use-purpose loudness targets
    and the suggestion item that the Master publishes to its editor.

    NOTE: recovered from the call sites in MasterProcessor / SlaveProcessor /
    MasterEditor. Names and members are exactly what those files reference, but
    the numeric thresholds below are plausible defaults, not the originals.
*/
namespace arrangemix
{

//==============================================================================
constexpr int kMaxSlaves   = 16;
constexpr int kMaxSections = 32; // 4-bar sections -> 128 bars

//==============================================================================
enum class TrackRole
{
    Auto = 0,
    KickDrums,
    BassSub,
    ChordsKeys,
    LeadSynth,
    Vocals,
    FXAmbience,
    MasterBus
};

enum class SlaveMode
{
    AudioAndMidi = 0,
    MidiTapPreFX,
    MasterBusOutput
};

enum class Genre
{
    Pop = 0,
    House,
    Trance,
    Techno,
    HipHop,
    DrumAndBass,
    Rock,
    Ambient
};

enum class UsePurpose
{
    Streaming = 0,
    Club,
    Broadcast,
    RoughDemo
};

//==============================================================================
inline juce::StringArray getGenreNames()
{
    return { "Pop", "House", "Trance", "Techno", "Hip-Hop", "Drum & Bass", "Rock", "Ambient" };
}

/** Per-genre spectral / dynamic targets used by the Master analysis. */
struct GenreProfile
{
    const char* name            = "Pop";
    float maxLowMidMudDb        = -22.0f; // 100-400 Hz ceiling before de-masking
    float targetSubRatio        = 0.22f;
    float targetLowMidRatio     = 0.28f;
    float targetAirRatio        = 0.12f;
    float idealCrestDb          = 10.0f;
    bool  requiresTightMonoSub  = true;
};

inline GenreProfile getGenreProfile(Genre g)
{
    switch (g)
    {
        case Genre::Pop:         return { "Pop",         -22.0f, 0.22f, 0.28f, 0.13f, 10.0f, true  };
        case Genre::House:       return { "House",       -21.0f, 0.26f, 0.27f, 0.12f,  9.0f, true  };
        case Genre::Trance:      return { "Trance",      -20.0f, 0.25f, 0.26f, 0.14f,  9.0f, true  };
        case Genre::Techno:      return { "Techno",      -20.0f, 0.27f, 0.25f, 0.13f,  8.0f, true  };
        case Genre::HipHop:      return { "Hip-Hop",     -18.0f, 0.32f, 0.29f, 0.10f, 11.0f, true  };
        case Genre::DrumAndBass: return { "Drum & Bass", -19.0f, 0.30f, 0.24f, 0.12f,  8.0f, true  };
        case Genre::Rock:        return { "Rock",        -23.0f, 0.20f, 0.30f, 0.14f, 12.0f, false };
        case Genre::Ambient:     return { "Ambient",     -26.0f, 0.18f, 0.26f, 0.16f, 14.0f, false };
    }
    return { "Pop", -22.0f, 0.22f, 0.28f, 0.13f, 10.0f, true };
}

/** Loudness target per intended use. */
struct PurposeTarget
{
    const char* name         = "Streaming (-14 LUFS)";
    float targetLufsApprox   = -14.0f;
    float limiterCeilingDb   = -1.0f;
};

inline PurposeTarget getPurposeTarget(UsePurpose p)
{
    switch (p)
    {
        case UsePurpose::Streaming: return { "Streaming (-14 LUFS)", -14.0f, -1.0f };
        case UsePurpose::Club:      return { "Club / DJ (-7 LUFS)",   -7.0f, -0.3f };
        case UsePurpose::Broadcast: return { "Broadcast (-23 LUFS)", -23.0f, -2.0f };
        case UsePurpose::RoughDemo: return { "Rough Demo (-12 LUFS)",-12.0f, -1.0f };
    }
    return { "Streaming (-14 LUFS)", -14.0f, -1.0f };
}

//==============================================================================
struct SuggestionItem
{
    enum class Category
    {
        Arrangement = 0,
        Mixing,
        Mastering
    };

    Category category = Category::Arrangement;
    juce::String title;
    juce::String detail;
};

using SuggestionList = std::vector<SuggestionItem>;

} // namespace arrangemix
