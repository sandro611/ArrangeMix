#include "SlaveEditor.h"
#include "../PlasticGenPlugin.h"

SlaveAudioProcessorEditor::SlaveAudioProcessorEditor(SlaveAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setSize(420, 290);

    nameEditor.setText(processor.getBus().getSlaveTrackName(processor.getSlotId()), juce::dontSendNotification);
    nameEditor.onReturnKey = [this] {
        processor.getBus().setSlaveTrackName(processor.getSlotId(), nameEditor.getText());
    };
    nameEditor.onFocusLost = [this] {
        processor.getBus().setSlaveTrackName(processor.getSlotId(), nameEditor.getText());
    };
    addAndMakeVisible(nameEditor);

    roleBox.addItemList({ "Auto", "Kick / Drums", "Bass / Sub", "Chords / Keys",
                          "Lead / Synth", "Vocals", "FX / Ambience", "Master Bus" }, 1);
    addAndMakeVisible(roleBox);
    roleAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.getAPVTS(), "role", roleBox);

    modeBox.addItemList({ "Audio + MIDI (Channel)", "MIDI Tap (Pre-FX)", "Master Bus Output" }, 1);
    addAndMakeVisible(modeBox);
    modeAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.getAPVTS(), "mode", modeBox);

    addAndMakeVisible(allowAutoBtn);
    allowAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getAPVTS(), "allowauto", allowAutoBtn);

    startTimerHz(10);
}

void SlaveAudioProcessorEditor::timerCallback()
{
    if (!nameEditor.hasKeyboardFocus(true))
    {
        const auto current = processor.getBus().getSlaveTrackName(processor.getSlotId());
        if (current.isNotEmpty() && nameEditor.getText() != current)
            nameEditor.setText(current, juce::dontSendNotification);
    }
    repaint();
}

void SlaveAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced(14);
    area.removeFromTop(34); // Status header

    nameEditor.setBounds(area.removeFromTop(26));
    area.removeFromTop(8);

    auto row = area.removeFromTop(26);
    roleBox.setBounds(row.removeFromLeft(185));
    row.removeFromLeft(10);
    modeBox.setBounds(row);
    area.removeFromTop(8);

    allowAutoBtn.setBounds(area.removeFromTop(26));
}

void SlaveAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff141822));

    const bool masterOnline = processor.isMasterAlive();
    auto header = getLocalBounds().reduced(14).removeFromTop(26);

    g.setColour(masterOnline ? juce::Colour(0xff234538) : juce::Colour(0xff473322));
    g.fillRoundedRectangle(header.toFloat(), 5.0f);

    g.setColour(masterOnline ? juce::Colour(0xff6ef0b4) : juce::Colour(0xfff5b963));
    g.setFont(12.5f);
    g.drawText(masterOnline ? "SLAVE NODE \u2014 Connected to PlasticGen Master"
                            : "SLAVE NODE \u2014 Waiting for PlasticGen Master on an empty track",
               header.reduced(8, 0), juce::Justification::left);

    auto telemetryBox = getLocalBounds().reduced(14).withTop(148);
    g.setColour(juce::Colour(0xff1d2331));
    g.fillRoundedRectangle(telemetryBox.toFloat(), 8.0f);

    const auto* mem = processor.getBus().getMemory();
    const int slot = processor.getSlotId();
    if (!mem || slot < 0) return;

    const auto& s = mem->slaves[static_cast<size_t>(slot)];
    const auto genreName = arrangemix::getGenreNames()[mem->selectedGenre.load()];
    const bool globalAuto = mem->globalAutoCorrect.load();

    auto t = telemetryBox.reduced(10);
    g.setColour(juce::Colours::white);
    g.setFont(12.5f);
    g.drawText("Streaming Telemetry to Master (Target Genre: " + genreName + ")",
               t.removeFromTop(20), juce::Justification::left);

    g.setColour(juce::Colour(0xffa4b2cf));
    g.setFont(11.5f);
    g.drawText("RMS: " + juce::String(s.rmsDb.load(), 1) + " dB   |   Peak: "
                   + juce::String(s.peakDb.load(), 1) + " dB   |   Corr: "
                   + juce::String(s.stereoCorrelation.load(), 2),
               t.removeFromTop(18), juce::Justification::left);

    g.drawText("Sub: " + juce::String(s.bandSubDb.load(), 0) + "  LowMid: "
                   + juce::String(s.bandLowMidDb.load(), 0) + "  HighMid: "
                   + juce::String(s.bandHighMidDb.load(), 0) + "  Air: "
                   + juce::String(s.bandHighDb.load(), 0) + " dB",
               t.removeFromTop(18), juce::Justification::left);

    g.drawText("MIDI: " + juce::String(s.midiNotesPerSec.load(), 1) + " notes/s   |   Avg Pitch: "
                   + juce::String(s.midiAvgPitch.load(), 0) + "   |   Poly: "
                   + juce::String(s.midiPolyphony.load(), 0),
               t.removeFromTop(18), juce::Justification::left);

    t.removeFromTop(4);
    g.setColour(globalAuto ? juce::Colour(0xff50e3c2) : juce::Colour(0xff808ba3));
    g.drawText(globalAuto
                   ? ("Master Corrections Active -> Gain: " + juce::String(s.cmdGainTrimDb.load(), 1)
                      + " dB | 250Hz: " + juce::String(s.cmdLowMidCutDb.load(), 1)
                      + " dB | 4kHz: " + juce::String(s.cmdHighShelfDb.load(), 1)
                      + " dB | Width: " + juce::String(s.cmdStereoWidthScale.load(), 2))
                   : "Master Auto-Correct is OFF (Monitoring Only)",
               t.removeFromTop(20), juce::Justification::left);
}
