#pragma once
#include "../PluginProcessor.h"
#include "NoteMap.h"
#include <bitset>
#include <optional>
#include <vector>

namespace ui
{
using Processor = MultiSamplomaticAudioProcessor;
using SlotSet = std::bitset<(size_t)Processor::numSlots>;

// The values that the window changes by dragging or typing, in the units shown to the user.
enum class Value
{
    level,          // gain, 1 = 0 dB
    pan, pitch,
    velocity,       // -1..1: how much velocity changes the level, below zero harder is quieter
    attack, decay, sustain, release, cutoff, resonance, crossfade,
    start, end, loopStart, loopEnd, // positions in the file, 0..1, also for a reversed sound
    bend, voices, output, choke, robin, // output counts from 1, group 0 = off
    filterAttack, filterDecay, filterSustain, filterRelease, // the envelope of the cutoff
    filterAmount, filterVelocity,  // in octaves, and how much softer notes reduce it
    softSkip,       // part of the used file that the softest notes leave out, shown as time
    velocityCurve,  // 0..2: linear, soft, hard
    lowKey, highKey, root, lowVelocity, highVelocity,
    count
};

struct ValueRange
{
    double low, high, initial;
    enum class Scale { linear, power, logarithmic } scale = Scale::linear;
    bool whole = false;
    double toTravel(double value) const;   // 0..1 along a knob
    double fromTravel(double travel) const;
};
const ValueRange& rangeOf(Value);

inline bool isPosition(Value v) { return v >= Value::start && v <= Value::loopEnd; }
inline bool isTime(Value v) { return isPosition(v) || v == Value::softSkip; } // in a file: a part of its length
inline bool isFilter(Value v) { return v == Value::cutoff || v == Value::resonance; }

// A MIDI controller that moves the cutoff or the resonance of a filter.
struct Controller
{
    int number = -1;             // -1 = none
    int atZero = 0, atFull = 100; // percent of the value's travel at controller values 0 and 127
    bool operator==(const Controller&) const = default;
};

// What a held or released key does to a sound.
enum class PlayMode { held, oneShot, loop, loopThenTail };

enum class Arrange { oneKeyEach, spread, layersByName, layersByLoudness, layersByPeak, reverseLayers, fullVelocity, wholeKeyboard };

// Which sounds are selected, and every change made to them. Knows nothing about the window, so that
// the map, the list and the mixer share one selection and behave the same. Message thread only.
class Sounds
{
public:
    explicit Sounds(Processor&);

    // A sound is a slot with a file, also when that file is missing. Empty slots are never selected.
    bool exists(int slot) const;
    bool isMissing(int slot) const { return processor.isSampleMissing(slot); }
    SlotSet all() const;

    const SlotSet& selected() const { return selection; }
    bool isSelected(int slot) const { return slot >= 0 && slot < Processor::numSlots && selection[(size_t)slot]; }
    int focused() const { return focus; } // the sound that single displays show, -1 = none
    void click(int slot, bool toggle, bool range, const SlotSet& visible);
    void select(const SlotSet&);
    void focusOn(int slot) { if (isSelected(slot)) focus = slot; }
    void prune(); // after undo, a deleted sound or another project
    void step(int direction); // to the next or previous sound

    // What the menu of a sound offers for its file, if someone can do it.
    enum class FileAction { replace, showPath, openFolder };
    std::function<void(FileAction, int slot)> onFileAction;

    // The search of the list narrows down what other views offer. The selection stays.
    void leaveOut(const SlotSet& slots) { hidden = slots; }
    bool isFound(int slot) const { return exists(slot) && !hidden[(size_t)slot]; }
    SlotSet found() const { return all() & ~hidden; }

    // Selects a sound that was played since the last call, if allowed. Several selected sounds stay
    // selected, and so does one that was played itself, for example as one of several layers.
    bool follow(bool allowed);

    // Applies to the whole selection when the sound belongs to it.
    void toggleMute(int slot) { toggle(slot, &Processor::Slot::muted); }
    void toggleSolo(int slot) { toggle(slot, &Processor::Slot::soloed); }
    void clearMutes() { clear(&Processor::Slot::muted); }
    bool allReversed(const SlotSet& targets) const;
    void setReversed(bool reversed, const SlotSet& targets) { write(targets & all(), &Processor::Slot::reverse, reversed); }
    bool allKeepLength(const SlotSet& targets) const;
    void setKeepLength(bool keep, const SlotSet& targets) { write(targets & all(), &Processor::Slot::keepLength, keep); }
    void clearSolos() { clear(&Processor::Slot::soloed); }

    // Each sound has its own filter, or all sounds share one. Then every function below that takes a sound
    // or several of them reads and changes the shared filter.
    bool sharedFilter() const { return processor.globalFilterMode.load(); }
    void shareFilter(bool);
    bool filterOn(int slot) const;
    void setFilterOn(bool, const SlotSet& targets);
    int filterType(int slot) const; // 0..3: low-pass, high-pass, band-pass, notch
    void setFilterType(int, const SlotSet& targets);
    Controller controller(int slot, Value) const;
    // Several calls with the same flag are one undo step.
    void setControllerNumber(Value, int number, const SlotSet& targets, bool& recorded);
    void setControllerRange(Value, int atZero, int atFull, const SlotSet& targets, bool& recorded);

    double get(int slot, Value) const;
    double seconds(int slot) const;              // length of the file, 0 = missing
    double secondsOf(int slot, Value) const;     // of what the value is a part of
    juce::Range<double> limits(int slot, Value) const; // the end stays behind the start, and the loop between them

    // Dragging moves every target by the same amount, so differences between sounds survive, and one
    // drag is one undo step. The reference is the sound under the mouse: only it snaps to round values.
    // A point on a graph can move two values at once.
    void beginDrag(Value, const SlotSet& targets, int reference, std::optional<Value> second = {});
    bool drag(double travel, bool fine = false, double secondTravel = 0.0); // since the last call, 1 = the whole range

    // For positions, the travel is a part of the reference's file, and every sound moves by the same time.
    // On the waveform a marker of one sound goes to a place in the file, or to a zero crossing of all channels
    // no further than the given number of frames. Without a crossing there it stays where it is.
    bool dragTo(double position, double snapFrames);
    bool dragLoop(double distance); // both ends, since the start of a drag of loopStart

    enum Edge { none = 0, low = 1, high = 2, top = 4, bottom = 8, rootKey = 16 }; // the root takes the edges along, never the reverse
    void beginZoneDrag(int edges, const SlotSet& targets, bool copy = false); // none moves whole zones
    bool dragZones(int keys, int velocities); // since the start of the drag; copies appear with the first real movement
    void endDrag();
    void cancelDrag(); // back to how it was

    // Typed or chosen values are the same for every target.
    bool setAll(Value, double value, const SlotSet& targets);
    bool setTime(Value, double seconds, const SlotSet& targets); // typed times in a file
    bool reset(Value v, const SlotSet& targets) { return setAll(v, rangeOf(v).initial, targets); }
    void reset(const std::vector<Value>&, const SlotSet& targets); // in one undo step
    bool arrange(Arrange, const SlotSet& targets);

    PlayMode playMode(int slot) const;
    bool setPlayMode(PlayMode, const SlotSet& targets);
    int robinOrder(int group) const; // 0..3: sequential, random, random without repeats, shuffle
    bool setRobinOrder(int group, int order);

    int room() const { return Processor::numSlots - (int)all().count(); }
    int freeRobin() const; // the first round robin group after those in use
    // Adds and selects all of them, or changes nothing and tells which file cannot be read.
    std::vector<int> add(const std::vector<Processor::NewSound>&, juce::File& unreadable);
    notes::Zone zoneOf(int slot) const;
    bool place(const std::vector<int>& slots, const std::vector<notes::Zone>&); // keeps the groups
    bool canDuplicate(const SlotSet& targets) const;
    bool duplicate(const SlotSet& targets);          // selects the copies
    // Empties the slots. The other sounds stay in theirs, so they go on playing and keep their automation.
    bool remove(const SlotSet& targets);

private:
    using Flag = std::atomic<bool> Processor::Slot::*;
    void toggle(int slot, Flag);
    void clear(Flag);
    void write(const SlotSet&, Flag, bool value);

    struct Zone { int slot, low, high, root, bottom, top; };
    std::vector<Zone> zonesOf(const SlotSet&) const;
    bool write(const std::vector<Zone>&, bool& recorded);
    void write(int slot, Value, double);
    bool apply(const std::vector<std::pair<int, double>>&, Value, bool& recorded);

    Processor& processor;
    SlotSet selection, hidden;
    std::array<unsigned int, (size_t)Processor::numSlots> playedBefore {};
    int focus = -1;

    SlotSet holders(Value, const SlotSet& targets) const; // a shared filter is one value, not one for each sound
    template <typename T, typename Where> bool store(const SlotSet& targets, T value, bool& recorded, Where&&);
    std::atomic<int>& controllerNumber(int slot, Value) const;
    std::atomic<int>& controllerRange(int slot, Value) const;

    double limited(int slot, Value, double) const;

    struct Start { int slot; double value; };
    struct Drag
    {
        Value value = Value::level;
        std::vector<Start> starts; // the reference comes first
        double travelled = 0.0;
    };
    Drag startOf(Value, const SlotSet& targets, int reference) const;
    bool move(Drag&, double travel, bool fine);
    bool movePositions(Drag&, double travel);
    Drag first, second;
    double loopLength = 0.0;
    std::vector<Zone> zoneStarts;
    int zoneEdges = none;
    bool copying = false; // copies are still to be made
    SlotSet copied;       // what they were made from
    bool dragRecorded = false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Sounds)
};
}
