#pragma once
#include "Sounds.h"
#include "Theme.h"

namespace ui
{
// The sample of the focused sound, with its trim and loop points. The markers stand at places in the file,
// so they do not move when the sound is reversed. The visible part is remembered for each file.
class Waveform final : public juce::Component, public juce::TooltipClient, private juce::Timer
{
public:
    Waveform(Processor&, Sounds&);
    std::function<void()> onChange;

    void update(); // call regularly: repaints only after a change
    bool cancel(); // Esc: back to how it was before the drag

    void paint(juce::Graphics&) override;
    void resized() override { columns.clear(); }
    juce::String getTooltip() override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    using Sample = std::shared_ptr<const Processor::SampleData>;
    using View = Processor::WaveformView;
    enum class Part { nothing, start, end, loopStart, loopEnd, loop };
    struct Look
    {
        const void* sample = nullptr;
        double start = 0.0, end = 1.0, softStart = 0.0, loopStart = 0.0, loopEnd = 1.0;
        bool looping = false, untilRelease = false, reversed = false;
        bool operator==(const Look&) const = default;
    };

    Sample sample() const;
    Part partAt(juce::Point<float>) const;
    static Value valueOf(Part);
    float xOf(double place) const { return (float)((place - view.start) / view.width * getWidth()); }
    float waveHeight() const { return (float)getHeight() - (look.looping ? loopBar : 0.0f); }

    void setView(View, bool remember);
    void show(double from, double to); // with some room at the sides
    void chooseView();
    void showMenu(juce::Point<float>);

    void timerCallback() override { if (!showPlaying()) stopTimer(); }
    bool showPlaying(); // moves the lines of the voices that play this sound; false without any

    void measure(const Sample&);
    juce::Range<float> peaks(int from, int to) const; // of all channels together
    void drawShape(juce::Graphics&, float left, float right, juce::Colour) const;

    static constexpr float loopBar = 18.0f;
    static constexpr int blockSize = 256;

    Processor& processor;
    Sounds& sounds;
    Look look;
    View view;
    juce::String viewedPath;
    unsigned int viewRevision = 0;
    Look followed; // the trim that the automatic view was made for
    bool automatic = false;

    std::weak_ptr<const Processor::SampleData> measured;
    std::vector<juce::Range<float>> blocks;  // of the whole file, so that a long one is read only once
    std::vector<juce::Range<float>> columns; // of the visible part, one for each pixel

    struct PlayLine { float place, x; bool released; bool operator==(const PlayLine&) const = default; };
    std::vector<PlayLine> playLines;

    Part part = Part::nothing; // under the mouse, or being dragged
    enum class Gesture { none, edit, scroll } gesture = Gesture::none;
    bool moved = false, dragging = false;
    juce::Point<float> pressedAt, last;
    double position = 0.0; // of the dragged marker before snapping, or the distance of the loop
    double viewStartBefore = 0.0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Waveform)
};
}
