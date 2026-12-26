#pragma once
#include "Controls.h"
#include "Sounds.h"

namespace ui
{
// The stage page above the map: is the kit ready, what is playing, and a button that ends every note.
// Reads the processor only, and repaints only the text that has changed.
class LiveBar final : public juce::Component
{
public:
    static constexpr int height = 88;
    explicit LiveBar(Processor&);
    void update(); // call regularly
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    enum Item { kit, voices, pedal, pitch, played, count };
    struct Text { juce::String value, caption; juce::Colour colour; bool operator==(const Text&) const = default; };
    float largeSize() const;
    void paintBend(juce::Graphics&, juce::Rectangle<int> top, juce::Rectangle<int> caption);
    bool isNarrow() const { return getWidth() < 900; }
    const char* pedalText() const { return isNarrow() ? "pedal" : "sustain pedal"; }
    int bendBarWidth() const { return isNarrow() ? 92 : 128; }
    Processor& processor;
    std::array<Text, count> texts;
    std::array<juce::Rectangle<int>, count> areas;
    std::array<unsigned int, (size_t)Processor::numSlots> triggers {};
    int lastPlayed = -1;
    int bend = 0; // pixels of the bar, from its middle
    FlatButton stop { "Stop all notes", FlatButton::Style::solid };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LiveBar)
};

// The same for the other pages, small, in the bottom bar.
class PlayingStatus final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit PlayingStatus(Processor&);
    void update();
    int idealWidth() const;
    void paint(juce::Graphics&) override;
private:
    Processor& processor;
    int voices = 0;
    bool pedal = false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PlayingStatus)
};
}
