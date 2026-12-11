#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Common/SharedMemoryBus.h"
#include <vector>

class MasterAudioProcessor : public juce::AudioProcessor,
                             private juce::AudioProcessorValueTreeState::Listener,
                             private juce::Timer
{
public:
    MasterAudioProcessor();
    ~MasterAudioProcessor() override;

    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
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

    juce::AudioProcessorValueTreeState& getAPVTS() { return apvts; }
    arrangemix::SharedMemoryBus& getBus() { return bus; }

    void runWholeSongAnalysis();

    // Clip capture + compose (added)
    void armCaptureAllSlaves(int bars);
    void composeAndExport(arrangemix::ComposeTemplate tmpl);
    void restoreLastTakes();
    std::vector<arrangemix::SuggestionItem> getSuggestions() const;
    std::array<float, arrangemix::kMaxSections> getAggregatedTimeline() const;
    int getMaxSectionSeen() const;
    int getConnectedSlaveCount() const;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void parameterChanged(const juce::String& parameterID, float newValue) override;
    void timerCallback() override;
    arrangemix::TrackRole inferRole(const arrangemix::SlaveSharedSlot& s) const;

    arrangemix::SharedMemoryBus bus;
    juce::AudioProcessorValueTreeState apvts;

    mutable juce::CriticalSection analysisLock;
    std::vector<arrangemix::SuggestionItem> suggestions;
    std::array<float, arrangemix::kMaxSections> aggregatedTimeline {};
    int maxSectionSeen = -1;
    juce::File lastExportDir;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MasterAudioProcessor)
};
