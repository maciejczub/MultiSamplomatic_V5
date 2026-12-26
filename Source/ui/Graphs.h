#pragma once
#include "Sounds.h"
#include "Theme.h"

namespace ui
{
// A picture of the focused sound with points to drag. All selected sounds change by the same amount,
// as with the numbers below it, and a click alone changes nothing.
class Graph : public juce::Component, public juce::TooltipClient
{
public:
    std::function<void()> onChange;
    std::function<void()> onRightClick;
    bool cancel(); // Esc: back to how it was before the drag
    std::optional<Value> valueInUse() const; // while dragging

    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    juce::String getTooltip() override { return hintFor(grip); }

protected:
    struct Grip // what can be dragged at one place
    {
        std::optional<Value> across, up;
        bool operator==(const Grip&) const = default;
        explicit operator bool() const { return across || up; }
    };
    Graph(Sounds&, const juce::String& name);
    virtual Grip gripAt(juce::Point<float>) const = 0;
    virtual juce::Point<float> travelOf(Grip) const = 0; // pixels for the whole range, across and up
    virtual juce::String hintFor(Grip) const = 0;
    void fillAndStroke(juce::Graphics&, const juce::Path& curve, float left, float right, float bottom, juce::Colour) const;
    static void drawPoint(juce::Graphics&, juce::Point<float>, float size, bool lit, juce::Colour);

    Sounds& sounds;
    Grip grip; // under the mouse, or being dragged

private:
    void move(double across, double up, bool fine);
    bool held = false, begun = false;
    juce::Point<float> pressedAt, last;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Graph)
};

// The level, or how far the cutoff is moved, over time: up during the attack, down to the sustain level,
// and to nothing after the key is released.
class EnvelopeGraph final : public Graph
{
public:
    enum class Kind { level, cutoff };
    EnvelopeGraph(Sounds&, Kind);
    void update(); // call regularly: repaints only after a change
    void paint(juce::Graphics&) override;
private:
    struct Points { juce::Point<float> start, attack, decay, release, end; };
    Points points() const;
    Grip gripAt(juce::Point<float>) const override;
    juce::Point<float> travelOf(Grip) const override;
    juce::String hintFor(Grip) const override;
    const Kind kind;
    const std::array<Value, 4> parts; // attack, decay, sustain, release
    std::array<double, 4> look {}; // along the knobs
    bool inUse = true; // it does something
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EnvelopeGraph)
};

// The response of the filter, as the engine calculates it. Drag anywhere for cutoff and resonance.
class FilterGraph final : public Graph
{
public:
    FilterGraph(Processor&, Sounds&);
    void update();
    void paint(juce::Graphics&) override;
private:
    Grip gripAt(juce::Point<float>) const override { return { Value::cutoff, Value::resonance }; }
    juce::Point<float> travelOf(Grip) const override { return { (float)getWidth(), (float)getHeight() - 2.0f * edge }; }
    juce::String hintFor(Grip) const override;
    double decibels(double frequency) const;
    static constexpr float edge = 14.0f; // above and below the point
    struct Look
    {
        double cutoff = 12000.0, resonance = 0.707, rate = 0.0;
        int type = 0;
        bool on = false;
        bool operator==(const Look&) const = default;
    };
    Processor& processor;
    Look look;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FilterGraph)
};
}
