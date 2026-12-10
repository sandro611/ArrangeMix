#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "SlaveProcessor.h"
#include "../../ArrangeMixPlugin.h"

class SlaveAudioProcessorEditor : public juce::AudioProcessorEditor,
                                  private juce::Timer
{
public:
    explicit SlaveAudioProcessorEditor(SlaveAudioProcessor&);
    ~SlaveAudioProcessorEditor() override = default;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    SlaveAudioProcessor& processor;

    juce::TextEditor nameEditor;
    juce::ComboBox roleBox;
    juce::ComboBox modeBox;
    juce::ToggleButton allowAutoBtn { "Allow Master Auto-Correct" };

    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> roleAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> modeAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> allowAttach;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SlaveAudioProcessorEditor)
};