#include "MasterProcessor.h"
#include "MasterEditor.h"
#include <cmath>
#include <algorithm>
#include "../PlasticGenPlugin.h"
#include "Common/SongComposer.h"

MasterAudioProcessor::MasterAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "MASTER_PARAMS", createParameterLayout())
{
    apvts.addParameterListener("genre", this);
    apvts.addParameterListener("purpose", this);
    apvts.addParameterListener("autocorrect", this);
    apvts.addParameterListener("liveanalyze", this);

    if (auto* mem = bus.getMemory())
    {
        mem->masterHeartbeatMs.store(juce::Time::currentTimeMillis());
        mem->selectedGenre.store(static_cast<int>(*apvts.getRawParameterValue("genre")));
        mem->selectedPurpose.store(static_cast<int>(*apvts.getRawParameterValue("purpose")));
        mem->globalAutoCorrect.store(*apvts.getRawParameterValue("autocorrect") >= 0.5f);
    }

    startTimer(400); // Heartbeat + stale slave cleanup + optional live analysis
}

MasterAudioProcessor::~MasterAudioProcessor()
{
    stopTimer();
    apvts.removeParameterListener("genre", this);
    apvts.removeParameterListener("purpose", this);
    apvts.removeParameterListener("autocorrect", this);
    apvts.removeParameterListener("liveanalyze", this);
}

juce::AudioProcessorValueTreeState::ParameterLayout MasterAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        "genre", "Genre", arrangemix::getGenreNames(), 1)); // Default: Pop

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        "purpose", "Use Purpose",
        juce::StringArray { "Streaming (-14 LUFS)", "Club / DJ (-7 LUFS)",
                            "Broadcast (-23 LUFS)", "Rough Demo (-12 LUFS)" },
        0));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        "autocorrect", "Auto-Correct All Slaves", false));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        "liveanalyze", "Live Continuous Analysis", true));

    return { params.begin(), params.end() };
}

void MasterAudioProcessor::parameterChanged(const juce::String& parameterID, float newValue)
{
    auto* mem = bus.getMemory();
    if (!mem) return;

    if (parameterID == "genre")
        mem->selectedGenre.store(static_cast<int>(newValue));
    else if (parameterID == "purpose")
        mem->selectedPurpose.store(static_cast<int>(newValue));
    else if (parameterID == "autocorrect")
        mem->globalAutoCorrect.store(newValue >= 0.5f);
}

void MasterAudioProcessor::timerCallback()
{
    if (auto* mem = bus.getMemory())
    {
        mem->masterHeartbeatMs.store(juce::Time::currentTimeMillis());

        // Follow the host tempo, so the composer lays sections out at the speed
        // the project is actually running rather than a fixed 120.
        if (auto* ph = getPlayHead())
            if (const auto pos = ph->getPosition())
                if (const auto bpm = pos->getBpm())
                    if (*bpm > 1.0)
                        mem->composePlan.songBpm.store(*bpm);
    }

    bus.pruneStaleSlaves(5000);

    if (*apvts.getRawParameterValue("liveanalyze") >= 0.5f)
        runWholeSongAnalysis();
}

bool MasterAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == layouts.getMainInputChannelSet();
}

void MasterAudioProcessor::processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&)
{
    // Master plugin sits on an empty channel and passes audio/MIDI transparently.
}

int MasterAudioProcessor::getConnectedSlaveCount() const
{
    const auto* mem = bus.getMemory();
    if (!mem) return 0;
    int count = 0;
    for (const auto& s : mem->slaves)
        if (s.active.load() == 1) ++count;
    return count;
}

arrangemix::TrackRole MasterAudioProcessor::inferRole(const arrangemix::SlaveSharedSlot& s) const
{
    const auto explicitRole = static_cast<arrangemix::TrackRole>(s.role.load());
    if (explicitRole != arrangemix::TrackRole::Auto)
        return explicitRole;

    if (static_cast<arrangemix::SlaveMode>(s.mode.load()) == arrangemix::SlaveMode::MasterBusOutput)
        return arrangemix::TrackRole::MasterBus;

    if (s.hasSeenMidi.load() && s.midiAvgPitch.load() < 48.0f && s.midiPolyphony.load() <= 1.5f)
        return arrangemix::TrackRole::BassSub;
    if (s.bandSubDb.load() > s.bandHighMidDb.load() + 4.0f)
        return arrangemix::TrackRole::BassSub;
    if (s.midiPolyphony.load() >= 2.5f)
        return arrangemix::TrackRole::ChordsKeys;
    if (s.bandHighMidDb.load() > s.bandSubDb.load() + 6.0f)
        return arrangemix::TrackRole::LeadSynth;

    return arrangemix::TrackRole::ChordsKeys;
}

void MasterAudioProcessor::runWholeSongAnalysis()
{
    auto* mem = bus.getMemory();
    if (!mem) return;

    const auto genre = static_cast<arrangemix::Genre>(mem->selectedGenre.load());
    const auto purpose = static_cast<arrangemix::UsePurpose>(mem->selectedPurpose.load());
    const auto profile = arrangemix::getGenreProfile(genre);
    const auto pTarget = arrangemix::getPurposeTarget(purpose);

    std::vector<arrangemix::SuggestionItem> nextSuggestions;
    std::array<float, arrangemix::kMaxSections> timelineEnergy {};
    int highestSec = -1;

    int masterBusSlaveSlot = -1;
    int audioSlaveCount = 0;
    int lowMidMaskCount = 0;
    float sumSub = 0.0f, sumLowMid = 0.0f, sumHighMid = 0.0f, sumHigh = 0.0f;

    auto dbToLin = [](float db) { return db <= -90.0f ? 0.0f : std::pow(10.0f, db / 20.0f); };

    // 1. Gather telemetry from all Slaves & compute per-channel Mixing commands
    for (int i = 0; i < arrangemix::kMaxSlaves; ++i)
    {
        auto& s = mem->slaves[static_cast<size_t>(i)];
        if (s.active.load() != 1) continue;

        const auto mode = static_cast<arrangemix::SlaveMode>(s.mode.load());
        const auto role = inferRole(s);
        const juce::String name = bus.getSlaveTrackName(i);

        highestSec = std::max(highestSec, s.highestSectionSeen.load());
        for (int sec = 0; sec < arrangemix::kMaxSections; ++sec)
            timelineEnergy[static_cast<size_t>(sec)] += s.sectionEnergy[static_cast<size_t>(sec)].load();

        if (mode == arrangemix::SlaveMode::MasterBusOutput || role == arrangemix::TrackRole::MasterBus)
        {
            masterBusSlaveSlot = i;
            continue;
        }

        if (mode == arrangemix::SlaveMode::AudioAndMidi)
        {
            ++audioSlaveCount;
            const float rms = s.rmsDb.load();
            const float peak = s.peakDb.load();
            const float sub = s.bandSubDb.load();
            const float lowMid = s.bandLowMidDb.load();
            const float highMid = s.bandHighMidDb.load();
            const float high = s.bandHighDb.load();

            sumSub += dbToLin(sub);
            sumLowMid += dbToLin(lowMid);
            sumHighMid += dbToLin(highMid);
            sumHigh += dbToLin(high);

            // Gain staging / headroom
            float gainTrim = 0.0f;
            if (peak > -0.5f)
            {
                gainTrim = juce::jlimit(-9.0f, -1.5f, -3.0f - peak);
                nextSuggestions.push_back({
                    arrangemix::SuggestionItem::Category::Mixing,
                    name + ": Clipping Detected (" + juce::String(peak, 1) + " dBFS)",
                    "Trimming channel by " + juce::String(gainTrim, 1) + " dB to protect headroom."
                });
            }
            else if (rms > -70.0f)
            {
                float targetRms = -18.0f;
                if (role == arrangemix::TrackRole::KickDrums || role == arrangemix::TrackRole::Vocals)
                    targetRms = -15.0f;
                else if (role == arrangemix::TrackRole::FXAmbience)
                    targetRms = -24.0f;
                gainTrim = juce::jlimit(-6.0f, 6.0f, (targetRms - rms) * 0.5f);
            }

            // 250 Hz mud de-masking
            float mudCut = 0.0f;
            if (lowMid > profile.maxLowMidMudDb && role != arrangemix::TrackRole::BassSub)
            {
                ++lowMidMaskCount;
                mudCut = juce::jlimit(-4.5f, -1.0f, (profile.maxLowMidMudDb - lowMid) * 0.6f);
            }

            // Stereo bass & phase check
            float widthScale = 1.0f;
            if (profile.requiresTightMonoSub && (role == arrangemix::TrackRole::BassSub || role == arrangemix::TrackRole::KickDrums)
                && s.stereoCorrelation.load() < 0.75f)
            {
                widthScale = 0.30f;
                nextSuggestions.push_back({
                    arrangemix::SuggestionItem::Category::Mixing,
                    name + ": Stereo Low-End Phase Issue",
                    "Correlation is " + juce::String(s.stereoCorrelation.load(), 2)
                        + ". Narrowing width for tight " + juce::String(profile.name) + " bass punch."
                });
            }
            else if (s.stereoCorrelation.load() < 0.1f && rms > -60.0f)
            {
                widthScale = 0.70f;
                nextSuggestions.push_back({
                    arrangemix::SuggestionItem::Category::Mixing,
                    name + ": Out-of-Phase Risk",
                    "Stereo correlation < 0.10. Reduce stereo widening to avoid mono cancellation."
                });
            }

            // Genre Air / Presence tilt
            float airTilt = 0.0f;
            if ((role == arrangemix::TrackRole::Vocals || role == arrangemix::TrackRole::LeadSynth)
                && high < highMid - 7.5f)
            {
                airTilt = (genre == arrangemix::Genre::Trance
                           || genre == arrangemix::Genre::Pop
                           || genre == arrangemix::Genre::House) ? 2.5f : 1.5f;
            }

            s.cmdGainTrimDb.store(gainTrim);
            s.cmdLowMidCutDb.store(mudCut);
            s.cmdHighShelfDb.store(airTilt);
            s.cmdStereoWidthScale.store(widthScale);
            s.cmdEnableMasterLimiter.store(false);
        }
    }

    if (audioSlaveCount == 0)
    {
        nextSuggestions.push_back({
            arrangemix::SuggestionItem::Category::Arrangement,
            "Waiting for Slave Plugins",
            "Insert 'PlasticGen Slave' on your song's audio, instrument/MIDI, and master channels."
        });
    }

    if (lowMidMaskCount >= 2)
    {
        nextSuggestions.push_back({
            arrangemix::SuggestionItem::Category::Mixing,
            "Multi-Channel 250 Hz Masking (" + juce::String(lowMidMaskCount) + " Tracks)",
            "Multiple instruments collide in 100-400 Hz. Auto-Correct carves surgical 250 Hz cuts to clear room for bass & kick."
        });
    }

    // 2. Whole-Song Arrangement & MIDI Inspection
    if (highestSec >= 1)
    {
        float minSec = 9999.0f, maxSec = 0.0f;
        int activeSecs = 0;

        for (int sec = 0; sec <= highestSec; ++sec)
        {
            const float e = timelineEnergy[static_cast<size_t>(sec)];
            if (e > 0.0001f)
            {
                minSec = std::min(minSec, e);
                maxSec = std::max(maxSec, e);
                ++activeSecs;
            }

            int lowPitchMidiCount = 0;
            int denseMidiCount = 0;
            for (int i = 0; i < arrangemix::kMaxSlaves; ++i)
            {
                const auto& s = mem->slaves[static_cast<size_t>(i)];
                if (s.active.load() != 1 || !s.hasSeenMidi.load()) continue;
                const float dens = s.sectionMidiDensity[static_cast<size_t>(sec)].load();
                const float pitch = s.sectionAvgPitch[static_cast<size_t>(sec)].load();
                if (dens > 0.2f && pitch > 1.0f && pitch < 50.0f) ++lowPitchMidiCount;
                if (dens > 6.5f) ++denseMidiCount;
            }

            if (lowPitchMidiCount >= 2)
            {
                const int bar = sec * 4 + 1;
                nextSuggestions.push_back({
                    arrangemix::SuggestionItem::Category::Arrangement,
                    "Low-Register MIDI Clash (Bars " + juce::String(bar) + "-" + juce::String(bar + 3) + ")",
                    "2+ MIDI channels play below D3 together. Transpose chords/leads up +12 st or remove lowest root notes."
                });
            }
            if (denseMidiCount >= 3)
            {
                const int bar = sec * 4 + 1;
                nextSuggestions.push_back({
                    arrangemix::SuggestionItem::Category::Arrangement,
                    "Rhythmic Overcrowding (Bars " + juce::String(bar) + "-" + juce::String(bar + 3) + ")",
                    "3+ MIDI tracks trigger rapid notes at once. Simplify secondary arps or percussion to keep the groove clean."
                });
            }
        }

        if (activeSecs >= 2 && minSec > 0.0f)
        {
            const float contrastDb = 20.0f * std::log10(maxSec / minSec);
            if (contrastDb < 3.5f)
            {
                nextSuggestions.push_back({
                    arrangemix::SuggestionItem::Category::Arrangement,
                    "Flat Arrangement Energy Contrast (" + juce::String(contrastDb, 1) + " dB)",
                    "Breakdowns/verses and drops/choruses have nearly identical energy. Drop layers before transitions for stronger impact."
                });
            }
        }
    }

    // Genre Spectral Balance Check
    if (audioSlaveCount > 0)
    {
        const float total = sumSub + sumLowMid + sumHighMid + sumHigh + 1e-6f;
        const float subRatio = sumSub / total;
        const float airRatio = sumHigh / total;

        if (subRatio < profile.targetSubRatio * 0.55f)
        {
            nextSuggestions.push_back({
                arrangemix::SuggestionItem::Category::Arrangement,
                "Low Sub Energy for " + juce::String(profile.name),
                "Sub (<100 Hz) is only " + juce::String(subRatio * 100.0f, 0) + "% (target ~"
                    + juce::String(profile.targetSubRatio * 100.0f, 0) + "%). Strengthen sub bass or kick fundamental."
            });
        }
        if (airRatio < profile.targetAirRatio * 0.55f)
        {
            nextSuggestions.push_back({
                arrangemix::SuggestionItem::Category::Mixing,
                "Dark Top-End for " + juce::String(profile.name),
                "Air (>3 kHz) is underrepresented. Auto-Correct boosts 4 kHz presence on leads/vocals & master."
            });
        }
    }

    // 3. Mastering Analysis (requires a Slave placed on Master Bus in 'Master Bus Output' mode)
    if (masterBusSlaveSlot >= 0)
    {
        auto& m = mem->slaves[static_cast<size_t>(masterBusSlaveSlot)];
        const float mRms = m.rmsDb.load();
        const float mPeak = m.peakDb.load();
        const float crest = mPeak - mRms;

        float masterGain = 0.0f;
        if (mRms > -70.0f)
        {
            masterGain = juce::jlimit(-8.0f, 10.0f, pTarget.targetLufsApprox - mRms);
            nextSuggestions.push_back({
                arrangemix::SuggestionItem::Category::Mastering,
                "Master Loudness Target: " + juce::String(pTarget.name),
                "Master RMS is " + juce::String(mRms, 1) + " dBFS. Sending "
                    + juce::String(masterGain, 1) + " dB gain + "
                    + juce::String(pTarget.limiterCeilingDb, 1) + " dBTP limiter to Master Slave."
            });
        }

        if (mRms > -50.0f && crest < profile.idealCrestDb - 3.5f)
        {
            nextSuggestions.push_back({
                arrangemix::SuggestionItem::Category::Mastering,
                "Over-Compressed Mix for " + juce::String(profile.name),
                "Crest factor is " + juce::String(crest, 1) + " dB (genre target ~"
                    + juce::String(profile.idealCrestDb, 1) + " dB). Relax bus compression for punchier transients."
            });
        }

        const float mSub = dbToLin(m.bandSubDb.load());
        const float mLowMid = dbToLin(m.bandLowMidDb.load());
        const float mHighMid = dbToLin(m.bandHighMidDb.load());
        const float mHigh = dbToLin(m.bandHighDb.load());
        const float mSum = mSub + mLowMid + mHighMid + mHigh + 1e-6f;

        m.cmdGainTrimDb.store(masterGain);
        m.cmdLowMidCutDb.store((mLowMid / mSum > profile.targetLowMidRatio + 0.05f) ? -1.5f : 0.0f);
        m.cmdHighShelfDb.store((mHigh / mSum < profile.targetAirRatio - 0.05f) ? 1.8f : 0.0f);
        m.cmdStereoWidthScale.store(1.0f);
        m.cmdMasterCeilingDb.store(pTarget.limiterCeilingDb);
        m.cmdEnableMasterLimiter.store(true);
    }
    else
    {
        nextSuggestions.push_back({
            arrangemix::SuggestionItem::Category::Mastering,
            "No Master-Bus Slave Connected",
            "Place an 'PlasticGen Slave' on your DAW's Master output and set Mode = 'Master Bus Output' for mastering loudness & limiting."
        });
    }

    const juce::ScopedLock sl(analysisLock);
    suggestions = std::move(nextSuggestions);
    aggregatedTimeline = timelineEnergy;
    maxSectionSeen = highestSec;
}

std::vector<arrangemix::SuggestionItem> MasterAudioProcessor::getSuggestions() const
{
    const juce::ScopedLock sl(analysisLock);
    return suggestions;
}

std::array<float, arrangemix::kMaxSections> MasterAudioProcessor::getAggregatedTimeline() const
{
    const juce::ScopedLock sl(analysisLock);
    return aggregatedTimeline;
}

int MasterAudioProcessor::getMaxSectionSeen() const
{
    const juce::ScopedLock sl(analysisLock);
    return maxSectionSeen;
}

void MasterAudioProcessor::armCaptureAllSlaves(int bars)
{
    auto* mem = bus.getMemory();
    if (!mem) return;

    mem->captureAllBars.store(juce::jlimit(1, 32, bars));

    // Check each Slave for something to record before arming, so a silent
    // channel is reported rather than quietly exporting nothing.
    std::vector<arrangemix::SuggestionItem> notes;
    int armed = 0;

    for (int i = 0; i < arrangemix::kMaxSlaves; ++i)
    {
        auto& s = mem->slaves[static_cast<size_t>(i)];
        if (s.active.load() != 1) continue;

        const auto mode = static_cast<arrangemix::SlaveMode>(s.mode.load());
        const bool hasAudio = s.rmsDb.load() > -95.0f;
        const bool hasMidi = s.hasSeenMidi.load();

        // A MIDI tap carries no audio by design, so only call it silent if it
        // has no MIDI either.
        const bool silent = (mode == arrangemix::SlaveMode::MidiTapPreFX) ? !hasMidi
                                                                          : (!hasAudio && !hasMidi);

        const juce::String name = bus.getSlaveTrackName(i);
        if (name.isEmpty()) continue;

        if (silent)
        {
            notes.push_back({
                arrangemix::SuggestionItem::Category::Arrangement,
                name + ": no signal to capture",
                mode == arrangemix::SlaveMode::MidiTapPreFX
                    ? "No MIDI seen on this channel. Check the track is sending MIDI to this plugin."
                    : "No audio or MIDI seen yet. Play the part before capturing, or check this Slave's Mode."
            });
            continue;
        }

        s.clipCaptureState.store(1); // Armed
        s.clipMidiCount.store(0);
        s.hasAudioClip.store(false);
        ++armed;
    }

    if (armed == 0)
        notes.insert(notes.begin(), {
            arrangemix::SuggestionItem::Category::Arrangement,
            "Nothing armed for capture",
            "No connected Slave had audio or MIDI to record. Run the transport with the parts playing, then capture again."
        });

    {
        const juce::ScopedLock sl(analysisLock);
        for (auto& n : notes)
            suggestions.insert(suggestions.begin(), n);
        while (suggestions.size() > 24)
            suggestions.pop_back();
    }

    mem->captureAllCommandSeq.fetch_add(1); // Slaves see the change and start recording
}

void MasterAudioProcessor::composeAndExport(arrangemix::ComposeTemplate tmpl)
{
    auto* mem = bus.getMemory();
    if (!mem) return;

    const auto genre = static_cast<arrangemix::Genre>(mem->selectedGenre.load());
    arrangemix::SongComposer::composeWholeSong(bus, genre, tmpl);

    lastExportDir = juce::File::getSpecialLocation(juce::File::userDesktopDirectory)
                        .getChildFile("PlasticGen_Export");
    arrangemix::SongComposer::exportAllComposedClips(bus, lastExportDir);
}

void MasterAudioProcessor::restoreLastTakes()
{
    auto* mem = bus.getMemory();
    if (!mem) return;

    int restored = 0;
    for (auto& s : mem->slaves)
    {
        if (s.active.load() != 1) continue;
        if (!s.hasPreviousTake.load()) continue;
        s.restoreTakeSeq.fetch_add(1); // Slaves put the stashed take back
        s.hasPreviousTake.store(false);
        ++restored;
    }

    if (restored > 0)
    {
        const juce::ScopedLock sl(analysisLock);
        suggestions.insert(suggestions.begin(), {
            arrangemix::SuggestionItem::Category::Arrangement,
            "Restored previous takes (" + juce::String(restored) + " channels)",
            "The last capture was put back. Compose & Export will use it."
        });
        while (suggestions.size() > 24)
            suggestions.pop_back();
    }
}

juce::AudioProcessorEditor* MasterAudioProcessor::createEditor()
{
    return new MasterAudioProcessorEditor(*this);
}

void MasterAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void MasterAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml && xml->hasTagName(apvts.state.getType()))
        apvts.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MasterAudioProcessor();
}