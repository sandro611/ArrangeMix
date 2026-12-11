#include "MasterEditor.h"
#include "../PlasticGenPlugin.h"

MasterAudioProcessorEditor::MasterAudioProcessorEditor(MasterAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setSize(960, 620);

    genreBox.addItemList(arrangemix::getGenreNames(), 1);
    addAndMakeVisible(genreBox);
    genreAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.getAPVTS(), "genre", genreBox);

    purposeBox.addItemList({ "Streaming (-14 LUFS)", "Club / DJ (-7 LUFS)",
                             "Broadcast (-23 LUFS)", "Rough Demo (-12 LUFS)" }, 1);
    addAndMakeVisible(purposeBox);
    purposeAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.getAPVTS(), "purpose", purposeBox);

    addAndMakeVisible(autoCorrectBtn);
    autoAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getAPVTS(), "autocorrect", autoCorrectBtn);

    addAndMakeVisible(liveAnalyzeBtn);
    liveAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getAPVTS(), "liveanalyze", liveAnalyzeBtn);

    analyzeBtn.onClick = [this] {
        processor.runWholeSongAnalysis();
        repaint();
    };
    addAndMakeVisible(analyzeBtn);

    clearTimelineBtn.onClick = [this] {
        processor.getBus().clearTimeline();
        processor.runWholeSongAnalysis();
        repaint();
    };
    addAndMakeVisible(clearTimelineBtn);

    captureBtn.onClick = [this] {
        processor.armCaptureAllSlaves(4);
        repaint();
    };
    addAndMakeVisible(captureBtn);

    templateBox.addItemList({ "Quick Sketch (32 bars)", "Standard Song (64 bars)",
                              "Club Extended (96 bars)" }, 1);
    templateBox.setSelectedId(2, juce::dontSendNotification);
    addAndMakeVisible(templateBox);

    undoCaptureBtn.onClick = [this] {
        processor.restoreLastTakes();
        repaint();
    };
    addAndMakeVisible(undoCaptureBtn);

    composeBtn.onClick = [this] {
        const int sel = juce::jlimit(0, 2, templateBox.getSelectedId() - 1);
        processor.composeAndExport(static_cast<arrangemix::ComposeTemplate>(sel));
        repaint();
    };
    addAndMakeVisible(composeBtn);

    startTimerHz(10);
}

void MasterAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced(14);
    auto topRow = area.removeFromTop(32);

    genreBox.setBounds(topRow.removeFromLeft(155));
    topRow.removeFromLeft(8);
    purposeBox.setBounds(topRow.removeFromLeft(185));
    topRow.removeFromLeft(12);
    analyzeBtn.setBounds(topRow.removeFromRight(140));
    topRow.removeFromRight(8);
    clearTimelineBtn.setBounds(topRow.removeFromRight(120));

    auto secondRow = area.removeFromTop(30);
    autoCorrectBtn.setBounds(secondRow.removeFromLeft(210));
    liveAnalyzeBtn.setBounds(secondRow.removeFromLeft(150));

    auto thirdRow = area.removeFromTop(30);
    captureBtn.setBounds(thirdRow.removeFromLeft(130));
    thirdRow.removeFromLeft(8);
    undoCaptureBtn.setBounds(thirdRow.removeFromLeft(120));
    thirdRow.removeFromLeft(8);
    templateBox.setBounds(thirdRow.removeFromLeft(165));
    thirdRow.removeFromLeft(8);
    composeBtn.setBounds(thirdRow.removeFromLeft(155));
}

void MasterAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff11141c));

    auto area = getLocalBounds().reduced(14);
    area.removeFromTop(104);

    auto leftCol = area.removeFromLeft(365);
    area.removeFromLeft(12);
    auto rightCol = area;

    // Left: Connected Slaves List
    g.setColour(juce::Colour(0xff1a1f2b));
    g.fillRoundedRectangle(leftCol.toFloat(), 8.0f);

    auto list = leftCol.reduced(10);
    g.setColour(juce::Colours::white);
    g.setFont(14.5f);
    g.drawText("MASTER HUB — Connected Slaves (" + juce::String(processor.getConnectedSlaveCount()) + ")",
               list.removeFromTop(24), juce::Justification::left);

    if (const auto* mem = processor.getBus().getMemory())
    {
        const bool autoOn = mem->globalAutoCorrect.load();
        for (int i = 0; i < arrangemix::kMaxSlaves && list.getHeight() >= 44; ++i)
        {
            const auto& s = mem->slaves[static_cast<size_t>(i)];
            if (s.active.load() != 1) continue;

            auto card = list.removeFromTop(40);
            list.removeFromTop(5);

            const auto mode = static_cast<arrangemix::SlaveMode>(s.mode.load());
            g.setColour(mode == arrangemix::SlaveMode::MasterBusOutput
                            ? juce::Colour(0xff23353d)
                            : juce::Colour(0xff232a3a));
            g.fillRoundedRectangle(card.toFloat(), 5.0f);

            juce::String title = processor.getBus().getSlaveTrackName(i);
            if (s.hasSeenMidi.load()) title += " [MIDI]";
            if (mode == arrangemix::SlaveMode::MidiTapPreFX) title += " (Pre-FX Tap)";
            if (mode == arrangemix::SlaveMode::MasterBusOutput) title += " (MASTER OUT)";

            const int captureState = s.clipCaptureState.load();
            const int targetBars = juce::jmax(1, s.clipBars.load());
            const float capturedBars = s.clipBarsCaptured.load();
            if (captureState == 1) title += " [ARMED]";
            else if (captureState == 2) title += " [REC " + juce::String(capturedBars, 1)
                                              + "/" + juce::String(targetBars) + " bars]";
            else if (captureState == 3) title += " [CLIP]";

            g.setColour(juce::Colours::white);
            g.setFont(13.0f);
            g.drawText(title, card.reduced(8, 2).removeFromTop(18), juce::Justification::left);

            const float rms = s.rmsDb.load();
            juce::String sub = "RMS: " + (rms <= -95.0f ? "-inf" : juce::String(rms, 1)) + " dB";
            if (autoOn && mode != arrangemix::SlaveMode::MidiTapPreFX)
            {
                sub += " | Sent: " + juce::String(s.cmdGainTrimDb.load(), 1) + "dB, 250Hz:"
                     + juce::String(s.cmdLowMidCutDb.load(), 1) + "dB";
            }

            g.setColour(juce::Colour(0xff99a8c7));
            g.setFont(11.0f);
            auto subRow = card.reduced(8, 2).removeFromBottom(16);
            g.drawText(sub, subRow.removeFromLeft(juce::jmax(40, subRow.getWidth() - 74)),
                       juce::Justification::left);

            // Level meter: RMS as a filled bar, peak as a marker. The bar sits
            // at the right of the card so the text keeps its own space.
            auto meter = subRow.removeFromRight(66).reduced(0, 5);
            g.setColour(juce::Colour(0xff1a2030));
            g.fillRoundedRectangle(meter.toFloat(), 2.0f);

            auto levelToX = [&meter](float db)
            {
                const float norm = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f);
                return meter.getX() + norm * meter.getWidth();
            };

            const float rmsDb = s.rmsDb.load();
            const float peakDb = s.peakDb.load();
            if (rmsDb > -95.0f)
            {
                auto filled = meter.withRight(levelToX(rmsDb));
                g.setColour(rmsDb > -6.0f ? juce::Colour(0xfff5a623) : juce::Colour(0xff50e3c2));
                g.fillRoundedRectangle(filled.toFloat(), 2.0f);
            }
            if (peakDb > -95.0f)
            {
                const float x = levelToX(peakDb);
                g.setColour(peakDb > -1.0f ? juce::Colour(0xffff5a5a) : juce::Colour(0xffcbd4e6));
                g.fillRect(juce::Rectangle<float>(x, meter.getY(), 2.0f, meter.getHeight()));
            }
        }
    }

    // Right Top: 4-Bar Song Timeline
    auto timelineBox = rightCol.removeFromTop(115);
    rightCol.removeFromTop(10);

    g.setColour(juce::Colour(0xff1a1f2b));
    g.fillRoundedRectangle(timelineBox.toFloat(), 8.0f);
    g.setColour(juce::Colours::white);
    g.setFont(13.5f);
    g.drawText("Whole-Song Arrangement Timeline (4-Bar Sections)",
               timelineBox.reduced(10, 6).removeFromTop(20), juce::Justification::left);

    auto barsArea = timelineBox.reduced(10, 30);
    const auto timeline = processor.getAggregatedTimeline();
    const int maxSec = std::max(7, processor.getMaxSectionSeen());
    float peakE = 0.001f;
    for (int s = 0; s <= maxSec; ++s)
        peakE = std::max(peakE, timeline[static_cast<size_t>(s)]);

    const int numDraw = std::min(32, maxSec + 1);
    const float barW = static_cast<float>(barsArea.getWidth()) / static_cast<float>(numDraw);
    for (int s = 0; s < numDraw; ++s)
    {
        const float norm = juce::jlimit(0.05f, 1.0f, timeline[static_cast<size_t>(s)] / peakE);
        const float h = barsArea.getHeight() * norm;
        juce::Rectangle<float> r(barsArea.getX() + s * barW + 2.0f,
                                 barsArea.getBottom() - h,
                                 std::max(4.0f, barW - 4.0f), h);
        g.setColour(juce::Colour(0xff4da6ff));
        g.fillRoundedRectangle(r, 2.0f);
    }

    // Right Bottom: Suggestions
    g.setColour(juce::Colour(0xff1a1f2b));
    g.fillRoundedRectangle(rightCol.toFloat(), 8.0f);

    auto sugArea = rightCol.reduced(10);
    g.setColour(juce::Colours::white);
    g.setFont(13.5f);
    g.drawText("Master Analysis & Correction Suggestions", sugArea.removeFromTop(24), juce::Justification::left);

    const auto items = processor.getSuggestions();
    for (const auto& item : items)
    {
        if (sugArea.getHeight() < 54) break;
        auto card = sugArea.removeFromTop(48);
        sugArea.removeFromTop(6);

        juce::Colour tagCol(0xff4da6ff);
        juce::String tag = "[ARRANGE] ";
        if (item.category == arrangemix::SuggestionItem::Category::Mixing)
        {
            tagCol = juce::Colour(0xfff5a623);
            tag = "[MIX] ";
        }
        else if (item.category == arrangemix::SuggestionItem::Category::Mastering)
        {
            tagCol = juce::Colour(0xff50e3c2);
            tag = "[MASTER] ";
        }

        g.setColour(juce::Colour(0xff232a3a));
        g.fillRoundedRectangle(card.toFloat(), 5.0f);

        g.setColour(tagCol);
        g.setFont(12.5f);
        g.drawText(tag + item.title, card.reduced(8, 3).removeFromTop(18), juce::Justification::left);

        g.setColour(juce::Colour(0xffcbd4e6));
        g.setFont(11.5f);
        g.drawFittedText(item.detail, card.reduced(8, 3).removeFromBottom(24), juce::Justification::left, 2);
    }
}