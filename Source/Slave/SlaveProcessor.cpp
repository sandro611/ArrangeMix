#include "SlaveProcessor.h"
#include "SlaveEditor.h"
#include <cmath>
#include <juce_audio_formats/juce_audio_formats.h>
#include "../PlasticGenPlugin.h"

SlaveAudioProcessor::SlaveAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "SLAVE_PARAMS", createParameterLayout())
{
    slotId = bus.claimSlaveSlot("Channel");
    apvts.addParameterListener("role", this);
    apvts.addParameterListener("mode", this);
    startTimer(500);
}

SlaveAudioProcessor::~SlaveAudioProcessor()
{
    stopTimer();
    apvts.removeParameterListener("role", this);
    apvts.removeParameterListener("mode", this);
    bus.releaseSlaveSlot(slotId);
}

juce::AudioProcessorValueTreeState::ParameterLayout SlaveAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        "role", "Track Role",
        juce::StringArray { "Auto", "Kick / Drums", "Bass / Sub", "Chords / Keys",
                            "Lead / Synth", "Vocals", "FX / Ambience", "Master Bus" },
        0));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        "mode", "Slave Mode",
        juce::StringArray { "Audio + MIDI (Channel)", "MIDI Tap (Pre-FX)", "Master Bus Output" },
        0));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        "allowauto", "Allow Master Auto-Correct", true));

    return { params.begin(), params.end() };
}

void SlaveAudioProcessor::parameterChanged(const juce::String& parameterID, float newValue)
{
    auto* mem = bus.getMemory();
    if (!mem || slotId < 0) return;

    auto& s = mem->slaves[static_cast<size_t>(slotId)];
    if (parameterID == "role")
        s.role.store(static_cast<int>(newValue));
    else if (parameterID == "mode")
        s.mode.store(static_cast<int>(newValue));
}

void SlaveAudioProcessor::timerCallback()
{
    auto* mem = bus.getMemory();
    if (!mem || slotId < 0) return;
    mem->slaves[static_cast<size_t>(slotId)].lastHeartbeatMs.store(juce::Time::currentTimeMillis());
}

bool SlaveAudioProcessor::isMasterAlive() const
{
    const auto* mem = bus.getMemory();
    if (!mem) return false;
    const int64_t hb = mem->masterHeartbeatMs.load();
    return hb > 0 && (juce::Time::currentTimeMillis() - hb) < 3000;
}

void SlaveAudioProcessor::updateTrackProperties(const TrackProperties& properties)
{
    if (properties.name.isNotEmpty() && slotId >= 0)
        bus.setSlaveTrackName(slotId, properties.name);
}

void SlaveAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;

    juce::dsp::ProcessSpec monoSpec { sampleRate, static_cast<juce::uint32>(samplesPerBlock), 1 };
    lp100.prepare(monoSpec);
    lp100.setType(juce::dsp::StateVariableTPTFilterType::lowpass);
    lp100.setCutoffFrequency(100.0f);

    lp400.prepare(monoSpec);
    lp400.setType(juce::dsp::StateVariableTPTFilterType::lowpass);
    lp400.setCutoffFrequency(400.0f);

    lp3000.prepare(monoSpec);
    lp3000.setType(juce::dsp::StateVariableTPTFilterType::lowpass);
    lp3000.setCutoffFrequency(3000.0f);

    mudCoeffs = new juce::dsp::IIR::Coefficients<float>();
    airCoeffs = new juce::dsp::IIR::Coefficients<float>();
    *mudCoeffs = juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter(sampleRate, 250.0f, 1.0f, 1.0f);
    *airCoeffs = juce::dsp::IIR::ArrayCoefficients<float>::makeHighShelf(sampleRate, 4000.0f, 0.707f, 1.0f);

    for (size_t ch = 0; ch < 2; ++ch)
    {
        mudCutEq[ch].prepare(monoSpec);
        mudCutEq[ch].coefficients = mudCoeffs;
        airShelfEq[ch].prepare(monoSpec);
        airShelfEq[ch].coefficients = airCoeffs;
    }

    juce::dsp::ProcessSpec stereoSpec { sampleRate, static_cast<juce::uint32>(samplesPerBlock), 2 };
    masterLimiter.prepare(stereoSpec);
    masterLimiter.setRelease(80.0f);
    masterLimiter.setThreshold(-1.0f);

    smoothedGainLin.reset(sampleRate, 0.05);
    smoothedGainLin.setCurrentAndTargetValue(1.0f);
    smoothedWidth.reset(sampleRate, 0.05);
    smoothedWidth.setCurrentAndTargetValue(1.0f);

    lastAppliedMudDb = 0.0f;
    lastAppliedAirDb = 0.0f;

    resetCaptureState();
}

void SlaveAudioProcessor::releaseResources()
{
    lp100.reset();
    lp400.reset();
    lp3000.reset();
    masterLimiter.reset();
}

bool SlaveAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

void SlaveAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    auto* mem = bus.getMemory();
    if (!mem || slotId < 0) return;

    auto& slot = mem->slaves[static_cast<size_t>(slotId)];
    const auto mode = static_cast<arrangemix::SlaveMode>(slot.mode.load());

    // Clip capture: arm on a Master command, latch MIDI + audio while recording.
    captureBlockSamples = buffer.getNumSamples();
    handleCaptureCommands();
    writeCaptureMidi(midiMessages);

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    const float blockSec = static_cast<float>(numSamples / currentSampleRate);

    // 1. Read Playhead for 4-Bar Song Timeline
    int sectionIndex = -1;
    bool isPlaying = false;
    if (auto* ph = getPlayHead())
    {
        if (const auto pos = ph->getPosition())
        {
            isPlaying = pos->getIsPlaying();
            if (const auto ppq = pos->getPpqPosition())
            {
                double beatsPerBar = 4.0;
                if (const auto ts = pos->getTimeSignature())
                    beatsPerBar = static_cast<double>(ts->numerator);
                const int bar = static_cast<int>(std::max(0.0, *ppq / beatsPerBar));
                sectionIndex = juce::jlimit(0, arrangemix::kMaxSections - 1, bar / 4);
            }
        }
    }

    // 2. Gather MIDI Telemetry
    int noteOns = 0;
    float pitchSum = 0.0f, velSum = 0.0f;
    for (const auto meta : midiMessages)
    {
        const auto msg = meta.getMessage();
        if (msg.isNoteOn())
        {
            ++activeMidiNotes;
            ++noteOns;
            pitchSum += static_cast<float>(msg.getNoteNumber());
            velSum += msg.getFloatVelocity();
            slot.hasSeenMidi.store(true);
        }
        else if (msg.isNoteOff())
        {
            activeMidiNotes = std::max(0, activeMidiNotes - 1);
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            activeMidiNotes = 0;
        }
    }

    const float instRate = (blockSec > 0.0f) ? (static_cast<float>(noteOns) / blockSec) : 0.0f;
    smoothedNotesPerSec = smoothedNotesPerSec * 0.92f + instRate * 0.08f;
    if (noteOns > 0)
    {
        lastMidiPitchAvg = pitchSum / static_cast<float>(noteOns);
        lastMidiVelAvg = velSum / static_cast<float>(noteOns);
    }

    slot.midiNotesPerSec.store(smoothedNotesPerSec);
    slot.midiPolyphony.store(static_cast<float>(activeMidiNotes));
    slot.midiAvgPitch.store(lastMidiPitchAvg);
    slot.midiAvgVelocity.store(lastMidiVelAvg);

    if (mode == arrangemix::SlaveMode::MidiTapPreFX)
    {
        if (isPlaying && sectionIndex >= 0)
        {
            slot.highestSectionSeen.store(std::max(slot.highestSectionSeen.load(), sectionIndex));
            slot.sectionMidiDensity[static_cast<size_t>(sectionIndex)].store(smoothedNotesPerSec);
            slot.sectionAvgPitch[static_cast<size_t>(sectionIndex)].store(lastMidiPitchAvg);
        }
        return;
    }

    // 3. Gather Audio Telemetry
    float sumSq = 0.0f, peak = 0.0f;
    float subSq = 0.0f, lowMidSq = 0.0f, highMidSq = 0.0f, highSq = 0.0f;
    float lrSum = 0.0f, lSq = 0.0f, rSq = 0.0f, midSq = 0.0f, sideSq = 0.0f;

    const float* left = buffer.getReadPointer(0);
    const float* right = (numChannels > 1) ? buffer.getReadPointer(1) : left;

    for (int i = 0; i < numSamples; ++i)
    {
        const float l = left[i];
        const float r = right[i];
        const float mono = 0.5f * (l + r);

        sumSq += mono * mono;
        peak = std::max(peak, std::max(std::abs(l), std::abs(r)));

        const float sub = lp100.processSample(0, mono);
        const float upTo400 = lp400.processSample(0, mono);
        const float upTo3k = lp3000.processSample(0, mono);

        const float lowMid = upTo400 - sub;
        const float highMid = upTo3k - upTo400;
        const float high = mono - upTo3k;

        subSq += sub * sub;
        lowMidSq += lowMid * lowMid;
        highMidSq += highMid * highMid;
        highSq += high * high;

        lrSum += l * r;
        lSq += l * l;
        rSq += r * r;
        const float mid = 0.5f * (l + r);
        const float side = 0.5f * (l - r);
        midSq += mid * mid;
        sideSq += side * side;
    }

    auto toDb = [](float sq, int n) {
        const float rms = std::sqrt(sq / static_cast<float>(std::max(1, n)));
        return rms > 1e-5f ? 20.0f * std::log10(rms) : -100.0f;
    };

    const float rmsLin = std::sqrt(sumSq / static_cast<float>(std::max(1, numSamples)));
    slot.rmsDb.store(rmsLin > 1e-5f ? 20.0f * std::log10(rmsLin) : -100.0f);
    slot.peakDb.store(peak > 1e-5f ? 20.0f * std::log10(peak) : -100.0f);
    slot.bandSubDb.store(toDb(subSq, numSamples));
    slot.bandLowMidDb.store(toDb(lowMidSq, numSamples));
    slot.bandHighMidDb.store(toDb(highMidSq, numSamples));
    slot.bandHighDb.store(toDb(highSq, numSamples));

    const float denom = std::sqrt(lSq * rSq) + 1e-9f;
    slot.stereoCorrelation.store(juce::jlimit(-1.0f, 1.0f, lrSum / denom));
    slot.stereoWidth.store(juce::jlimit(0.0f, 1.0f, std::sqrt(sideSq / (midSq + sideSq + 1e-9f))));

    if (isPlaying && sectionIndex >= 0)
    {
        slot.highestSectionSeen.store(std::max(slot.highestSectionSeen.load(), sectionIndex));
        const float prev = slot.sectionEnergy[static_cast<size_t>(sectionIndex)].load();
        slot.sectionEnergy[static_cast<size_t>(sectionIndex)].store(prev * 0.9f + rmsLin * 0.1f);
        if (slot.hasSeenMidi.load())
        {
            slot.sectionMidiDensity[static_cast<size_t>(sectionIndex)].store(smoothedNotesPerSec);
            slot.sectionAvgPitch[static_cast<size_t>(sectionIndex)].store(lastMidiPitchAvg);
        }
    }

    writeCaptureAudio(buffer);

    // 4. Apply Corrections Sent from Master Plugin
    const bool allowLocal = (*apvts.getRawParameterValue("allowauto") >= 0.5f);
    if (mem->globalAutoCorrect.load() && allowLocal)
    {
        smoothedGainLin.setTargetValue(juce::Decibels::decibelsToGain(slot.cmdGainTrimDb.load()));
        smoothedWidth.setTargetValue(slot.cmdStereoWidthScale.load());

        const float mudDb = slot.cmdLowMidCutDb.load();
        if (std::abs(mudDb - lastAppliedMudDb) > 0.05f)
        {
            *mudCoeffs = juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter(
                currentSampleRate, 250.0f, 1.0f, juce::Decibels::decibelsToGain(mudDb));
            lastAppliedMudDb = mudDb;
        }

        const float airDb = slot.cmdHighShelfDb.load();
        if (std::abs(airDb - lastAppliedAirDb) > 0.05f)
        {
            *airCoeffs = juce::dsp::IIR::ArrayCoefficients<float>::makeHighShelf(
                currentSampleRate, 4000.0f, 0.707f, juce::Decibels::decibelsToGain(airDb));
            lastAppliedAirDb = airDb;
        }

        for (int ch = 0; ch < std::min(2, numChannels); ++ch)
        {
            float* data = buffer.getWritePointer(ch);
            for (int i = 0; i < numSamples; ++i)
            {
                float s = mudCutEq[static_cast<size_t>(ch)].processSample(data[i]);
                s = airShelfEq[static_cast<size_t>(ch)].processSample(s);
                data[i] = s;
            }
        }

        if (numChannels >= 2)
        {
            float* lPtr = buffer.getWritePointer(0);
            float* rPtr = buffer.getWritePointer(1);
            for (int i = 0; i < numSamples; ++i)
            {
                const float g = smoothedGainLin.getNextValue();
                const float w = smoothedWidth.getNextValue();
                const float mid = 0.5f * (lPtr[i] + rPtr[i]);
                const float side = 0.5f * (lPtr[i] - rPtr[i]) * w;
                lPtr[i] = (mid + side) * g;
                rPtr[i] = (mid - side) * g;
            }
        }
        else
        {
            float* ptr = buffer.getWritePointer(0);
            for (int i = 0; i < numSamples; ++i)
                ptr[i] *= smoothedGainLin.getNextValue();
        }

        if (mode == arrangemix::SlaveMode::MasterBusOutput && slot.cmdEnableMasterLimiter.load())
        {
            masterLimiter.setThreshold(slot.cmdMasterCeilingDb.load());
            juce::dsp::AudioBlock<float> block(buffer);
            juce::dsp::ProcessContextReplacing<float> ctx(block);
            masterLimiter.process(ctx);
        }
    }
}

//==============================================================================
// Clip capture
//==============================================================================
void SlaveAudioProcessor::resetCaptureState()
{
    captureWriter.reset();
    captureBarCount = 4;
    captureBarsElapsed = 0.0;
    lastPlayheadPpq = -1.0;
    captureStartPpq = -1.0;
    captureStoppedBars = 0.0;
    captureMidiWriteIndex = 0;
    captureStagingBuffer.setSize(2, 4096, false, true, true);
}

void SlaveAudioProcessor::handleCaptureCommands()
{
    auto* mem = bus.getMemory();
    if (!mem || slotId < 0) return;

    auto& slot = mem->slaves[static_cast<size_t>(slotId)];

    // Undo: the Master asks for the stashed take back.
    const uint32_t restoreSeq = slot.restoreTakeSeq.load();
    if (restoreSeq != lastRestoreSeqSeen)
    {
        lastRestoreSeqSeen = restoreSeq;
        if (slot.hasPreviousTake.load())
        {
            const int n = juce::jlimit(0, arrangemix::kMaxClipMidiEvents, slot.previousMidiCount.load());
            for (int e = 0; e < n; ++e)
                slot.clipMidi[static_cast<size_t>(e)] = slot.previousMidi[static_cast<size_t>(e)];
            slot.clipMidiCount.store(n);
            slot.clipBars.store(slot.previousClipBars.load());
            slot.clipCaptureState.store(n > 0 ? 3 : 0); // Ready if it had material
            return;
        }
    }

    const uint32_t seq = mem->captureAllCommandSeq.load();
    if (seq == lastCaptureSeqSeen) return;

    lastCaptureSeqSeen = seq;
    captureBarCount = juce::jlimit(1, 32, mem->captureAllBars.load());
    captureBarsElapsed = 0.0;
    lastPlayheadPpq = -1.0;
    captureStartPpq = -1.0;
    captureStoppedBars = 0.0;
    captureMidiWriteIndex = 0;

    // Keep the take we are about to replace, so the Master can undo this one.
    const int existing = juce::jlimit(0, arrangemix::kMaxClipMidiEvents, slot.clipMidiCount.load());
    if (existing > 0)
    {
        for (int e = 0; e < existing; ++e)
            slot.previousMidi[static_cast<size_t>(e)] = slot.clipMidi[static_cast<size_t>(e)];
        slot.previousMidiCount.store(existing);
        slot.previousClipBars.store(slot.clipBars.load());
        slot.hasPreviousTake.store(true);
    }

    slot.clipBars.store(captureBarCount);
    slot.clipMidiCount.store(0);
    slot.hasAudioClip.store(false);
    slot.clipBarsCaptured.store(0.0f);
    slot.clipCaptureState.store(2); // Recording

    captureWriter.reset();
    const auto clipFile = arrangemix::SharedMemoryBus::getClipAudioTempFile(slotId);
    clipFile.deleteFile();
    if (auto out = clipFile.createOutputStream())
    {
        // createWriterFor takes ownership of the stream only on success, so
        // hand it the raw pointer and release ours once a writer exists.
        if (auto* w = juce::WavAudioFormat().createWriterFor(
                out.get(), currentSampleRate, 2, 24, {}, 0))
        {
            out.release();
            captureWriter = std::unique_ptr<juce::AudioFormatWriter>(w);
        }
    }

    if (captureWriter == nullptr)
        slot.clipCaptureState.store(0); // nothing to record into
}

void SlaveAudioProcessor::writeCaptureMidi(const juce::MidiBuffer& midiMessages)
{
    auto* mem = bus.getMemory();
    if (!mem || slotId < 0) return;

    auto& slot = mem->slaves[static_cast<size_t>(slotId)];
    if (slot.clipCaptureState.load() != 2) return;

    // One clock for everything: playhead PPQ. Tempo comes from the playhead so
    // a sample offset inside the block converts to the right number of beats.
    double ppqNow = -1.0, bpm = 120.0;
    if (auto* ph = getPlayHead())
    {
        if (const auto pos = ph->getPosition())
        {
            if (const auto ppq = pos->getPpqPosition()) ppqNow = *ppq;
            if (const auto b = pos->getBpm())           bpm = *b;
        }
    }

    if (captureStartPpq < 0.0)
        captureStartPpq = (ppqNow >= 0.0) ? ppqNow : 0.0;
    if (ppqNow < 0.0) return;

    const double beatsPerSample = bpm / 60.0 / juce::jmax(1.0, currentSampleRate);

    // getPosition() reports the playhead at the END of this block. Step back by
    // the block's own length so an offset inside it is measured from the start,
    // otherwise every captured note lands about one block late.
    const double blockStartBeat = ppqNow
                                  - static_cast<double>(captureBlockSamples) * beatsPerSample;

    for (const auto meta : midiMessages)
    {
        const auto msg = meta.getMessage();
        if (!msg.isNoteOn()) continue;
        if (captureMidiWriteIndex >= arrangemix::kMaxClipMidiEvents) break;

        const double withinBlock = static_cast<double>(juce::jmax(0, meta.samplePosition)) * beatsPerSample;

        auto& ev = slot.clipMidi[static_cast<size_t>(captureMidiWriteIndex)];
        ev.startBeat = static_cast<float>(juce::jmax(0.0, (blockStartBeat - captureStartPpq) + withinBlock));
        ev.durationBeats = 0.5f;
        ev.note = static_cast<uint8_t>(juce::jlimit(0, 127, msg.getNoteNumber()));
        ev.velocity = static_cast<uint8_t>(juce::jlimit(1, 127, static_cast<int>(msg.getVelocity())));
        ev.channel = 1;
        ev.reserved = 0;

        ++captureMidiWriteIndex;
    }

    slot.clipMidiCount.store(captureMidiWriteIndex);
}

void SlaveAudioProcessor::writeCaptureAudio(const juce::AudioBuffer<float>& buffer)
{
    auto* mem = bus.getMemory();
    if (!mem || slotId < 0) return;

    auto& slot = mem->slaves[static_cast<size_t>(slotId)];
    if (slot.clipCaptureState.load() != 2) return;

    const int numSamples = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();

    // Length advances with the playhead while the transport runs. When it is
    // halted, wall-clock block time counts instead, so a take still finishes
    // rather than sitting in Recording forever.
    double beatsAdvanced = 0.0;
    bool transportRunning = false;
    double bpm = 120.0;

    if (auto* ph = getPlayHead())
    {
        if (const auto pos = ph->getPosition())
        {
            if (const auto b = pos->getBpm()) bpm = juce::jmax(1.0, *b);
            if (const auto ppq = pos->getPpqPosition())
            {
                transportRunning = pos->getIsPlaying();
                if (lastPlayheadPpq >= 0.0 && *ppq > lastPlayheadPpq)
                    beatsAdvanced = *ppq - lastPlayheadPpq;
                lastPlayheadPpq = *ppq;
            }
            else
            {
                lastPlayheadPpq = -1.0;
            }
        }
    }

    // Same end-of-block caveat as the MIDI path: when the transport is running,
    // the playhead delta already covers this block. When it is halted, use the
    // block's own duration so the take still advances.
    if (!transportRunning && numSamples > 0)
        beatsAdvanced = static_cast<double>(numSamples) / juce::jmax(1.0, currentSampleRate)
                        * (bpm / 60.0);

    captureBarsElapsed += beatsAdvanced / 4.0;
    if (!transportRunning)
        captureStoppedBars += beatsAdvanced / 4.0;

    slot.clipBarsCaptured.store(static_cast<float>(captureBarsElapsed));

    // Keep the take alive while halted: an empty stretch is written as silence
    // so the audio file stays aligned with the bars the composer lays out.
    if (captureWriter != nullptr && numSamples > 0)
    {
        captureStagingBuffer.setSize(2, numSamples, false, false, true);
        captureStagingBuffer.clear();
        if (transportRunning)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                const int src = juce::jmin(ch, numCh - 1);
                captureStagingBuffer.copyFrom(ch, 0, buffer, src, 0, numSamples);
            }
        }
        captureWriter->writeFromAudioSampleBuffer(captureStagingBuffer, 0, numSamples);
    }

    const bool filled = captureBarsElapsed >= static_cast<double>(captureBarCount);
    // Give up if the transport never ran for most of the take, so the slot does
    // not stay in Recording indefinitely.
    const bool abandoned = !filled && captureStoppedBars > static_cast<double>(captureBarCount) * 2.0;

    if (filled || abandoned)
    {
        if (captureWriter != nullptr)
        {
            captureWriter->flush();
            captureWriter.reset();
            slot.hasAudioClip.store(filled);
        }
        slot.clipCaptureState.store(3); // Ready
    }
}

juce::AudioProcessorEditor* SlaveAudioProcessor::createEditor()
{
    return new SlaveAudioProcessorEditor(*this);
}

void SlaveAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty("customTrackName", bus.getSlaveTrackName(slotId), nullptr);
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void SlaveAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml && xml->hasTagName(apvts.state.getType()))
    {
        auto tree = juce::ValueTree::fromXml(*xml);
        const auto savedName = tree.getProperty("customTrackName").toString();
        if (savedName.isNotEmpty() && slotId >= 0)
            bus.setSlaveTrackName(slotId, savedName);
        apvts.replaceState(tree);
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SlaveAudioProcessor();
}