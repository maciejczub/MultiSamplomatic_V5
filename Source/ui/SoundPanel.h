#pragma once
#include "ControllerButton.h"
#include "Graphs.h"
#include "SoundValue.h"
#include "Waveform.h"

namespace ui
{
// The settings of the selected sounds, below the map or the table of the mixer.
class SoundPanel final : public juce::Component
{
public:
    SoundPanel(Processor&, Sounds&);
    ~SoundPanel() override { listen(false); }
    std::function<void()> onChange;
    std::function<void()> onFold;  // the height has changed, or the waveform wants the whole page

    void update(); // call regularly
    int idealHeight(int windowHeight); // less in a low window
    bool isEnlarged() const { return enlarged; } // instead of the map and the list
    void setEnlarged(bool);
    void setBelowMixer(bool);
    bool isTyping() const;
    bool cancelGesture(); // Esc
    bool listenWithKey(); // Enter has been pressed; false without a sound
    void checkListenKey(); // call regularly: the host can keep the release of the key to itself

    // The value being changed, or pointed at for a moment, when several sounds could differ in it.
    std::optional<Value> valueInUse(bool pointingCounts);

    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override { if (!isVisible()) { listen(false); cutoffController.stopLearning(); resonanceController.stopLearning(); } }

private:
    void setFolded(bool);
    void listen(bool down);
    void showFilterTypes();
    void showFilterScope();
    void changed() { if (onChange) onChange(); }

    // The parts of the panel. Without room for all of them side by side, tabs choose one.
    enum class Part { sample, envelope, filter };
    void show(Part);
    bool isShown(Part) const;
    using Rows = std::vector<std::vector<juce::Component*>>;
    juce::Rectangle<int> header(Part, juce::Rectangle<int>& area);
    void placeValues(juce::Rectangle<int>& area, const Rows&);
    void placeSample(juce::Rectangle<int>);
    void placeEnvelope(juce::Rectangle<int>);
    void placeFilter(juce::Rectangle<int>);
    template <typename F> void forEachValue(F&&);
    template <typename F> void forEachValue(F&&) const;

    static constexpr int headerHeight = 44, footerHeight = 40;
    int bodyHeight() const { return low ? 142 : 172; }

    Processor& processor;
    Sounds& sounds;
    bool folded = false, enlarged = false, low = false, empty = true, belowMixer = false, missing = false, looping = false, shifting = false;
    int listening = -1;
    bool listenKeyDown = false;
    juce::String name, number, waveName;
    enum class Layout { allParts, tabs, sampleOnly } layout = Layout::allParts;
    Part part = Part::sample; // chosen with the tabs
    bool showsCutoff = false; // which of the two envelopes
    void showEnvelope(bool ofCutoff);
    juce::Rectangle<int> nameArea, numberArea, waveNameArea, tabsArea, envelopesArea, modesArea;
    std::array<juce::Rectangle<int>, 3> titles;

    FlatButton play { "Listen", FlatButton::Style::round, FlatButton::Icon::play };
    FlatButton mute { "M" }, solo { "S" };
    FlatButton fold { "Fold the panel", FlatButton::Style::plain, FlatButton::Icon::foldDown };
    FlatButton held { "While held", FlatButton::Style::segment }, oneShot { "One-shot", FlatButton::Style::segment };
    FlatButton loop { "Loop", FlatButton::Style::segment }, loopTail { "Loop, then tail", FlatButton::Style::segment };
    std::array<FlatButton*, 4> modes { &held, &oneShot, &loop, &loopTail }; // in the order of PlayMode

    SoundValue lowKey, highKey, root, lowVelocity, highVelocity, velocityCurve;
    SoundValue level, pan, pitch, velocity;
    Waveform waveform;
    FlatButton reverse { "Reverse" }, keepLength { "Keep length" }, snap { "Snap to zero" }, enlarge { "Enlarge the waveform", FlatButton::Style::plain, FlatButton::Icon::enlarge };
    SoundValue start, end, loopStart, loopEnd, crossfade, softSkip;
    EnvelopeGraph envelope, cutoffEnvelope;
    SoundValue attack, decay, sustain, release;
    FlatButton levelTab { "Level envelope", FlatButton::Style::segment }, cutoffTab { "Cutoff envelope", FlatButton::Style::segment };
    SoundValue filterAmount, filterVelocity, filterAttack, filterDecay, filterSustain, filterRelease;
    FilterGraph filter;
    SoundValue cutoff, resonance;
    ControllerButton cutoffController, resonanceController;
    FlatButton filterPower { "Filter on", FlatButton::Style::plain, FlatButton::Icon::power }, filterType { "Filter type" }, filterScope { "Filter scope" };
    FlatButton sampleTab { "Sample", FlatButton::Style::segment }, envelopeTab { "Envelope", FlatButton::Style::segment }, filterTab { "Filter", FlatButton::Style::segment };
    std::array<FlatButton*, 3> tabs { &sampleTab, &envelopeTab, &filterTab }; // in the order of Part
    SoundValue output, choke, robin, voices, bend;

    std::optional<Value> shownValue;
    const SoundValue* pointedAt = nullptr;
    juce::uint32 pointedSince = 0, shownUntil = 0;
    unsigned int contentWidth = 0; // a checksum of the texts, which decide the layout
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SoundPanel)
};
}
