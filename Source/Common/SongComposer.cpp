#include "SongComposer.h"
#include <vector>
#include <algorithm>
#include <cmath>

namespace arrangemix
{

TrackRole SongComposer::resolveRole(const SlaveSharedSlot& s)
{
    const auto r = static_cast<TrackRole>(s.role.load());
    if (r != TrackRole::Auto)
        return r;

    if (static_cast<SlaveMode>(s.mode.load()) == SlaveMode::MasterBusOutput)
        return TrackRole::MasterBus;

    if (s.clipMidiCount.load() > 0 || s.hasSeenMidi.load())
    {
        if (s.midiAvgPitch.load() < 48.0f && s.midiPolyphony.load() <= 1.5f)
            return TrackRole::BassSub;
        if (s.midiPolyphony.load() >= 2.5f)
            return TrackRole::ChordsKeys;
    }

    if (s.bandSubDb.load() > s.bandHighMidDb.load() + 4.0f)
        return TrackRole::BassSub;
    if (s.bandHighMidDb.load() > s.bandSubDb.load() + 6.0f)
        return TrackRole::LeadSynth;

    return TrackRole::ChordsKeys;
}

uint8_t SongComposer::computeMaskForRole(Genre genre, TrackRole role, ComposeSectionType sec, int occurrenceIndex)
{
    if (role == TrackRole::MasterBus)
        return SectionFlags::Active;

    const bool isDanceOrBass =
        (genre == arrangemix::Genre::Electronic || genre == arrangemix::Genre::Techno || genre == arrangemix::Genre::House
         || genre == arrangemix::Genre::Trance || genre == arrangemix::Genre::Dubstep || genre == arrangemix::Genre::DrumAndBass
         || genre == arrangemix::Genre::Electro || genre == arrangemix::Genre::Hardcore);

    const bool isUrban = (genre == arrangemix::Genre::HipHop || genre == arrangemix::Genre::RnB);

    switch (sec)
    {
        case ComposeSectionType::Intro:
        {
            if (isDanceOrBass)
            {
                if (role == TrackRole::KickDrums || role == TrackRole::FXAmbience)
                    return SectionFlags::Active | SectionFlags::BuildHPF;
                if (role == TrackRole::ChordsKeys && genre == arrangemix::Genre::Trance)
                    return SectionFlags::Active;
                return 0;
            }
            if (role == TrackRole::ChordsKeys || role == TrackRole::FXAmbience || role == TrackRole::LeadSynth)
                return SectionFlags::Active;
            return 0;
        }

        case ComposeSectionType::Verse:
        {
            if (isUrban && role == TrackRole::LeadSynth)
                return 0;
            if (role == TrackRole::KickDrums || role == TrackRole::BassSub
                || role == TrackRole::ChordsKeys || role == TrackRole::Vocals)
                return SectionFlags::Active;
            if (!isDanceOrBass && role == TrackRole::LeadSynth)
                return SectionFlags::Active;
            return 0;
        }

        case ComposeSectionType::Build:
        {
            if (role == TrackRole::BassSub)
                return 0;
            if (role == TrackRole::KickDrums)
                return SectionFlags::Active | SectionFlags::BuildHPF | SectionFlags::PreDropMute;
            if (role == TrackRole::FXAmbience || role == TrackRole::ChordsKeys || role == TrackRole::LeadSynth)
                return SectionFlags::Active | SectionFlags::BuildHPF;
            return 0;
        }

        case ComposeSectionType::DropChorus:
        {
            uint8_t flags = SectionFlags::Active;
            if (occurrenceIndex >= 1 && role == TrackRole::LeadSynth)
                flags |= SectionFlags::OctaveLift;
            return flags;
        }

        case ComposeSectionType::Breakdown:
        {
            if (role == TrackRole::KickDrums || role == TrackRole::BassSub)
                return 0;
            if (role == TrackRole::ChordsKeys || role == TrackRole::Vocals || role == TrackRole::FXAmbience)
                return SectionFlags::Active;
            return 0;
        }

        case ComposeSectionType::Outro:
        {
            if (isDanceOrBass)
            {
                if (role == TrackRole::KickDrums || role == TrackRole::FXAmbience)
                    return SectionFlags::Active | SectionFlags::BuildHPF;
                return 0;
            }
            if (role == TrackRole::ChordsKeys || role == TrackRole::FXAmbience)
                return SectionFlags::Active;
            return 0;
        }
    }
    return SectionFlags::Active;
}

void SongComposer::composeWholeSong(SharedMemoryBus& bus, Genre genre, ComposeTemplate tmpl)
{
    auto* mem = bus.getMemory();
    if (!mem) return;

    struct SecSpec { ComposeSectionType type; int bars; };
    std::vector<SecSpec> blueprint;

    if (tmpl == ComposeTemplate::QuickSketch)
    {
        blueprint = {
            { ComposeSectionType::Intro, 4 },
            { ComposeSectionType::Verse, 8 },
            { ComposeSectionType::Build, 4 },
            { ComposeSectionType::DropChorus, 8 },
            { ComposeSectionType::Breakdown, 4 },
            { ComposeSectionType::Outro, 4 }
        };
    }
    else if (tmpl == ComposeTemplate::ClubExtended)
    {
        blueprint = {
            { ComposeSectionType::Intro, 16 },
            { ComposeSectionType::Verse, 16 },
            { ComposeSectionType::Build, 8 },
            { ComposeSectionType::DropChorus, 16 },
            { ComposeSectionType::Breakdown, 8 },
            { ComposeSectionType::Build, 8 },
            { ComposeSectionType::DropChorus, 16 },
            { ComposeSectionType::Outro, 8 }
        };
    }
    else
    {
        blueprint = {
            { ComposeSectionType::Intro, 8 },
            { ComposeSectionType::Verse, 8 },
            { ComposeSectionType::Build, 4 },
            { ComposeSectionType::DropChorus, 12 },
            { ComposeSectionType::Breakdown, 8 },
            { ComposeSectionType::Build, 4 },
            { ComposeSectionType::DropChorus, 12 },
            { ComposeSectionType::Outro, 8 }
        };
    }

    auto& plan = mem->composePlan;
    const int count = std::min(static_cast<int>(blueprint.size()), kMaxComposeSections);
    plan.numSections.store(count);

    int barCursor = 0;
    int dropCount = 0;

    for (int s = 0; s < count; ++s)
    {
        const auto secType = blueprint[static_cast<size_t>(s)].type;
        const int len = blueprint[static_cast<size_t>(s)].bars;

        auto& secSlot = plan.sections[static_cast<size_t>(s)];
        secSlot.type.store(static_cast<int>(secType));
        secSlot.startBar.store(barCursor);
        secSlot.lengthBars.store(len);

        const int occ = (secType == ComposeSectionType::DropChorus) ? dropCount++ : 0;

        for (int i = 0; i < kMaxSlaves; ++i)
        {
            const auto& slave = mem->slaves[static_cast<size_t>(i)];
            if (slave.active.load() != 1)
            {
                secSlot.slaveFlags[static_cast<size_t>(i)].store(0);
                continue;
            }
            secSlot.slaveFlags[static_cast<size_t>(i)].store(
                computeMaskForRole(genre, resolveRole(slave), secType, occ));
        }

        barCursor += len;
    }

    plan.totalBars.store(barCursor);
}

juce::File SongComposer::exportSingleSlaveClip(SharedMemoryBus& bus, int slotId, const juce::File& destDir)
{
    const auto* mem = bus.getMemory();
    if (!mem || slotId < 0 || slotId >= kMaxSlaves) return {};

    const auto& slave = mem->slaves[static_cast<size_t>(slotId)];
    if (slave.active.load() != 1) return {};

    destDir.createDirectory();
    const juce::String safeName = juce::File::createLegalFileName(bus.getSlaveTrackName(slotId));
    const juce::String prefix = juce::String(slotId + 1).paddedLeft('0', 2) + "_";

    const auto& plan = mem->composePlan;
    const int numSecs = plan.numSections.load();
    if (numSecs <= 0) return {};

    const double bpm = std::max(40.0, plan.songBpm.load());
    const int clipBars = std::max(1, slave.clipBars.load());
    const double clipBeats = static_cast<double>(clipBars) * 4.0;
    const int midiCount = std::min(kMaxClipMidiEvents, slave.clipMidiCount.load());

    // 1. Export full-song MIDI track if MIDI events exist
    if (midiCount > 0)
    {
        const int tpqn = 960;
        juce::MidiMessageSequence seq;
        seq.addEvent(juce::MidiMessage::tempoMetaEvent(static_cast<int>(60000000.0 / bpm)), 0.0);

        for (int s = 0; s < numSecs; ++s)
        {
            const auto& sec = plan.sections[static_cast<size_t>(s)];
            const uint8_t flags = sec.slaveFlags[static_cast<size_t>(slotId)].load();
            const int startBar = sec.startBar.load();
            const int lenBars = sec.lengthBars.load();

            seq.addEvent(juce::MidiMessage::textMetaEvent(
                6, getSectionName(static_cast<ComposeSectionType>(sec.type.load()))),
                static_cast<double>(startBar) * 4.0 * tpqn);

            if ((flags & SectionFlags::Active) == 0)
                continue;

            const int effectiveBars = ((flags & SectionFlags::PreDropMute) != 0 && lenBars > 1)
                                          ? (lenBars - 1)
                                          : lenBars;
            const double secEndBeat = static_cast<double>(startBar + effectiveBars) * 4.0;
            const int pitchOffset = ((flags & SectionFlags::OctaveLift) != 0) ? 12 : 0;

            for (double loopBaseBeat = static_cast<double>(startBar) * 4.0;
                 loopBaseBeat < secEndBeat - 0.001;
                 loopBaseBeat += clipBeats)
            {
                for (int e = 0; e < midiCount; ++e)
                {
                    const auto& ev = slave.clipMidi[static_cast<size_t>(e)];
                    const double onBeat = loopBaseBeat + ev.startBeat;
                    if (onBeat >= secEndBeat - 0.01) continue;

                    const double offBeat = std::min(secEndBeat, onBeat + std::max(0.05, static_cast<double>(ev.durationBeats)));
                    const int note = juce::jlimit(0, 127, static_cast<int>(ev.note) + pitchOffset);
                    const int ch = juce::jlimit(1, 16, static_cast<int>(ev.channel));

                    seq.addEvent(juce::MidiMessage::noteOn(ch, note, ev.velocity), onBeat * tpqn);
                    seq.addEvent(juce::MidiMessage::noteOff(ch, note), offBeat * tpqn);
                }
            }
        }

        seq.updateMatchedPairs();
        seq.sort();

        juce::MidiFile mf;
        mf.setTicksPerQuarterNote(tpqn);
        mf.addTrack(seq);

        const auto outFile = destDir.getChildFile(prefix + safeName + ".mid");
        outFile.deleteFile();
        if (auto out = outFile.createOutputStream())
        {
            mf.writeTo(*out);
            out->flush();
            return outFile;
        }
    }

    // 2. Otherwise export full-song 24-bit WAV stem
    const auto clipWav = SharedMemoryBus::getClipAudioTempFile(slotId);
    if (slave.hasAudioClip.load() && clipWav.existsAsFile())
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        if (std::unique_ptr<juce::AudioFormatReader> reader { fm.createReaderFor(clipWav) })
        {
            const double sr = reader->sampleRate;
            const int numCh = static_cast<int>(reader->numChannels);
            juce::AudioBuffer<float> clipBuf(numCh, static_cast<int>(reader->lengthInSamples));
            reader->read(&clipBuf, 0, clipBuf.getNumSamples(), 0, true, true);

            const double secPerBar = (60.0 / bpm) * 4.0;
            const int totalBars = std::max(1, plan.totalBars.load());
            const int totalSamples = static_cast<int>(std::ceil(totalBars * secPerBar * sr));
            const int samplesPerClip = std::max(1, static_cast<int>(std::round(clipBars * secPerBar * sr)));

            juce::AudioBuffer<float> outBuf(numCh, totalSamples);
            outBuf.clear();

            constexpr int kFadeSamples = 64;

            for (int s = 0; s < numSecs; ++s)
            {
                const auto& sec = plan.sections[static_cast<size_t>(s)];
                const uint8_t flags = sec.slaveFlags[static_cast<size_t>(slotId)].load();
                if ((flags & SectionFlags::Active) == 0) continue;

                const int startBar = sec.startBar.load();
                const int lenBars = sec.lengthBars.load();
                const int effectiveBars = ((flags & SectionFlags::PreDropMute) != 0 && lenBars > 1)
                                              ? (lenBars - 1)
                                              : lenBars;

                const int startSample = static_cast<int>(std::round(startBar * secPerBar * sr));
                const int endSample = std::min(totalSamples,
                                               static_cast<int>(std::round((startBar + effectiveBars) * secPerBar * sr)));
                const int secLen = endSample - startSample;

                for (int pos = startSample; pos < endSample; ++pos)
                {
                    const int rel = pos - startSample;
                    const int srcIdx = rel % samplesPerClip;
                    if (srcIdx < clipBuf.getNumSamples())
                    {
                        float env = 1.0f;
                        if (rel < kFadeSamples)
                            env = static_cast<float>(rel) / static_cast<float>(kFadeSamples);
                        else if (secLen - rel < kFadeSamples)
                            env = static_cast<float>(secLen - rel) / static_cast<float>(kFadeSamples);

                        for (int ch = 0; ch < numCh; ++ch)
                            outBuf.setSample(ch, pos, clipBuf.getSample(ch, srcIdx) * env);
                    }
                }
            }

            const auto outFile = destDir.getChildFile(prefix + safeName + ".wav");
            outFile.deleteFile();
            if (std::unique_ptr<juce::OutputStream> stream = outFile.createOutputStream())
            {
                juce::WavAudioFormat wavFormat;
                if (auto writer = wavFormat.createWriterFor(
                        stream,
                        juce::AudioFormatWriterOptions{}
                            .withSampleRate(sr)
                            .withNumChannels(numCh)
                            .withBitsPerSample(24)))
                {
                    writer->writeFromAudioSampleBuffer(outBuf, 0, outBuf.getNumSamples());
                    return outFile;
                }
            }
        }
    }

    return {};
}

juce::StringArray SongComposer::exportAllComposedClips(SharedMemoryBus& bus, const juce::File& destDir)
{
    juce::StringArray exported;
    const auto* mem = bus.getMemory();
    if (!mem) return exported;

    destDir.createDirectory();

    const int tpqn = 960;
    const double bpm = std::max(40.0, mem->composePlan.songBpm.load());
    juce::MidiMessageSequence markerSeq;
    markerSeq.addEvent(juce::MidiMessage::tempoMetaEvent(static_cast<int>(60000000.0 / bpm)), 0.0);

    for (int s = 0; s < mem->composePlan.numSections.load(); ++s)
    {
        const auto& sec = mem->composePlan.sections[static_cast<size_t>(s)];
        markerSeq.addEvent(juce::MidiMessage::textMetaEvent(
            6, getSectionName(static_cast<ComposeSectionType>(sec.type.load()))),
            static_cast<double>(sec.startBar.load()) * 4.0 * tpqn);
    }

    juce::MidiFile markerMidi;
    markerMidi.setTicksPerQuarterNote(tpqn);
    markerMidi.addTrack(markerSeq);

    const auto markerFile = destDir.getChildFile("00_Arrangement_Markers.mid");
    markerFile.deleteFile();
    if (auto out = markerFile.createOutputStream())
    {
        markerMidi.writeTo(*out);
        out->flush();
        exported.add(markerFile.getFullPathName());
    }

    for (int i = 0; i < kMaxSlaves; ++i)
    {
        if (mem->slaves[static_cast<size_t>(i)].active.load() != 1) continue;
        const auto file = exportSingleSlaveClip(bus, i, destDir);
        if (file.existsAsFile())
            exported.add(file.getFullPathName());
    }

    return exported;
}

} // namespace arrangemix