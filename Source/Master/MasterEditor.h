#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "MasterProcessor.h"
#include "../PlasticGenPlugin.h"

class MasterAudioProcessorEditor : public juce::AudioProcessorEditor,
                                   private juce::Timer
{
public:
    explicit MasterAudioProcessorEditor(MasterAudioProcessor&);
    ~MasterAudioProcessorEditor() override = default;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override { repaint(); }

    MasterAudioProcessor& processor;

    juce::ComboBox genreBox;
    juce::ComboBox purposeBox;
    juce::ToggleButton autoCorrectBtn { "Auto-Correct All Slaves" };
    juce::ToggleButton liveAnalyzeBtn { "Live Analysis" };
    juce::TextButton analyzeBtn { "Analyze Song Now" };
    juce::TextButton clearTimelineBtn { "Reset Timeline" };
    juce::TextButton captureBtn { "Capture Clips" };
    juce::TextButton composeBtn { "Compose & Export" };
    juce::TextButton undoCaptureBtn { "Undo Capture" };
    juce::ComboBox templateBox;

    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> genreAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> purposeAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> autoAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> liveAttach;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MasterAudioProcessorEditor)
};