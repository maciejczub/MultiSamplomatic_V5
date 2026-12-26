#include "Sounds.h"
#include <cmath>
#include <utility>

namespace ui
{
namespace
{
    constexpr double timeCurve = 3.2; // short times get most of the knob
    using Scale = ValueRange::Scale;
    const ValueRange ranges[]
    {
        { 0, 2, 1 }, { -1, 1, 0 }, { -24, 24, 0 }, { -1, 1, 1 },
        { 0.001, 5, 0.005, Scale::power }, { 0.001, 5, 0.08, Scale::power }, { 0, 1, 0.85 }, { 0.001, 10, 0.12, Scale::power },
        { 20, 20000, 12000, Scale::logarithmic }, { 0.1, 10, 0.707, Scale::logarithmic }, { 0, 100, 0 },
        { 0, 1, 0 }, { 0, 1, 1 }, { 0, 1, 0 }, { 0, 1, 1 },
        { 0, 24, 1 }, { 1, 64, 64, Scale::linear, true }, { 1, Processor::numOutputs, 1, Scale::linear, true },
        { 0, 16, 0, Scale::linear, true }, { 0, 16, 0, Scale::linear, true },
        { 0.001, 5, 0.005, Scale::power }, { 0.02, 5, 0.2, Scale::power }, { 0, 1, 0 }, { 0.02, 10, 0.2, Scale::power }, { -8, 8, 0 }, { 0, 1, 0 },
        { 0, 1, 0, Scale::power }, { 0, 2, 0, Scale::linear, true },
        { 0, 127, 0, Scale::linear, true }, { 0, 127, 127, Scale::linear, true }, { 0, 127, 60, Scale::linear, true },
        { 1, 127, 1, Scale::linear, true }, { 1, 127, 127, Scale::linear, true }
    };
    static_assert(std::size(ranges) == (size_t)Value::count);

    double limited(double v, const ValueRange& r) { return juce::jlimit(r.low, r.high, r.whole ? std::round(v) : v); }

    // Round values that are easy to miss by hand.
    double snapped(Value v, double x, bool fine)
    {
        if (v == Value::pitch) return fine ? std::round(x * 100.0) / 100.0 : std::round(x); // cents or semitones
        if (v == Value::filterAmount) return fine ? std::round(x * 100.0) / 100.0 : std::round(x * 10.0) / 10.0;
        if (fine) return x;
        if (v == Value::level && std::abs(x - 1.0) < 0.012) return 1.0;
        if (v == Value::pan && std::abs(x) < 0.02) return 0.0;
        return x;
    }

    constexpr float shortest = 0.0001f; // the smallest part of a file that the engine plays

    // The nearest place where all channels are zero at the same moment, on straight lines between the
    // samples. A silent channel sets no condition.
    std::optional<double> zeroCrossing(const Processor::SampleData& sample, double target, double radius, double low, double high)
    {
        const auto& audio = sample.audio;
        const int n = audio.getNumSamples(), channels = audio.getNumChannels();
        std::optional<double> found;
        double best = radius;
        const auto consider = [&](double position)
        {
            const double candidate = (float)(position / n), distance = std::abs(position - target); // stored as float
            if (candidate < low || candidate > high || distance > best || (found && distance >= best)) return;
            best = distance;
            found = candidate;
        };
        for (int i = juce::jmax(0, (int)std::floor(target - radius)); i <= juce::jmin(n - 1, (int)std::ceil(target + radius)); ++i)
        {
            double root = -1.0;
            bool valid = true;
            for (int c = 0; c < channels && valid; ++c)
            {
                const double a = audio.getSample(c, i), b = audio.getSample(c, juce::jmin(i + 1, n - 1));
                if (juce::exactlyEqual(a, 0.0) && juce::exactlyEqual(b, 0.0)) continue;
                valid = !juce::exactlyEqual(a, b) && !(a > 0.0 && b > 0.0) && !(a < 0.0 && b < 0.0);
                if (!valid) break;
                const double t = a / (a - b);
                valid = root < 0.0 || std::abs(t - root) <= 1.0e-12;
                root = t;
            }
            if (!valid) continue;
            if (root >= 0.0) { consider(i + root); continue; }
            const double from = juce::jmax((double)i, low * n), to = juce::jmin((double)juce::jmin(i + 1, n - 1), high * n);
            if (from <= to) consider(juce::jlimit(from, to, target)); // silence
        }
        return found;
    }

    struct Loudness { double meanSquare = 0.0, peak = 0.0; };
    Loudness loudnessOf(const Processor::SampleData& sample)
    {
        Loudness l; std::int64_t n = 0;
        for (int c = 0; c < sample.audio.getNumChannels(); ++c)
        {
            const float* data = sample.audio.getReadPointer(c);
            for (int i = 0; i < sample.audio.getNumSamples(); ++i, ++n)
            {
                const double v = data[i];
                l.meanSquare += v * v; l.peak = juce::jmax(l.peak, std::abs(v));
            }
        }
        if (n > 0) l.meanSquare /= (double)n;
        return l;
    }
}

const ValueRange& rangeOf(Value v) { return ranges[(size_t)v]; }

double ValueRange::toTravel(double v) const
{
    v = juce::jlimit(low, high, v);
    if (scale == Scale::logarithmic) return std::log(v / low) / std::log(high / low);
    const double t = (v - low) / (high - low);
    return scale == Scale::power ? std::pow(t, 1.0 / timeCurve) : t;
}

double ValueRange::fromTravel(double t) const
{
    t = juce::jlimit(0.0, 1.0, t);
    if (scale == Scale::logarithmic) return low * std::pow(high / low, t);
    return low + (high - low) * (scale == Scale::power ? std::pow(t, timeCurve) : t);
}

//==============================================================================
Sounds::Sounds(Processor& p) : processor(p) { follow(false); }

bool Sounds::exists(int slot) const
{
    return slot >= 0 && slot < Processor::numSlots && std::atomic_load(&processor.getSlot(slot).sample) != nullptr;
}

SlotSet Sounds::all() const
{
    SlotSet s;
    for (int i = 0; i < Processor::numSlots; ++i) s[(size_t)i] = exists(i);
    return s;
}

void Sounds::select(const SlotSet& wanted)
{
    selection = wanted & all();
    if (isSelected(focus)) return;
    focus = -1;
    for (int i = 0; i < Processor::numSlots && focus < 0; ++i) if (selection[(size_t)i]) focus = i;
}

void Sounds::prune() { select(selection); }

void Sounds::click(int slot, bool toggle, bool range, const SlotSet& visible)
{
    if (!exists(slot)) return;
    if (range && exists(focus)) // from the focused sound, which stays the anchor for the next Shift-click
    {
        SlotSet wanted = toggle ? selection : SlotSet();
        for (int i = juce::jmin(focus, slot); i <= juce::jmax(focus, slot); ++i)
            if (visible[(size_t)i] || i == slot) wanted.set((size_t)i);
        wanted.set((size_t)focus);
        select(wanted);
        return;
    }
    SlotSet wanted = toggle ? selection : SlotSet();
    wanted[(size_t)slot] = !(toggle && selection[(size_t)slot]);
    if (wanted[(size_t)slot]) focus = slot;
    select(wanted);
}

void Sounds::step(int direction)
{
    const auto visible = found();
    int slot = focus < 0 && direction < 0 ? Processor::numSlots : focus;
    do slot += direction; while (slot >= 0 && slot < Processor::numSlots && !visible[(size_t)slot]);
    click(slot, false, false, visible);
}

bool Sounds::follow(bool allowed)
{
    SlotSet played;
    for (size_t i = 0; i < played.size(); ++i)
    {
        const auto count = processor.slotTriggerCount[i].load(std::memory_order_relaxed);
        played[i] = count != std::exchange(playedBefore[i], count);
    }
    played &= all();
    if (!allowed || played.none() || selection.count() > 1 || (isSelected(focus) && played[(size_t)focus])) return false;
    int lowest = 0;
    while (!played[(size_t)lowest]) ++lowest;
    click(lowest, false, false, played);
    return true;
}

//==============================================================================
void Sounds::write(const SlotSet& targets, Flag flag, bool value)
{
    bool changes = false;
    for (int i = 0; i < Processor::numSlots; ++i) changes = changes || (targets[(size_t)i] && (processor.getSlot(i).*flag).load() != value);
    if (!changes) return;
    processor.recordUndoState();
    {
        const juce::ScopedLock lock(processor.getCallbackLock()); // all of them from the same audio block
        for (int i = 0; i < Processor::numSlots; ++i) if (targets[(size_t)i]) (processor.getSlot(i).*flag).store(value);
    }
    processor.notifyStateChanged();
}

void Sounds::toggle(int slot, Flag flag)
{
    if (!exists(slot)) return;
    SlotSet targets;
    targets.set((size_t)slot);
    write(isSelected(slot) ? selection : targets, flag, !(processor.getSlot(slot).*flag).load());
}

void Sounds::clear(Flag flag) { write(~SlotSet(), flag, false); }

//==============================================================================
double Sounds::get(int slot, Value v) const
{
    const auto& s = processor.getSlot(slot);
    const auto read = [&]() -> double
    {
        switch (v)
        {
            case Value::level:        return s.gain.load();
            case Value::pan:          return s.pan.load();
            case Value::pitch:        return s.pitch.load();
            case Value::velocity:     return s.invertVolumeVelocity.load() ? -s.volumeVelocitySensitivity.load() : s.volumeVelocitySensitivity.load();
            case Value::attack:       return s.attack.load();
            case Value::decay:        return s.decay.load();
            case Value::sustain:      return s.sustain.load();
            case Value::release:      return s.release.load();
            case Value::cutoff:       return (sharedFilter() ? processor.globalFilterCutoff : s.filterCutoff).load();
            case Value::resonance:    return (sharedFilter() ? processor.globalFilterResonance : s.filterResonance).load();
            case Value::crossfade:    return s.loopCrossfadeMs.load();
            case Value::start:        return s.start.load();
            case Value::end:          return s.end.load();
            // As the engine plays it: a loop never reaches past the trimmed part.
            case Value::loopStart:    return juce::jmax(s.start.load(), juce::jmin(s.end.load(), s.loopStart.load()));
            case Value::loopEnd:      return juce::jmax(s.start.load(), s.loopStart.load(), juce::jmin(s.end.load(), s.loopEnd.load()));
            case Value::bend:         return s.bendRange.load();
            case Value::voices:       return s.polyphony.load();
            case Value::output:       return s.output.load() + 1;
            case Value::choke:        return s.chokeGroup.load();
            case Value::robin:        return s.rrGroup.load();
            case Value::filterAttack:   return s.filterAttack.load();
            case Value::filterDecay:    return s.filterDecay.load();
            case Value::filterSustain:  return s.filterSustain.load();
            case Value::filterRelease:  return s.filterRelease.load();
            case Value::filterAmount:   return s.filterEnvAmount.load();
            case Value::filterVelocity: return s.filterEnvVelocity.load();
            case Value::softSkip:     return s.startVelocity.load();
            case Value::velocityCurve: return s.velocityCurve.load();
            case Value::lowKey:       return s.lowKey.load();
            case Value::highKey:      return s.highKey.load();
            case Value::root:         return s.midiNote.load();
            case Value::lowVelocity:  return s.lowVelocity.load();
            case Value::highVelocity: return s.highVelocity.load();
            case Value::count:        break;
        }
        return 0.0;
    };
    // A damaged project can hold anything; the window and the drags must still get a number.
    const double value = read();
    return std::isfinite(value) ? ui::limited(value, rangeOf(v)) : rangeOf(v).initial;
}

void Sounds::write(int slot, Value v, double x)
{
    auto& s = processor.getSlot(slot);
    const int n = juce::roundToInt(x);
    switch (v)
    {
        // Host parameters: automation has to see the change.
        case Value::level:        processor.editSlotMixFromUI(slot, false, (float)x); break;
        case Value::pan:          processor.editSlotMixFromUI(slot, true, (float)x); break;
        case Value::cutoff:
        case Value::resonance:
            if (sharedFilter()) processor.editGlobalFilterFromUI(v == Value::resonance, (float)x);
            else processor.editSlotFilterFromUI(slot, v == Value::resonance, (float)x);
            break;
        case Value::pitch:        s.pitch.store((float)x); break;
        case Value::velocity:     s.volumeVelocitySensitivity.store((float)std::abs(x)); s.invertVolumeVelocity.store(x < 0.0); break;
        case Value::attack:       s.attack.store((float)x); break;
        case Value::decay:        s.decay.store((float)x); break;
        case Value::sustain:      s.sustain.store((float)x); break;
        case Value::release:      s.release.store((float)x); break;
        case Value::crossfade:    s.loopCrossfadeMs.store((float)x); break;
        case Value::start:        s.start.store((float)x); break;
        case Value::end:          s.end.store((float)x); break;
        case Value::loopStart:    s.loopStart.store((float)x); break;
        case Value::loopEnd:      s.loopEnd.store((float)x); break;
        case Value::bend:         s.bendRange.store((float)x); break;
        case Value::voices:       s.polyphony.store(n); break;
        case Value::output:       s.output.store(n - 1); break;
        case Value::choke:        s.chokeGroup.store(n); break;
        case Value::robin:        s.rrGroup.store(n); break;
        case Value::filterAttack:   s.filterAttack.store((float)x); break;
        case Value::filterDecay:    s.filterDecay.store((float)x); break;
        case Value::filterSustain:  s.filterSustain.store((float)x); break;
        case Value::filterRelease:  s.filterRelease.store((float)x); break;
        case Value::filterAmount:   s.filterEnvAmount.store((float)x); break;
        case Value::filterVelocity: s.filterEnvVelocity.store((float)x); break;
        case Value::softSkip:     s.startVelocity.store((float)x); break;
        case Value::velocityCurve: s.velocityCurve.store(n); break;
        // The other end of a zone and its root give way, so that a zone is never inside out.
        case Value::lowKey:       s.highKey.store(juce::jmax(n, s.highKey.load())); s.midiNote.store(juce::jmax(n, s.midiNote.load())); s.lowKey.store(n); break;
        case Value::highKey:      s.lowKey.store(juce::jmin(n, s.lowKey.load())); s.midiNote.store(juce::jmin(n, s.midiNote.load())); s.highKey.store(n); break;
        case Value::root:         s.lowKey.store(juce::jmin(n, s.lowKey.load())); s.highKey.store(juce::jmax(n, s.highKey.load())); s.midiNote.store(n); break;
        case Value::lowVelocity:  s.highVelocity.store(juce::jmax(n, s.highVelocity.load())); s.lowVelocity.store(n); break;
        case Value::highVelocity: s.lowVelocity.store(juce::jmin(n, s.lowVelocity.load())); s.highVelocity.store(n); break;
        case Value::count:        break;
    }
}

SlotSet Sounds::holders(Value v, const SlotSet& targets) const
{
    if (!isFilter(v) || !sharedFilter() || (targets & all()).none()) return targets;
    SlotSet one;
    int holder = focus;
    if (holder < 0 || !targets[(size_t)holder] || !exists(holder)) for (holder = 0; !targets[(size_t)holder] || !exists(holder);) ++holder;
    one.set((size_t)holder);
    return one;
}

template <typename T, typename Where>
bool Sounds::store(const SlotSet& targets, T value, bool& recorded, Where&& where)
{
    bool changed = false;
    for (int i = 0; i < Processor::numSlots; ++i)
    {
        if (!targets[(size_t)i] || !exists(i)) continue;
        std::atomic<T>& setting = where(i);
        if (setting.load() == value) continue;
        if (!std::exchange(recorded, true)) processor.recordUndoState();
        setting.store(value);
        changed = true;
    }
    if (changed) processor.notifyStateChanged();
    return changed;
}

bool Sounds::filterOn(int slot) const { return (sharedFilter() ? processor.globalFilterEnabled : processor.getSlot(slot).filterEnabled).load(); }
int Sounds::filterType(int slot) const { return juce::jlimit(0, 3, (sharedFilter() ? processor.globalFilterType : processor.getSlot(slot).filterType).load()); }

void Sounds::setFilterOn(bool on, const SlotSet& targets)
{
    bool recorded = false;
    store(targets, on, recorded, [this](int i) -> auto& { return sharedFilter() ? processor.globalFilterEnabled : processor.getSlot(i).filterEnabled; });
}

void Sounds::setFilterType(int type, const SlotSet& targets)
{
    bool recorded = false;
    store(targets, juce::jlimit(0, 3, type), recorded, [this](int i) -> auto& { return sharedFilter() ? processor.globalFilterType : processor.getSlot(i).filterType; });
}

void Sounds::shareFilter(bool shared)
{
    if (shared == sharedFilter()) return;
    processor.recordUndoState();
    auto& p = processor;
    const auto near = [](float a, float b, float tolerance) { return std::abs(a - b) < tolerance; };
    const bool untouched = !p.globalFilterEnabled.load() && p.globalFilterType.load() == 0 && p.globalCutoffCC.load() < 0 && p.globalResonanceCC.load() < 0
                           && near(p.globalFilterCutoff.load(), 12000.0f, 1.0f) && near(p.globalFilterResonance.load(), 0.707f, 0.001f);
    if (shared && untouched && exists(focus)) // a shared filter that was never used starts as the one shown now
    {
        const auto& s = p.getSlot(focus);
        p.globalFilterEnabled.store(s.filterEnabled.load());
        p.globalFilterType.store(s.filterType.load());
        p.globalCutoffCC.store(s.cutoffCC.load()); p.globalCutoffRange.store(s.cutoffRange.load());
        p.globalResonanceCC.store(s.resonanceCC.load()); p.globalResonanceRange.store(s.resonanceRange.load());
        p.editGlobalFilterFromUI(false, (float)get(focus, Value::cutoff));
        p.editGlobalFilterFromUI(true, (float)get(focus, Value::resonance));
    }
    p.globalFilterMode.store(shared);
    p.notifyStateChanged();
}

std::atomic<int>& Sounds::controllerNumber(int slot, Value v) const
{
    auto& s = processor.getSlot(slot);
    if (sharedFilter()) return v == Value::resonance ? processor.globalResonanceCC : processor.globalCutoffCC;
    return v == Value::resonance ? s.resonanceCC : s.cutoffCC;
}

std::atomic<int>& Sounds::controllerRange(int slot, Value v) const
{
    auto& s = processor.getSlot(slot);
    if (sharedFilter()) return v == Value::resonance ? processor.globalResonanceRange : processor.globalCutoffRange;
    return v == Value::resonance ? s.resonanceRange : s.cutoffRange;
}

Controller Sounds::controller(int slot, Value v) const
{
    const int range = juce::jlimit(0, 100 + 101 * 100, controllerRange(slot, v).load()); // both ends in one number
    return { controllerNumber(slot, v).load(), range % 101, range / 101 };
}

void Sounds::setControllerNumber(Value v, int number, const SlotSet& targets, bool& recorded)
{
    store(targets, juce::jlimit(-1, 119, number), recorded, [this, v](int i) -> auto& { return controllerNumber(i, v); });
}

void Sounds::setControllerRange(Value v, int atZero, int atFull, const SlotSet& targets, bool& recorded)
{
    store(targets, juce::jlimit(0, 100, atZero) + 101 * juce::jlimit(0, 100, atFull), recorded, [this, v](int i) -> auto& { return controllerRange(i, v); });
}

bool Sounds::allReversed(const SlotSet& targets) const
{
    for (int i = 0; i < Processor::numSlots; ++i) if (targets[(size_t)i] && !processor.getSlot(i).reverse.load()) return false;
    return targets.any();
}

bool Sounds::allKeepLength(const SlotSet& targets) const
{
    for (int i = 0; i < Processor::numSlots; ++i) if (targets[(size_t)i] && !processor.getSlot(i).keepLength.load()) return false;
    return targets.any();
}

double Sounds::seconds(int slot) const
{
    if (slot < 0 || slot >= Processor::numSlots) return 0.0;
    const auto sample = std::atomic_load(&processor.getSlot(slot).sample);
    return sample && sample->sourceRate > 0.0 ? sample->audio.getNumSamples() / sample->sourceRate : 0.0;
}

double Sounds::secondsOf(int slot, Value v) const { return seconds(slot) * (v == Value::softSkip ? get(slot, Value::end) - get(slot, Value::start) : 1.0); }

juce::Range<double> Sounds::limits(int slot, Value v) const
{
    // In float, like the stored positions.
    const float start = (float)get(slot, Value::start), end = (float)get(slot, Value::end), gap = juce::jmin(shortest, end - start);
    const auto range = [](float low, float high) { return juce::Range<double>(low, juce::jmax(low, high)); };
    switch (v)
    {
        case Value::start:     return range(0.0f, end - shortest);
        case Value::end:       { const float low = juce::jmin(1.0f, start + shortest); return range(low, 1.0f); }
        case Value::loopStart: return range(start, (float)get(slot, Value::loopEnd) - gap);
        case Value::loopEnd:   { const float low = juce::jmin(end, (float)get(slot, Value::loopStart) + gap); return range(low, end); }
        default:               return { rangeOf(v).low, rangeOf(v).high };
    }
}

double Sounds::limited(int slot, Value v, double x) const
{
    return isPosition(v) ? (double)(float)limits(slot, v).clipValue(x) : ui::limited(x, rangeOf(v));
}

bool Sounds::apply(const std::vector<std::pair<int, double>>& values, Value v, bool& recorded)
{
    bool changed = false;
    for (const auto& [slot, x] : values)
    {
        if (!std::isfinite(x) || !exists(slot)) continue;
        const double to = limited(slot, v, x), difference = std::abs(to - get(slot, v));
        if (isPosition(v) ? difference <= 0.0 : difference < 1.0e-6) continue; // one sample of a long file is less
        if (!recorded) { processor.recordUndoState(); recorded = true; }
        write(slot, v, to);
        changed = true;
    }
    if (changed) processor.notifyStateChanged();
    return changed;
}

bool Sounds::setAll(Value v, double x, const SlotSet& targets)
{
    std::vector<std::pair<int, double>> values;
    const auto slots = holders(v, targets);
    for (int i = 0; i < Processor::numSlots; ++i) if (slots[(size_t)i]) values.emplace_back(i, x);
    bool recorded = false;
    return apply(values, v, recorded);
}

void Sounds::reset(const std::vector<Value>& values, const SlotSet& targets)
{
    bool recorded = false;
    for (const auto v : values)
    {
        std::vector<std::pair<int, double>> initial;
        const auto slots = holders(v, targets);
        for (int i = 0; i < Processor::numSlots; ++i) if (slots[(size_t)i]) initial.emplace_back(i, rangeOf(v).initial);
        apply(initial, v, recorded);
    }
}

bool Sounds::setTime(Value v, double time, const SlotSet& targets)
{
    std::vector<std::pair<int, double>> values;
    for (int i = 0; i < Processor::numSlots; ++i)
        if (const double length = targets[(size_t)i] ? secondsOf(i, v) : 0.0; length > 0.0) values.emplace_back(i, time / length);
    bool recorded = false;
    return apply(values, v, recorded);
}

//==============================================================================
Sounds::Drag Sounds::startOf(Value v, const SlotSet& targets, int reference) const
{
    Drag d;
    d.value = v;
    const auto slots = holders(v, targets);
    for (int i = 0; i < Processor::numSlots; ++i)
        if (slots[(size_t)i] && exists(i) && (!isPosition(v) || seconds(i) > 0.0)) d.starts.push_back({ i, get(i, v) });
    const auto it = std::find_if(d.starts.begin(), d.starts.end(), [&](const Start& s) { return s.slot == reference; });
    if (it != d.starts.end()) std::iter_swap(d.starts.begin(), it);
    return d;
}

void Sounds::beginDrag(Value v, const SlotSet& targets, int reference, std::optional<Value> other)
{
    endDrag();
    first = startOf(v, targets, reference);
    if (other) second = startOf(*other, targets, reference);
    if (v == Value::loopStart && !first.starts.empty()) loopLength = get(first.starts.front().slot, Value::loopEnd) - first.starts.front().value;
}

bool Sounds::drag(double travel, bool fine, double secondTravel)
{
    const bool one = move(first, travel, fine), other = move(second, secondTravel, fine);
    // Shaping the filter on its graph turns it on, within the same undo step.
    if ((one || other) && first.value == Value::cutoff && !second.starts.empty())
    {
        SlotSet slots;
        for (const auto& s : first.starts) slots.set((size_t)s.slot);
        store(slots, true, dragRecorded, [this](int i) -> auto& { return sharedFilter() ? processor.globalFilterEnabled : processor.getSlot(i).filterEnabled; });
    }
    return one || other;
}

bool Sounds::movePositions(Drag& d, double travel)
{
    const double time = seconds(d.starts.front().slot); // of the whole travel
    double lowest = -1.0, highest = 1.0;
    for (const auto& s : d.starts)
    {
        const double scale = seconds(s.slot) / time;
        const auto range = limits(s.slot, d.value);
        lowest = juce::jmin(lowest, (range.getStart() - s.value) * scale);
        highest = juce::jmax(highest, (range.getEnd() - s.value) * scale);
    }
    d.travelled = juce::jlimit(lowest, highest, d.travelled + travel);
    std::vector<std::pair<int, double>> values;
    for (const auto& s : d.starts) values.emplace_back(s.slot, s.value + d.travelled * time / juce::jmax(1.0e-9, seconds(s.slot)));
    return apply(values, d.value, dragRecorded);
}

bool Sounds::dragTo(double position, double snapFrames)
{
    if (first.starts.empty() || !isPosition(first.value) || !std::isfinite(position)) return false;
    const int slot = first.starts.front().slot;
    const auto range = limits(slot, first.value);
    position = range.clipValue(position);
    if (snapFrames > 0.0)
    {
        const auto sample = std::atomic_load(&processor.getSlot(slot).sample);
        if (!sample || sample->audio.getNumSamples() == 0) return false;
        const auto crossing = zeroCrossing(*sample, position * sample->audio.getNumSamples(), snapFrames, range.getStart(), range.getEnd());
        if (!crossing) return false;
        position = *crossing;
    }
    return apply({ { slot, position } }, first.value, dragRecorded);
}

bool Sounds::dragLoop(double distance)
{
    if (first.starts.empty() || first.value != Value::loopStart || !std::isfinite(distance)) return false;
    const auto [slot, from] = first.starts.front();
    const double begin = get(slot, Value::start), last = get(slot, Value::end);
    const double to = juce::jlimit(begin, juce::jmax(begin, last - loopLength), from + distance);
    const float newStart = (float)to, newEnd = (float)juce::jmin(last, to + loopLength);
    auto& s = processor.getSlot(slot);
    if (juce::exactlyEqual((double)newStart, get(slot, Value::loopStart))) return false;
    if (!std::exchange(dragRecorded, true)) processor.recordUndoState();
    s.loopStart.store(newStart); s.loopEnd.store(newEnd);
    processor.notifyStateChanged();
    return true;
}

bool Sounds::move(Drag& d, double travel, bool fine)
{
    if (d.starts.empty() || !std::isfinite(travel)) return false;
    if (isPosition(d.value)) return movePositions(d, travel);
    const auto& range = rangeOf(d.value);
    const double from = range.toTravel(d.starts.front().value);

    // Past the point where the last sound reaches its limit, further movement would only have to be undone
    // before anything moves back. Levels keep their ratios, so there the quietest sound decides.
    double lowest = 1.0, highest = 0.0;
    for (const auto& s : d.starts) { const double t = range.toTravel(s.value); lowest = juce::jmin(lowest, t); highest = juce::jmax(highest, t); }
    const bool ratios = d.value == Value::level && d.starts.front().value > 0.0;
    d.travelled = ratios ? juce::jlimit(-from, juce::jmax(1.0 - from, lowest > 0.0 ? juce::jmin(1.0, from / lowest - from) : 1.0), d.travelled + travel)
                       : juce::jlimit(-highest, 1.0 - lowest, d.travelled + travel);

    double to = from + d.travelled;
    if (std::abs(d.travelled) > 1.0e-9 && to > 0.0 && to < 1.0) to = range.toTravel(snapped(d.value, range.fromTravel(to), fine));

    std::vector<std::pair<int, double>> values;
    for (const auto& s : d.starts)
    {
        double x = s.value;
        if (std::abs(to - from) > 1.0e-9) // otherwise exactly the value from before the drag
            x = ratios ? s.value * to / from : range.fromTravel(range.toTravel(s.value) + to - from);
        values.emplace_back(s.slot, x);
    }
    return apply(values, d.value, dragRecorded);
}

void Sounds::endDrag()
{
    first = {}; second = {};
    zoneStarts.clear();
    dragRecorded = copying = false;
    copied.reset();
}

void Sounds::cancelDrag()
{
    const auto originals = copied;
    if (dragRecorded) processor.undo();
    endDrag();
    if (originals.any()) select(originals); else prune();
}

//==============================================================================
std::vector<Sounds::Zone> Sounds::zonesOf(const SlotSet& targets) const
{
    std::vector<Zone> zones;
    for (int i = 0; i < Processor::numSlots; ++i)
        if (targets[(size_t)i] && exists(i))
            zones.push_back({ i, (int)get(i, Value::lowKey), (int)get(i, Value::highKey), (int)get(i, Value::root),
                              (int)get(i, Value::lowVelocity), (int)get(i, Value::highVelocity) });
    return zones;
}

bool Sounds::write(const std::vector<Zone>& zones, bool& recorded)
{
    bool changed = false;
    for (const auto& z : zones)
    {
        auto& s = processor.getSlot(z.slot);
        if (!exists(z.slot) || (s.lowKey.load() == z.low && s.highKey.load() == z.high && s.midiNote.load() == z.root
            && s.lowVelocity.load() == z.bottom && s.highVelocity.load() == z.top)) continue;
        if (!recorded) { processor.recordUndoState(); recorded = true; }
        s.lowKey.store(z.low); s.highKey.store(z.high); s.midiNote.store(z.root);
        s.lowVelocity.store(z.bottom); s.highVelocity.store(z.top);
        changed = true;
    }
    if (changed) processor.notifyStateChanged();
    return changed;
}

void Sounds::beginZoneDrag(int edges, const SlotSet& targets, bool copy)
{
    endDrag();
    zoneEdges = edges;
    copying = copy;
    zoneStarts = zonesOf(targets);
}

bool Sounds::dragZones(int keys, int velocities)
{
    if (zoneStarts.empty()) return false;
    // The group stops as a whole when its first zone reaches a limit.
    int left = -127, right = 127, down = -126, up = 126;
    for (const auto& z : zoneStarts)
    {
        if (zoneEdges == none) { left = juce::jmax(left, -z.low); right = juce::jmin(right, 127 - z.high); down = juce::jmax(down, 1 - z.bottom); up = juce::jmin(up, 127 - z.top); }
        if (zoneEdges & low)    { left = juce::jmax(left, -z.low);          right = juce::jmin(right, z.high - z.low); }
        if (zoneEdges & high)   { left = juce::jmax(left, z.low - z.high);  right = juce::jmin(right, 127 - z.high); }
        if (zoneEdges & top)    { down = juce::jmax(down, z.bottom - z.top); up = juce::jmin(up, 127 - z.top); }
        if (zoneEdges & bottom) { down = juce::jmax(down, 1 - z.bottom);     up = juce::jmin(up, z.top - z.bottom); }
        if (zoneEdges & rootKey) { left = juce::jmax(left, -z.root);         right = juce::jmin(right, 127 - z.root); }
    }
    const int x = juce::jlimit(left, right, keys), y = juce::jlimit(down, up, velocities);
    if (copying)
    {
        if (x == 0 && y == 0) return false; // a copy exactly on top of the original would go unnoticed
        SlotSet originals;
        for (const auto& z : zoneStarts) originals.set((size_t)z.slot);
        const auto starting = zoneStarts;
        const int edges = zoneEdges;
        if (!duplicate(originals)) return false;
        zoneStarts = starting;
        zoneEdges = edges;
        size_t next = 0;
        for (int i = 0; i < Processor::numSlots; ++i) if (selection[(size_t)i]) zoneStarts[next++].slot = i;
        copied = originals;
        dragRecorded = true; // the copy and its movement are one undo step
    }
    auto zones = zoneStarts;
    for (auto& z : zones)
    {
        if (zoneEdges == none) { z.low += x; z.high += x; z.root += x; z.bottom += y; z.top += y; continue; }
        if (zoneEdges & rootKey) { z.root += x; z.low = juce::jmin(z.low, z.root); z.high = juce::jmax(z.high, z.root); continue; }
        if (zoneEdges & low) z.low += x;
        if (zoneEdges & high) z.high += x;
        if (zoneEdges & top) z.top += y;
        if (zoneEdges & bottom) z.bottom += y;
        z.root = juce::jlimit(z.low, z.high, z.root);
    }
    return write(zones, dragRecorded);
}

PlayMode Sounds::playMode(int slot) const
{
    const auto& s = processor.getSlot(slot);
    if (s.oneShot.load()) return PlayMode::oneShot;
    return !s.loop.load() ? PlayMode::held : s.sustainLoop.load() ? PlayMode::loopThenTail : PlayMode::loop;
}

bool Sounds::setPlayMode(PlayMode mode, const SlotSet& targets)
{
    bool recorded = false;
    for (int i = 0; i < Processor::numSlots; ++i)
    {
        if (!targets[(size_t)i] || !exists(i) || playMode(i) == mode) continue;
        if (!std::exchange(recorded, true)) processor.recordUndoState();
        auto& s = processor.getSlot(i);
        s.oneShot.store(mode == PlayMode::oneShot);
        s.sustainLoop.store(mode == PlayMode::loopThenTail);
        s.loop.store(mode == PlayMode::loop || mode == PlayMode::loopThenTail);
    }
    if (recorded) processor.notifyStateChanged();
    return recorded;
}

int Sounds::robinOrder(int group) const { return group >= 1 && group <= 16 ? processor.rrMode[(size_t)group].load() : 0; }

bool Sounds::setRobinOrder(int group, int order)
{
    if (group < 1 || group > 16 || order < 0 || order > 3 || robinOrder(group) == order) return false;
    processor.recordUndoState();
    processor.rrMode[(size_t)group].store(order);
    processor.notifyStateChanged();
    return true;
}

int Sounds::freeRobin() const
{
    int last = 0;
    for (int i = 0; i < Processor::numSlots; ++i) if (exists(i)) last = juce::jmax(last, processor.getSlot(i).rrGroup.load());
    return juce::jmin(16, last + 1);
}

std::vector<int> Sounds::add(const std::vector<Processor::NewSound>& added, juce::File& unreadable)
{
    endDrag();
    const auto slots = processor.addSounds(added, unreadable);
    if (slots.empty()) return slots;
    SlotSet wanted;
    for (const int slot : slots) wanted.set((size_t)slot);
    select(wanted);
    focusOn(slots.front());
    return slots;
}

notes::Zone Sounds::zoneOf(int slot) const
{
    const auto& s = processor.getSlot(slot);
    return { s.lowKey.load(), s.highKey.load(), s.midiNote.load(), s.lowVelocity.load(), s.highVelocity.load(), s.rrGroup.load() };
}

bool Sounds::place(const std::vector<int>& slots, const std::vector<notes::Zone>& wanted)
{
    endDrag();
    std::vector<Zone> zones;
    for (size_t i = 0; i < slots.size() && i < wanted.size(); ++i)
        zones.push_back({ slots[i], wanted[i].low, wanted[i].high, wanted[i].root, wanted[i].bottom, wanted[i].top });
    bool recorded = false;
    return write(zones, recorded);
}

bool Sounds::canDuplicate(const SlotSet& targets) const
{
    const auto used = all();
    return (targets & used).any() && (targets & used).count() + used.count() <= used.size();
}

bool Sounds::duplicate(const SlotSet& targets)
{
    endDrag();
    std::vector<int> sources;
    for (int i = 0; i < Processor::numSlots; ++i) if (targets[(size_t)i] && exists(i)) sources.push_back(i);
    const auto copies = processor.duplicateSlots(sources);
    if (copies.empty()) return false;
    SlotSet wanted;
    int newFocus = copies.front();
    for (size_t i = 0; i < copies.size(); ++i)
    {
        wanted.set((size_t)copies[i]);
        if (sources[i] == focus) newFocus = copies[i];
    }
    select(wanted);
    focusOn(newFocus);
    return true;
}

bool Sounds::remove(const SlotSet& targets)
{
    endDrag();
    const auto existing = targets & all();
    if (existing.none()) return false;
    processor.recordUndoState();
    for (int i = 0; i < Processor::numSlots; ++i) if (existing[(size_t)i]) processor.clearSample(i);
    prune();
    processor.notifyStateChanged();
    return true;
}

bool Sounds::arrange(Arrange how, const SlotSet& targets)
{
    auto zones = zonesOf(targets);
    const int n = (int)zones.size();
    const bool layers = how == Arrange::layersByName || how == Arrange::layersByLoudness || how == Arrange::layersByPeak;
    if (n == 0 || (layers && n > 127)) return false; // there are 127 velocities

    int lowest = 127, last = 0;
    for (const auto& z : zones) { lowest = juce::jmin(lowest, z.low); last = juce::jmax(last, z.high); }

    if (layers || how == Arrange::oneKeyEach || how == Arrange::spread)
    {
        struct Key { juce::String name; double level; };
        std::array<Key, (size_t)Processor::numSlots> keys;
        for (const auto& z : zones)
        {
            const auto sample = std::atomic_load(&processor.getSlot(z.slot).sample);
            auto& key = keys[(size_t)z.slot];
            key = { juce::File(sample->path).getFileName(), 0.0 };
            if (how == Arrange::layersByLoudness) key.level = loudnessOf(*sample).meanSquare;
            if (how == Arrange::layersByPeak) key.level = loudnessOf(*sample).peak;
        }
        std::stable_sort(zones.begin(), zones.end(), [&](const Zone& a, const Zone& b)
        {
            const auto& x = keys[(size_t)a.slot]; const auto& y = keys[(size_t)b.slot];
            return juce::exactlyEqual(x.level, y.level) ? x.name.compareNatural(y.name) < 0 : x.level < y.level;
        });
    }

    const int width = how == Arrange::spread ? juce::jmax(1, (last - lowest + 1) / n) : 1;
    const int start = juce::jmin(lowest, 128 - n * width);
    for (int i = 0; i < n; ++i)
    {
        auto& z = zones[(size_t)i];
        switch (how)
        {
            case Arrange::oneKeyEach: z.low = z.high = z.root = start + i; z.bottom = 1; z.top = 127; break;
            case Arrange::spread:
                z.low = start + i * width;
                z.high = i == n - 1 ? juce::jmax(last, z.low) : z.low + width - 1;
                z.bottom = 1; z.top = 127;
                break;
            case Arrange::layersByName: case Arrange::layersByLoudness: case Arrange::layersByPeak:
                z.low = lowest; z.high = last;
                z.bottom = 1 + i * 127 / n; z.top = (i + 1) * 127 / n;
                break;
            case Arrange::reverseLayers: { const int b = z.bottom; z.bottom = 128 - z.top; z.top = 128 - b; break; }
            case Arrange::fullVelocity: z.bottom = 1; z.top = 127; break;
            case Arrange::wholeKeyboard: z.low = 0; z.high = 127; break;
        }
        z.root = juce::jlimit(z.low, z.high, z.root);
    }
    bool recorded = false;
    return write(zones, recorded);
}
}
