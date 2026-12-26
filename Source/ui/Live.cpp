#include "Live.h"
#include "Names.h"
#include "Values.h"

namespace ui
{
namespace
{
    juce::String voicesText(int count) { return count == 1 ? "voice" : "voices"; }
}

LiveBar::LiveBar(Processor& p) : processor(p)
{
    setName("Live status");
    setOpaque(true);
    for (size_t i = 0; i < triggers.size(); ++i) triggers[i] = processor.slotTriggerCount[i].load();
    lastPlayed = processor.lastMidiTriggeredSlot.load();
    stop.setTextSize(15.0f);
    stop.setTriggeredOnMouseDown(true); // in a hurry
    stop.setTooltip("Fades out everything that sounds, also notes held by the pedal, loops and one-shot sounds");
    stop.onClick = [this] { processor.stopAllNotes(); };
    addAndMakeVisible(stop);
}

float LiveBar::largeSize() const { return isNarrow() ? 19.0f : 24.0f; }

void LiveBar::update()
{
    int sounds = 0, missing = 0, first = -1;
    for (int i = 0; i < Processor::numSlots; ++i)
    {
        const auto sample = std::atomic_load(&processor.getSlot(i).sample);
        const auto now = processor.slotTriggerCount[(size_t)i].load(std::memory_order_relaxed);
        if (std::exchange(triggers[(size_t)i], now) != now) lastPlayed = i;
        if (!sample) continue;
        if (sounds++ == 0) first = i;
        missing += sample->audio.getNumSamples() == 0;
    }
    juce::String name;
    if (lastPlayed >= 0) name = juce::File(processor.getSamplePath(lastPlayed)).getFileNameWithoutExtension();
    const int playing = processor.voiceCount.load();

    std::array<Text, count> now;
    now[kit] = { missing > 0 ? juce::String(missing) + (missing == 1 ? " file missing" : " files missing") : sounds > 0 ? "Ready" : "No sounds",
                 juce::String(sounds - missing) + " of " + juce::String(sounds) + (isNarrow() ? " loaded" : sounds == 1 ? " sound loaded" : " sounds loaded"),
                 missing > 0 || sounds == 0 ? colours::red : colours::accent };
    now[voices] = { juce::String(playing), voicesText(playing), colours::text };
    now[pedal] = { processor.sustainPedalDown.load() ? "Down" : "Up", pedalText(), colours::text };
    // Every sound has its own range, so this is what the wheel does to the one played last.
    const int bent = lastPlayed >= 0 ? lastPlayed : first;
    const double range = bent >= 0 ? (double)processor.getSlot(bent).bendRange.load() : 0.0;
    const double wheel = range > 0.0 ? (processor.pitchWheel.load(std::memory_order_relaxed) - 8192) / 8192.0 : 0.0;
    now[pitch] = { {}, bent >= 0 && range <= 0.0 ? juce::String("off") : textOf(Value::pitch, wheel * range), colours::text };
    if (const int pixels = juce::roundToInt(wheel * bendBarWidth() / 2); std::exchange(bend, pixels) != pixels) repaint(areas[pitch]);
    now[played] = { name.isEmpty() ? juce::String::charToString(0x2013) : name, "last played", colours::text };
    const bool widthsChanged = !(now[kit] == texts[kit]);
    for (size_t i = 0; i < count; ++i)
        if (!(std::exchange(texts[i], now[i]) == now[i])) repaint(areas[i]);
    if (widthsChanged) { resized(); repaint(); }
}

void LiveBar::resized()
{
    const int gap = isNarrow() ? 18 : 40;
    auto area = getLocalBounds().withTrimmedBottom(1).reduced(24, 0);
    const int stopWidth = stop.idealWidth() + 12;
    stop.setBounds(area.removeFromRight(stopWidth).withSizeKeepingCentre(stopWidth, 44));
    area.removeFromRight(gap);
    // Changing numbers must not move their neighbours, so each has room for its longest text.
    const auto width = [&](const juce::String& value, const juce::String& caption)
    { return (int)std::ceil(juce::jmax(textWidth(value, largeSize(), true), textWidth(caption, 13.0f))) + 4; };
    const int widths[] { width(texts[kit].value, texts[kit].caption), width("64", "voices"), width("Down", pedalText()), juce::jmax(bendBarWidth(), width({}, "pitch +24.00 st")) };
    for (size_t i = 0; i < std::size(widths); ++i)
    {
        areas[i] = area.removeFromLeft(widths[i]);
        area.removeFromLeft(gap);
    }
    areas[played] = area;
}

void LiveBar::paint(juce::Graphics& g)
{
    g.fillAll(colours::base);
    g.setColour(juce::Colours::black);
    g.fillRect(0, 0, getWidth(), 1);
    const int valueHeight = (int)std::ceil(largeSize() * 1.2f), captionHeight = 18;
    for (size_t i = 0; i < count; ++i)
    {
        if (areas[i].getWidth() < 16 || !g.clipRegionIntersects(areas[i])) continue;
        auto area = areas[i].withSizeKeepingCentre(areas[i].getWidth(), valueHeight + captionHeight);
        if (i == pitch) { const auto top = area.removeFromTop(valueHeight); paintBend(g, top, area); continue; }
        g.setColour(texts[i].colour); g.setFont(font(largeSize(), true));
        g.drawText(i == played ? shortened(texts[i].value, (float)area.getWidth(), largeSize(), true) : texts[i].value,
                   area.removeFromTop(valueHeight), juce::Justification::centredLeft, false);
        g.setColour(colours::textDim); g.setFont(font(13.0f));
        g.drawText(texts[i].caption, area, juce::Justification::centredLeft, false);
    }
}

void LiveBar::paintBend(juce::Graphics& g, juce::Rectangle<int> top, juce::Rectangle<int> caption)
{
    const auto bar = top.withWidth(bendBarWidth()).withSizeKeepingCentre(bendBarWidth(), 12);
    g.setColour(colours::well);
    g.fillRoundedRectangle(bar.toFloat(), 3.0f);
    g.setColour(colours::accent);
    g.fillRect(juce::Rectangle<int>::leftTopRightBottom(bar.getCentreX() + juce::jmin(0, bend), bar.getY(), bar.getCentreX() + juce::jmax(0, bend), bar.getBottom()));
    g.setColour(colours::textDim);
    g.fillRect(bar.getCentreX() - 1, bar.getY() - 3, 2, bar.getHeight() + 6);
    g.setFont(font(13.0f));
    g.drawText("pitch", caption, juce::Justification::centredLeft, false);
    g.setColour(texts[pitch].colour);
    g.drawText(texts[pitch].caption, caption.withTrimmedLeft((int)std::ceil(textWidth("pitch ", 13.0f))), juce::Justification::centredLeft, false);
}

//==============================================================================
PlayingStatus::PlayingStatus(Processor& p) : processor(p)
{
    setName("Playing status");
    setTooltip("Voices playing now, and the sustain pedal");
}

int PlayingStatus::idealWidth() const
{
    return (int)std::ceil(textWidth("64", 13.0f) + textWidth(" voices", 13.0f) + 14.0f + textWidth("Pedal", 13.0f)) + 16;
}

void PlayingStatus::update()
{
    const int count = processor.voiceCount.load();
    const bool down = processor.sustainPedalDown.load();
    if (std::exchange(voices, count) != count) repaint();
    if (std::exchange(pedal, down) != down) repaint();
}

void PlayingStatus::paint(juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    const float number = textWidth("64", 13.0f), word = textWidth(" voices", 13.0f) + 14.0f;
    g.setFont(font(13.0f));
    g.setColour(colours::text);
    g.drawText(juce::String(voices), area.removeFromLeft(number), juce::Justification::centredRight, false);
    g.setColour(colours::textDim);
    g.drawText(" " + voicesText(voices), area.removeFromLeft(word), juce::Justification::centredLeft, false);
    g.drawText("Pedal", area, juce::Justification::centredLeft, false);
    g.setColour(pedal ? colours::accent : colours::strong);
    g.fillEllipse(area.getX() + textWidth("Pedal", 13.0f) + 7.0f, area.getCentreY() - 3.5f, 7.0f, 7.0f);
}
}
