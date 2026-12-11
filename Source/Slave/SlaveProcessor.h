#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Common/SharedMemoryBus.h"

class SlaveAudioProcessor : public juce::AudioProcessor,
                            private juce::AudioProcessorValueTreeState::Listener,
                            private juce::Timer
{
public:
    SlaveAudioProcessor();
    ~SlaveAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;
    void updateTrackProperties(const TrackProperties& properties) override;

    juce::AudioProcessorValueTreeState& getAPVTS() { return apvts; }
    arrangemix::SharedMemoryBus& getBus() { return bus; }
    int getSlotId() const { return slotId; }
    bool isMasterAlive() const;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void parameterChanged(const juce::String& parameterID, float newValue) override;
    void timerCallback() override;

    arrangemix::SharedMemoryBus bus;
    int slotId = -1;
    juce::AudioProcessorValueTreeState apvts;
    double currentSampleRate = 44100.0;

    // 4-Band Analysis Filters
    juce::dsp::StateVariableTPTFilter<float> lp100;
    juce::dsp::StateVariableTPTFilter<float> lp400;
    juce::dsp::StateVariableTPTFilter<float> lp3000;

    // Real-time DSP Corrections received from Master Plugin
    std::array<juce::dsp::IIR::Filter<float>, 2> mudCutEq;
    std::array<juce::dsp::IIR::Filter<float>, 2> airShelfEq;
    juce::dsp::IIR::Coefficients<float>::Ptr mudCoeffs;
    juce::dsp::IIR::Coefficients<float>::Ptr airCoeffs;
    juce::dsp::Limiter<float> masterLimiter;

    juce::SmoothedValue<float> smoothedGainLin;
    juce::SmoothedValue<float> smoothedWidth;
    float lastAppliedMudDb = 0.0f;
    float lastAppliedAirDb = 0.0f;

    // MIDI analysis state
    int activeMidiNotes = 0;
    float smoothedNotesPerSec = 0.0f;
    float lastMidiPitchAvg = 60.0f;
    float lastMidiVelAvg = 0.0f;

    // ---------------------------------------------------------------------
    // Clip capture (added: writes the fields SongComposer reads off the bus)
    // Armed by the Master bumping captureAllCommandSeq. While recording, the
    // incoming MIDI is latched into the slot's clipMidi[] and the audio block
    // is summed and streamed to the slot's clip WAV. When the armed bar count
    // is reached the writer is closed and the slot is flagged Ready.
    // ---------------------------------------------------------------------
    void resetCaptureState();
    void handleCaptureCommands();
    void writeCaptureMidi(const juce::MidiBuffer& midiMessages);
    void writeCaptureAudio(const juce::AudioBuffer<float>& buffer);

    uint32_t lastCaptureSeqSeen = 0;
    uint32_t lastRestoreSeqSeen = 0;
    int captureBarCount = 4;
    double captureBarsElapsed = 0.0;
    double lastPlayheadPpq = -1.0;
    double captureStartPpq = -1.0;   // playhead where the take began
    double captureStoppedBars = 0.0; // length accrued while the transport is halted
    int captureBlockSamples = 0;      // size of the block being processed
    int captureMidiWriteIndex = 0;
    std::unique_ptr<juce::AudioFormatWriter> captureWriter;
    juce::AudioBuffer<float> captureStagingBuffer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SlaveAudioProcessor)
};