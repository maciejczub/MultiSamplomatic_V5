#include "PluginProcessor.h"
#include <bit>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <limits>
#include <utility>
#include <algorithm>
#include "ui/PluginWindow.h"
#if JUCE_INTEL
 #include <emmintrin.h>
#endif


namespace
{
// Finds the value between two frames of a sample from the frames around them, with a sinc in a Kaiser window.
// Taking the nearest frame instead would add noise that follows the sound at only about -30 dB.
struct Interpolator
{
    static constexpr int taps = 12, phases = 256;
    static constexpr double window = 7.0; // higher: less noise, but also less of the highest treble

    Interpolator()
    {
        const auto bessel = [](double x)
        {
            double sum = 1.0, term = 1.0;
            for (int k = 1; term > 1.0e-12 * sum; ++k) { term *= x * x / (4.0 * k * k); sum += term; }
            return sum;
        };
        for (int phase = 0; phase <= phases; ++phase)
        {
            auto* row = weights.data() + phase * taps;
            double sum = 0.0;
            for (int i = 0; i < taps; ++i)
            {
                const double x = i - (taps / 2 - 1) - phase / (double)phases, edge = 2.0 * x / taps, inside = 1.0 - edge * edge;
                const double angle = juce::MathConstants<double>::pi * x;
                double weight = inside <= 0.0 ? 0.0 : std::sin(angle) / angle * bessel(window * std::sqrt(inside));
                if (phase % phases == 0) weight = std::abs(x) < 0.5 ? 1.0 : 0.0; // exactly on a frame
                row[i] = (float)weight;
                sum += weight;
            }
            for (int i = 0; i < taps; ++i) row[i] = (float)(row[i] / sum);
        }
    }

    void read(const float* sourceL, const float* sourceR, float fraction, float& left, float& right) const
    {
        const float place = fraction * (float)phases;
        const int phase = juce::jmin(phases - 1, (int)place); // a fraction can be rounded up to 1
        const float between = place - (float)phase;
        const float* a = weights.data() + phase * taps;
        const float* b = a + taps;
#if JUCE_INTEL
        const __m128 mix = _mm_set1_ps(between);
        __m128 sumL = _mm_setzero_ps(), sumR = _mm_setzero_ps();
        for (int i = 0; i < taps; i += 4)
        {
            const __m128 from = _mm_load_ps(a + i);
            const __m128 weight = _mm_add_ps(from, _mm_mul_ps(mix, _mm_sub_ps(_mm_load_ps(b + i), from)));
            sumL = _mm_add_ps(sumL, _mm_mul_ps(weight, _mm_loadu_ps(sourceL + i)));
            sumR = _mm_add_ps(sumR, _mm_mul_ps(weight, _mm_loadu_ps(sourceR + i)));
        }
        __m128 sums = _mm_add_ps(_mm_unpacklo_ps(sumL, sumR), _mm_unpackhi_ps(sumL, sumR));
        sums = _mm_add_ps(sums, _mm_movehl_ps(sums, sums));
        left = _mm_cvtss_f32(sums);
        right = _mm_cvtss_f32(_mm_shuffle_ps(sums, sums, 1));
#else
        left = right = 0.0f;
        for (int i = 0; i < taps; ++i)
        {
            const float weight = a[i] + between * (b[i] - a[i]);
            left += weight * sourceL[i];
            right += weight * sourceR[i];
        }
#endif
    }

    static_assert(taps % 4 == 0);
    alignas(16) std::array<float, (size_t)((phases + 1) * taps)> weights;
};
const Interpolator interpolator;

// One shared atomic value for MIDI, host automation, state and DSP.
// Host writes do not call back into the host or create undo entries.
class MasterParameter final : public juce::AudioProcessorParameterWithID
{
public:
    MasterParameter(const juce::String& id, const juce::String& name,
                    std::atomic<float>& value, bool isPan)
        : juce::AudioProcessorParameterWithID(juce::ParameterID { id, 1 }, name),
          target(value), pan(isPan) {}
    float getValue() const override { const auto v = target.load(); return pan ? (v + 1.0f) * 0.5f : v; }
    void setValue(float v) override
    {
        v = juce::jlimit(0.0f, 1.0f, v);
        target.store(pan ? 2.0f * v - 1.0f : v);
    }
    float getDefaultValue() const override { return pan ? 0.5f : 1.0f; }
    juce::String getText(float v, int maxLength) const override
    {
        juce::String text;
        if (pan) {
            const float balance = (2.0f * v - 1.0f) * 100.0f;
            text = std::abs(balance) < 0.05f ? juce::String("Centre") : juce::String(std::abs(balance), 1) + (balance < 0 ? "% L" : "% R");
        } else text = juce::String(v * 100.0f, 1) + "%";
        return maxLength > 0 ? text.substring(0, maxLength) : text;
    }
    float getValueForText(const juce::String& input) const override
    {
        const auto text = input.trim().toLowerCase();
        if (pan && (text == "centre" || text == "center")) return 0.5f;
        float v = text.getFloatValue() / 100.0f;
        if (pan) {
            if (text.endsWith("l")) v = -std::abs(v);
            if (text.endsWith("r")) v = std::abs(v);
            v = (v + 1.0f) * 0.5f;
        }
        return juce::jlimit(0.0f, 1.0f, v);
    }
private:
    std::atomic<float>& target;
    const bool pan;
};
// Slot parameters retain their identity even when sample contents move.
class SlotVolumeParameter final : public juce::AudioProcessorParameterWithID
{
public:
    SlotVolumeParameter(const juce::String& id, const juce::String& name, std::atomic<float>& value)
        : juce::AudioProcessorParameterWithID(juce::ParameterID { id, 1 }, name), target(value) {}
    float getValue() const override { return juce::jlimit(0.0f, 1.0f, target.load() * 0.5f); }
    void setValue(float v) override { target.store(2.0f * juce::jlimit(0.0f, 1.0f, v)); }
    float getDefaultValue() const override { return 0.5f; }
    juce::String getText(float v, int maxLength) const override
    {
        auto text = v <= 0.0f ? juce::String("-inf dB") : juce::String(20.0f * std::log10(2.0f * v), 1) + " dB";
        return maxLength > 0 ? text.substring(0, maxLength) : text;
    }
    float getValueForText(const juce::String& input) const override
    {
        if (input.trim().toLowerCase().contains("inf")) return 0.0f;
        return juce::jlimit(0.0f, 1.0f, 0.5f * std::pow(10.0f, input.getFloatValue() / 20.0f));
    }
private:
    std::atomic<float>& target;
};
class GlobalFilterParameter final : public juce::AudioProcessorParameterWithID
{
public:
    GlobalFilterParameter(const juce::String& id, const juce::String& name,
                          std::atomic<float>& value, bool isQ)
        : juce::AudioProcessorParameterWithID(juce::ParameterID { id, 1 }, name),
          target(value), q(isQ) {}
    float normalize(float v) const
    {
        return q ? (juce::jlimit(0.1f, 10.0f, v) - 0.1f) / 9.9f
                 : std::log(juce::jlimit(20.0f, 20000.0f, v) / 20.0f) / std::log(1000.0f);
    }
    float physical(float v) const
    {
        v = juce::jlimit(0.0f, 1.0f, v);
        return q ? 0.1f + 9.9f * v : 20.0f * std::pow(1000.0f, v);
    }
    float getValue() const override { return normalize(target.load()); }
    void setValue(float v) override { target.store(physical(v)); }
    float getDefaultValue() const override { return normalize(q ? 0.707f : 12000.0f); }
    juce::String getText(float v, int maxLength) const override
    {
        auto text = juce::String(physical(v), q ? 3 : 1) + (q ? " Q" : " Hz");
        return maxLength > 0 ? text.substring(0, maxLength) : text;
    }
    float getValueForText(const juce::String& input) const override
    {
        auto text = input.trim().toLowerCase();
        float value = text.getFloatValue();
        if (!q && text.contains("khz")) value *= 1000.0f;
        return normalize(value);
    }
private:
    std::atomic<float>& target;
    const bool q;
};

}

void MultiSamplomaticAudioProcessor::editMasterFromUI(int target, float value)
{
    auto* parameter = target == 1 ? masterVolumeParameter : masterPanParameter;
    const float normalized = juce::jlimit(0.0f, 1.0f, target == 1 ? value : (value + 1.0f) * 0.5f);
    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost(normalized);
    parameter->endChangeGesture();
    notifyStateChanged();
}

void MultiSamplomaticAudioProcessor::editGlobalFilterFromUI(bool resonance, float value)
{
    auto* parameter = static_cast<GlobalFilterParameter*>(resonance ? globalQParameter : globalFrequencyParameter);
    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost(parameter->normalize(value));
    parameter->endChangeGesture();
    notifyStateChanged();
}

void MultiSamplomaticAudioProcessor::editSlotFilterFromUI(int index, bool resonance, float value)
{
    if (index < 0 || index >= numSlots) return;
    auto* parameter = static_cast<GlobalFilterParameter*>(resonance ? slotQParameters[(size_t)index] : slotFrequencyParameters[(size_t)index]);
    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost(parameter->normalize(value));
    parameter->endChangeGesture();
}

void MultiSamplomaticAudioProcessor::editSlotMixFromUI(int index, bool pan, float value)
{
    if (index < 0 || index >= numSlots) return;
    auto* parameter = pan ? slotPanParameters[(size_t)index] : slotVolumeParameters[(size_t)index];
    const float normalized = juce::jlimit(0.0f, 1.0f, pan ? (value + 1.0f) * 0.5f : value * 0.5f);
    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost(normalized);
    parameter->endChangeGesture();
}

MultiSamplomaticAudioProcessor::MultiSamplomaticAudioProcessor()
    : AudioProcessor([] {
    BusesProperties buses;
    for (int i = 0; i < numOutputs; ++i)
        buses = buses.withOutput("Output " + juce::String(i + 1),
            juce::AudioChannelSet::stereo(), true);
    return buses;
        }())
{
    masterVolumeParameter = new MasterParameter("master_volume", "Master Volume", masterVolume, false);
    masterPanParameter = new MasterParameter("master_pan", "Master Pan", masterPan, true);
    addParameter(masterVolumeParameter);
    addParameter(masterPanParameter);
    globalFrequencyParameter = new GlobalFilterParameter("global_filter_frequency", "Global Filter Frequency", globalFilterCutoff, false);
    globalQParameter = new GlobalFilterParameter("global_filter_q", "Global Filter Q", globalFilterResonance, true);
    addParameter(globalFrequencyParameter);
    addParameter(globalQParameter);
    for (int i = 0; i < numSlots; ++i)
    {
        const auto number = juce::String(i + 1).paddedLeft('0', 3);
        auto& slot = slots[(size_t)i];
        slotVolumeParameters[(size_t)i] = new SlotVolumeParameter("slot_" + number + "_volume", "Slot " + number + " Volume", slot.gain);
        slotPanParameters[(size_t)i] = new MasterParameter("slot_" + number + "_pan", "Slot " + number + " Pan", slot.pan, true);
        addParameter(slotVolumeParameters[(size_t)i]);
        addParameter(slotPanParameters[(size_t)i]);
        // Register all four parameters together for each fixed slot ID.
        slotFrequencyParameters[(size_t)i] = new GlobalFilterParameter("slot_" + number + "_filter_frequency", "Slot " + number + " Filter Frequency", slot.filterCutoff, false);
        slotQParameters[(size_t)i] = new GlobalFilterParameter("slot_" + number + "_filter_q", "Slot " + number + " Filter Q", slot.filterResonance, true);
        addParameter(slotFrequencyParameters[(size_t)i]);
        addParameter(slotQParameters[(size_t)i]);
    }
    formatManager.registerBasicFormats();
    for (auto& wheel : pitchWheelValues) wheel.store(8192);
    for (auto& active : activeSlotVoices) active.store(false);
    for (int i = 0; i < numSlots; ++i)
    {
        slotWasAssigned[(size_t)i].store(false);
        // Preserve V3's original assignments; use unique notes for every new slot.
        slots[(size_t)i].midiNote.store(defaultMidiNoteForSlot(i));
        slots[(size_t)i].lowKey.store(defaultMidiNoteForSlot(i));
        slots[(size_t)i].highKey.store(defaultMidiNoteForSlot(i));
        slots[(size_t)i].output.store(0);
    }
}


MultiSamplomaticAudioProcessor::UndoSnapshot MultiSamplomaticAudioProcessor::makeUndoSnapshot() const
{
    UndoSnapshot state;
    for (int g = 1; g <= 16; ++g) state.rrModes[g] = rrMode[g].load();
    state.globalCutoffRange = globalCutoffRange.load(); state.globalResonanceRange = globalResonanceRange.load();
    state.globalCutoffCC = globalCutoffCC.load(); state.globalResonanceCC = globalResonanceCC.load();
    state.globalFilterMode = globalFilterMode.load();
    state.globalFilterEnabled = globalFilterEnabled.load();
    state.globalFilterType = globalFilterType.load();
    state.globalFilterCutoff = globalFilterCutoff.load();
    state.globalFilterResonance = globalFilterResonance.load();
    state.pitchBendRange = pitchBendRange.load();
    state.pitchMode = pitchMode.load();
    state.midiFollowSelection = midiFollowSelection.load();
    state.kitFile = getKitFile();
    for (int i = 0; i < numSlots; ++i)
    {
        const auto& source = slots[(size_t)i];
        auto& dest = state.slots[(size_t)i];
        dest.sample = std::atomic_load(&source.sample);
        dest.assigned = slotWasAssigned[(size_t)i].load();
        dest.oneShot = source.oneShot.load();
        dest.muted = source.muted.load(); dest.soloed = source.soloed.load();
        dest.chokeGroup = source.chokeGroup.load();
        dest.rrGroup = source.rrGroup.load();
        dest.loop = source.loop.load();
        dest.sustainLoop = source.sustainLoop.load();
        dest.loopStart = source.loopStart.load(); dest.loopEnd = source.loopEnd.load();
        dest.loopCrossfadeMs = source.loopCrossfadeMs.load();
        dest.lowVelocity = source.lowVelocity.load(); dest.highVelocity = source.highVelocity.load();
        dest.keepLength = source.keepLength.load();
        dest.reverse = source.reverse.load(); dest.gain = source.gain.load(); dest.pan = source.pan.load();
        dest.pitch = source.pitch.load(); dest.bendRange = source.bendRange.load(); dest.output = source.output.load();
        dest.midiNote = source.midiNote.load(); dest.lowKey = source.lowKey.load(); dest.highKey = source.highKey.load();
        dest.volumeVelocitySensitivity = source.volumeVelocitySensitivity.load();
        dest.invertVolumeVelocity = source.invertVolumeVelocity.load();
        dest.velocityCurve = source.velocityCurve.load(); dest.startVelocity = source.startVelocity.load();
        dest.start = source.start.load(); dest.end = source.end.load(); dest.attack = source.attack.load();
        dest.decay = source.decay.load(); dest.sustain = source.sustain.load(); dest.release = source.release.load();
        dest.cutoffRange = source.cutoffRange.load(); dest.resonanceRange = source.resonanceRange.load();
        dest.cutoffCC = source.cutoffCC.load(); dest.resonanceCC = source.resonanceCC.load();
        dest.filterEnabled = source.filterEnabled.load(); dest.filterCutoff = source.filterCutoff.load();
        dest.filterResonance = source.filterResonance.load(); dest.filterType = source.filterType.load();
        dest.filterEnvAmount = source.filterEnvAmount.load(); dest.filterEnvVelocity = source.filterEnvVelocity.load();
        dest.filterAttack = source.filterAttack.load(); dest.filterDecay = source.filterDecay.load();
        dest.filterSustain = source.filterSustain.load(); dest.filterRelease = source.filterRelease.load();
        dest.polyphony = source.polyphony.load();
    }
    return state;
}

void MultiSamplomaticAudioProcessor::restoreUndoSnapshot(const UndoSnapshot& state)
{
    if (state.masterTarget != 0)
    {
        editMasterFromUI(state.masterTarget, state.masterValue);
        return;
    }
    std::array<std::shared_ptr<const SampleData>, numSlots> replaced; // released after the lock
    {
    // Slot indices are used by live voices. Synchronise structural changes
    // with processBlock and stop voices whose source is being replaced.
    const juce::ScopedLock lock(getCallbackLock());
    for (int g = 1; g <= 16; ++g) rrMode[g].store(state.rrModes[g]);
    for (int i = 0; i < numSlots; ++i)
    {
        if (std::atomic_load(&slots[(size_t)i].sample) != state.slots[(size_t)i].sample)
        {
            for (auto& voice : voices)
                if (voice.slot == i) voice.active = false;
            activeSlotVoices[(size_t)i].store(false);
            if (pendingAuditionSlot.load() == i) pendingAuditionSlot.store(-1);
            if (heldAuditionSlot.load() == i) heldAuditionSlot.store(-1);
            if (lastMidiTriggeredSlot.load() == i) lastMidiTriggeredSlot.store(-1);
        }
    }
    for (int i = 0; i < numSlots; ++i)
    {
        auto& dest = slots[(size_t)i];
        const auto& source = state.slots[(size_t)i];
        replaced[(size_t)i] = std::atomic_exchange(&dest.sample, source.sample);
        slotWasAssigned[(size_t)i].store(source.assigned);
        dest.oneShot.store(source.oneShot);
        dest.muted.store(source.muted); dest.soloed.store(source.soloed);
        dest.chokeGroup.store(source.chokeGroup);
        dest.rrGroup.store(source.rrGroup);
        dest.loop.store(source.loop && !source.oneShot);
        dest.sustainLoop.store(source.sustainLoop);
        dest.loopStart.store(source.loopStart); dest.loopEnd.store(source.loopEnd);
        dest.loopCrossfadeMs.store(source.loopCrossfadeMs);
        dest.lowVelocity.store(source.lowVelocity); dest.highVelocity.store(source.highVelocity);
        dest.keepLength.store(source.keepLength);
        dest.reverse.store(source.reverse); dest.gain.store(source.gain); dest.pan.store(source.pan);
        dest.pitch.store(source.pitch); dest.bendRange.store(source.bendRange); dest.output.store(source.output);
        dest.midiNote.store(source.midiNote); dest.lowKey.store(source.lowKey); dest.highKey.store(source.highKey);
        dest.volumeVelocitySensitivity.store(source.volumeVelocitySensitivity);
        dest.invertVolumeVelocity.store(source.invertVolumeVelocity);
        dest.velocityCurve.store(source.velocityCurve); dest.startVelocity.store(source.startVelocity);
        dest.start.store(source.start); dest.end.store(source.end); dest.attack.store(source.attack);
        dest.decay.store(source.decay); dest.sustain.store(source.sustain); dest.release.store(source.release);
        dest.cutoffRange.store(source.cutoffRange); dest.resonanceRange.store(source.resonanceRange);
        dest.cutoffCC.store(source.cutoffCC); dest.resonanceCC.store(source.resonanceCC);
        dest.filterEnabled.store(source.filterEnabled); dest.filterCutoff.store(source.filterCutoff);
        dest.filterResonance.store(source.filterResonance); dest.filterType.store(source.filterType);
        dest.filterEnvAmount.store(source.filterEnvAmount); dest.filterEnvVelocity.store(source.filterEnvVelocity);
        dest.filterAttack.store(source.filterAttack); dest.filterDecay.store(source.filterDecay);
        dest.filterSustain.store(source.filterSustain); dest.filterRelease.store(source.filterRelease);
        dest.polyphony.store(source.polyphony);
    }
    globalCutoffRange.store(state.globalCutoffRange); globalResonanceRange.store(state.globalResonanceRange);
    globalCutoffCC.store(state.globalCutoffCC); globalResonanceCC.store(state.globalResonanceCC);
    globalFilterMode.store(state.globalFilterMode); globalFilterEnabled.store(state.globalFilterEnabled);
    globalFilterType.store(state.globalFilterType); globalFilterCutoff.store(state.globalFilterCutoff);
    globalFilterResonance.store(state.globalFilterResonance); pitchBendRange.store(state.pitchBendRange);
    midiFollowSelection.store(state.midiFollowSelection);
    }
    setPitchMode(state.pitchMode);
    setKitFile(state.kitFile);
    if (state.master) { editMasterFromUI(1, state.master->first); editMasterFromUI(2, state.master->second); }
    notifyStateChanged();
}

std::vector<int> MultiSamplomaticAudioProcessor::duplicateSlots(const std::vector<int>& sources)
{
    auto state = makeUndoSnapshot();
    std::vector<int> copies;
    int dest = 0;
    for (const int source : sources)
    {
        if (source < 0 || source >= numSlots || !state.slots[(size_t)source].sample) return {};
        while (dest < numSlots && state.slots[(size_t)dest].sample) ++dest;
        if (dest == numSlots) return {};
        state.slots[(size_t)dest] = state.slots[(size_t)source];
        state.slots[(size_t)dest].assigned = true;
        copies.push_back(dest);
    }
    if (copies.empty()) return {};
    recordUndoState();
    restoreUndoSnapshot(state);
    pruneUndoHistoryMemory();
    return copies;
}

std::vector<int> MultiSamplomaticAudioProcessor::addSounds(const std::vector<NewSound>& sounds, juce::File& unreadable, int firstSlot)
{
    unreadable = juce::File();
    auto state = makeUndoSnapshot();
    std::vector<int> added;
    std::map<juce::String, std::shared_ptr<const SampleData>> files;
    for (int i = juce::jmax(0, firstSlot); i < numSlots && added.size() < sounds.size(); ++i)
    {
        if (firstSlot >= 0 && isSampleMissing(i)) return {};
        if (firstSlot >= 0 || !state.slots[(size_t)i].sample) added.push_back(i);
    }
    if (sounds.empty() || added.size() < sounds.size()) return {};
    for (size_t i = 0; i < sounds.size(); ++i)
    {
        const auto& sound = sounds[i];
        auto& data = files[sound.file.getFullPathName()]; // several sounds can be parts of one file
        if (data == nullptr) data = sound.file.existsAsFile() ? readSample(sound.file) : nullptr;
        const double seconds = data != nullptr && data->sourceRate > 0.0 ? data->audio.getNumSamples() / data->sourceRate : 0.0;
        if (seconds <= 0.0 || sound.startSeconds < 0.0 || sound.startSeconds >= seconds) { unreadable = sound.file; return {}; }
        auto& slot = state.slots[(size_t)added[i]];
        if (firstSlot < 0 || !slot.assigned)
        {
            slot = {}; // an emptied slot can still hold settings of its former sound
            slot.assigned = true;
            slot.lowKey = sound.low; slot.midiNote = sound.root; slot.highKey = sound.high;
            slot.lowVelocity = sound.bottom; slot.highVelocity = sound.top;
            slot.rrGroup = sound.rrGroup;
        }
        slot.sample = data;
        slot.start = slot.loopStart = 0.0f;
        slot.end = slot.loopEnd = 1.0f;
        if (sound.endSeconds > sound.startSeconds)
        {
            slot.start = (float)juce::jmin(0.9999, sound.startSeconds / seconds);
            slot.end = (float)juce::jlimit((double)slot.start + 0.0001, 1.0, sound.endSeconds / seconds);
        }
    }
    recordUndoState();
    restoreUndoSnapshot(state);
    for (size_t i = 0; i < sounds.size(); ++i) applyEmbeddedWaveLoop(added[i], sounds[i].file);
    pruneUndoHistoryMemory();
    notifyStateChanged();
    return added;
}

void MultiSamplomaticAudioProcessor::pruneUndoHistoryMemory()
{
    auto retainedBytes = [this]() -> size_t
    {
        std::unordered_set<const SampleData*> liveSamples;
        std::unordered_set<const SampleData*> retainedSamples;
        for (const auto& slot : slots)
        {
            auto sample = std::atomic_load(&slot.sample);
            if (sample) liveSamples.insert(sample.get());
        }
        auto collect = [&](const std::deque<UndoSnapshot>& history)
        {
            for (const auto& state : history)
                for (const auto& slot : state.slots)
                    if (slot.sample && liveSamples.find(slot.sample.get()) == liveSamples.end())
                        retainedSamples.insert(slot.sample.get());
        };
        collect(undoHistory);
        collect(redoHistory);
        size_t bytes = 0;
        for (const auto* sample : retainedSamples)
            bytes += (size_t)sample->audio.getNumChannels() * (size_t)sample->audio.getNumSamples() * sizeof(float);
        return bytes;
    };

    while (retainedBytes() > maxUndoRetainedAudioBytes && (!undoHistory.empty() || !redoHistory.empty()))
    {
        // Discard the oldest available history first; the newest actions remain useful.
        if (!undoHistory.empty()) undoHistory.pop_front();
        else redoHistory.pop_front();
    }
}

void MultiSamplomaticAudioProcessor::recordUndoState()
{
    undoHistory.push_back(makeUndoSnapshot());
    while (undoHistory.size() > maxUndoSteps) undoHistory.pop_front();
    redoHistory.clear();
    pruneUndoHistoryMemory();
}

void MultiSamplomaticAudioProcessor::recordMasterUndoState(int target)
{
    UndoSnapshot state;
    state.masterTarget = target;
    state.masterValue = (target == 1 ? masterVolume : masterPan).load();
    undoHistory.push_back(std::move(state));
    while (undoHistory.size() > maxUndoSteps) undoHistory.pop_front();
    redoHistory.clear();
    pruneUndoHistoryMemory();
}

bool MultiSamplomaticAudioProcessor::undo()
{
    if (undoHistory.empty()) return false;
    if (undoHistory.back().masterTarget != 0)
    {
        UndoSnapshot state; state.masterTarget = undoHistory.back().masterTarget;
        state.masterValue = (state.masterTarget == 1 ? masterVolume : masterPan).load();
        redoHistory.push_back(std::move(state));
    }
    else
    {
        redoHistory.push_back(makeUndoSnapshot());
        if (undoHistory.back().master) redoHistory.back().master = { masterVolume.load(), masterPan.load() };
    }
    while (redoHistory.size() > maxUndoSteps) redoHistory.pop_front();
    auto previous = std::move(undoHistory.back());
    undoHistory.pop_back();
    restoreUndoSnapshot(previous);
    pruneUndoHistoryMemory();
    return true;
}

bool MultiSamplomaticAudioProcessor::redo()
{
    if (redoHistory.empty()) return false;
    if (redoHistory.back().masterTarget != 0)
    {
        UndoSnapshot state; state.masterTarget = redoHistory.back().masterTarget;
        state.masterValue = (state.masterTarget == 1 ? masterVolume : masterPan).load();
        undoHistory.push_back(std::move(state));
    }
    else
    {
        undoHistory.push_back(makeUndoSnapshot());
        if (redoHistory.back().master) undoHistory.back().master = { masterVolume.load(), masterPan.load() };
    }
    while (undoHistory.size() > maxUndoSteps) undoHistory.pop_front();
    auto next = std::move(redoHistory.back());
    redoHistory.pop_back();
    restoreUndoSnapshot(next);
    pruneUndoHistoryMemory();
    return true;
}

void MultiSamplomaticAudioProcessor::prepareToPlay(double sampleRate, int)
{
    // The timer must not build pitch shifters while the sample rate changes.
    const juce::ScopedLock updateLock(pitchShifterUpdateLock);
    resetRRHistory();
    currentSampleRate = sampleRate;
    smoothedMasterGain = masterVolume.load() * masterVolume.load();
    smoothedMasterPan = masterPan.load();
    endAllVoices();
    updatePitchShifters();
}

// REAPER calls this when the plug-in is bypassed, and then sends nothing until that ends: the releases of keys and
// pedals are lost. It also calls this at the start of playback, where notes that are played live must go on.
// The difference is the pause that follows.
void MultiSamplomaticAudioProcessor::reset()
{
    resetTime.store(juce::Time::getMillisecondCounterHiRes());
}

void MultiSamplomaticAudioProcessor::endAllVoices()
{
    for (auto& v : voices) v = {};
    forgetHeldNotes();
    for (auto& wheel : pitchWheelValues) wheel.store(8192);
    pitchWheel.store(8192);
    stopRequested.store(false);
    publishVoices();
}

bool MultiSamplomaticAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    if (layouts.inputBuses.size() != 0 || layouts.outputBuses.size() != numOutputs)
        return false;
    for (const auto& bus : layouts.outputBuses)
        if (bus != juce::AudioChannelSet::stereo()) return false;
    return true;
}

// RIFF smpl stores inclusive end sample indices. Our engine uses an
// exclusive end boundary. Only infinite forward, integer loops are supported.
void MultiSamplomaticAudioProcessor::applyEmbeddedWaveLoop(int index, const juce::File& file)
{
    if (index < 0 || index >= numSlots || !file.hasFileExtension("wav;wave")) return;
    auto& slot = slots[(size_t)index];
    const auto sample = std::atomic_load(&slot.sample);
    if (!sample || sample->audio.getNumSamples() < 2) return;
    const int total = sample->audio.getNumSamples();
    juce::FileInputStream in(file);
    if (!in.openedOk()) return;
    auto u32 = [](const unsigned char* b) -> uint32_t {
        return uint32_t(b[0]) | (uint32_t(b[1]) << 8) | (uint32_t(b[2]) << 16) | (uint32_t(b[3]) << 24);
    };
    unsigned char header[12];
    if (in.read(header, 12) != 12 || std::memcmp(header, "RIFF", 4) != 0
        || std::memcmp(header + 8, "WAVE", 4) != 0) return;
    const auto limit = juce::jmin(in.getTotalLength(), juce::int64(8) + u32(header + 4));
    auto normalise = [total](uint32_t frame) {
        float v = float(double(frame) / total);
        // Avoid rounding down to the preceding frame in the existing DSP.
        if (double(float(total) * v) < double(frame)) v = std::nextafter(v, 1.0f);
        return v;
    };
    while (in.getPosition() + 8 <= limit)
    {
        unsigned char chunk[8];
        if (in.read(chunk, 8) != 8) return;
        const auto size = u32(chunk + 4);
        const auto begin = in.getPosition();
        const auto end = begin + juce::int64(size);
        if (end > limit) return;
        if (std::memcmp(chunk, "smpl", 4) == 0 && size >= 36)
        {
            unsigned char meta[36];
            if (in.read(meta, 36) != 36) return;
            const auto count = u32(meta + 28);
            if (count > (size - 36) / 24) return;
            for (uint32_t i = 0; i < count; ++i)
            {
                unsigned char loop[24];
                if (in.read(loop, 24) != 24) return;
                const auto first = u32(loop + 8), last = u32(loop + 12);
                if (u32(loop + 4) != 0 || u32(loop + 16) != 0 || u32(loop + 20) != 0
                    || first >= last || last >= uint32_t(total)) continue;
                const auto a = normalise(first), b = normalise(last + 1);
                if (a < slot.start.load() || b > slot.end.load()) continue;
                if (double(float(total) * a) >= double(first + 1)
                    || double(float(total) * b) >= double(last + 2)) continue;
                slot.loopStart.store(a); slot.loopEnd.store(b);
                slot.oneShot.store(false); slot.sustainLoop.store(false);
                slot.loopCrossfadeMs.store(0.0f); slot.loop.store(true);
                return;
            }
        }
        if (!in.setPosition(end + (size & 1u))) return;
    }
}

void MultiSamplomaticAudioProcessor::setSlotSample(int index, std::shared_ptr<const SampleData> sample)
{
    // Swapped under the lock, but the previous audio is released after it, on this thread.
    const juce::ScopedLock lock(getCallbackLock());
    if (slots[(size_t)index].sample != sample)
        for (auto& voice : voices) // position and speed belong to the previous audio
            if (voice.slot == index) voice.active = false;
    sample = std::atomic_exchange(&slots[(size_t)index].sample, sample);
}

// Returns the audio of a slot that already uses the same, unchanged file, or decodes the file.
std::shared_ptr<const MultiSamplomaticAudioProcessor::SampleData> MultiSamplomaticAudioProcessor::readSample(const juce::File& file)
{
    const auto path = file.getFullPathName();
    const auto modified = file.getLastModificationTime();
    const auto size = file.getSize();
    for (const auto& slot : slots)
        if (auto loaded = std::atomic_load(&slot.sample); loaded != nullptr && loaded->audio.getNumSamples() > 0
            && loaded->path == path && loaded->modified == modified && loaded->fileSize == size)
            return loaded;

    std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->lengthInSamples > std::numeric_limits<int>::max()
        || reader->numChannels == 0) return {};
    auto data = std::make_shared<SampleData>();
    data->audio.setSize((int) juce::jmin(2u, reader->numChannels), (int) reader->lengthInSamples);
    // Reject files that open but fail during decoding (including compressed formats).
    if (!reader->read(&data->audio, 0, (int) reader->lengthInSamples, 0, true, true)) return {};
    // Floating-point files can contain invalid values, which must never reach the host's mixer.
    for (int channel = 0; channel < data->audio.getNumChannels(); ++channel)
    {
        auto* samples = data->audio.getWritePointer(channel);
        std::replace_if(samples, samples + data->audio.getNumSamples(), [](float value) { return !std::isfinite(value); }, 0.0f);
    }
    data->sourceRate = reader->sampleRate;
    data->path = path;
    data->modified = modified;
    data->fileSize = size;
    return data;
}

bool MultiSamplomaticAudioProcessor::loadSample(int index, const juce::File& file)
{
    if (index < 0 || index >= numSlots || !file.existsAsFile()) return false;
    const auto data = readSample(file);
    if (data == nullptr) return false;
    setSlotSample(index, data);
    slotWasAssigned[(size_t)index].store(true);
    return true;
}


bool MultiSamplomaticAudioProcessor::locateMissingSamples(const juce::String& originalPath, const juce::File& file, bool recordUndo, int onlySlot)
{
    if (originalPath.isEmpty() || !file.existsAsFile()) return false;
    const auto data = readSample(file);
    if (data == nullptr) return false;
    std::array<bool, numSlots> targets {};
    bool found = false;
    for (int i = 0; i < numSlots; ++i)
        if ((onlySlot < 0 || i == onlySlot) && isSampleMissing(i) && getSamplePath(i) == originalPath) targets[(size_t)i] = found = true;
    if (!found) return false;
    if (recordUndo) recordUndoState();
    for (int i = 0; i < numSlots; ++i)
        if (targets[(size_t)i])
            setSlotSample(i, data);
    notifyStateChanged();
    return true;
}


void MultiSamplomaticAudioProcessor::assignNextAvailableKey(int index)
{
    if (index < 0 || index >= numSlots) return;
    auto& target = slots[(size_t)index];
    const int preferred = defaultMidiNoteForSlot(index);
    for (int offset = 0; offset < 128; ++offset)
    {
        const int candidate = (preferred + offset) % 128;
        bool occupied = false;
        for (int other = 0; other < numSlots; ++other)
        {
            if (other == index) continue;
            const auto otherSample = std::atomic_load(&slots[(size_t)other].sample);
            if (otherSample == nullptr) continue;
            if (candidate >= slots[(size_t)other].lowKey.load()
                && candidate <= slots[(size_t)other].highKey.load())
            {
                occupied = true;
                break;
            }
        }
        if (!occupied)
        {
            target.midiNote.store(candidate);
            target.lowKey.store(candidate);
            target.highKey.store(candidate);
            return;
        }
    }
    // All 128 notes are already covered by loaded zones. Preserve the slot's
    // original default mapping rather than silently altering another sample.
    target.midiNote.store(preferred);
    target.lowKey.store(preferred);
    target.highKey.store(preferred);
}

bool MultiSamplomaticAudioProcessor::requestAudition(int index)
{
    if (index < 0 || index >= numSlots) return false;
    auto sample = std::atomic_load(&slots[(size_t)index].sample);
    if (sample == nullptr || sample->audio.getNumSamples() == 0) return false;
    heldAuditionSlot.store(index);
    pendingAuditionSlot.store(index);
    return true;
}

void MultiSamplomaticAudioProcessor::clearSample(int index)
{
    if (index < 0 || index >= numSlots)
        return;

    auto& slot = slots[(size_t)index];
    setSlotSample(index, {});

    // Clearing removes the audio and resets sample-specific sound controls.
    // Instrument mapping, output, polyphony and bend range stay with the lane.
    slot.reverse.store(false);
    slot.keepLength.store(true);
    slot.oneShot.store(false);
    slot.muted.store(false); slot.soloed.store(false);
    slot.chokeGroup.store(0);
    slot.rrGroup.store(0);
    slot.loop.store(false);
    slot.sustainLoop.store(false); slot.loopStart.store(0.0f); slot.loopEnd.store(1.0f);
    slot.loopCrossfadeMs.store(0.0f);
    slot.gain.store(1.0f);
    slot.pan.store(0.0f);
    slot.pitch.store(0.0f);
    // Keep ROOT/LOW/HIGH, output, per-slot polyphony and bend range so a
    // cleared lane can be refilled without losing its instrument placement.
    slot.start.store(0.0f);
    slot.end.store(1.0f);
    slot.volumeVelocitySensitivity.store(1.0f);
    slot.invertVolumeVelocity.store(false);
    slot.velocityCurve.store(0); slot.startVelocity.store(0.0f);
    slot.attack.store(0.005f);
    slot.decay.store(0.080f);
    slot.sustain.store(0.85f);
    slot.release.store(0.120f);
    slot.filterEnabled.store(false);
    slot.filterCutoff.store(12000.0f);
    slot.filterResonance.store(0.707f);
    slot.filterType.store(0);
    slot.filterEnvAmount.store(0.0f); slot.filterEnvVelocity.store(0.0f);
    slot.filterAttack.store(0.005f); slot.filterDecay.store(0.2f); slot.filterSustain.store(0.0f); slot.filterRelease.store(0.2f);
}

bool MultiSamplomaticAudioProcessor::isSampleMissing(int i) const
{
    auto s = std::atomic_load(&getSlot(i).sample);
    return s != nullptr && s->audio.getNumSamples() == 0;
}

juce::String MultiSamplomaticAudioProcessor::getSamplePath(int i) const
{
    auto s = std::atomic_load(&getSlot(i).sample);
    return s == nullptr ? juce::String{} : s->path;
}

void MultiSamplomaticAudioProcessor::chokeVoices(unsigned int groups)
{
    if (groups == 0) return;
    for (auto& v : voices)
        if (v.active && v.slot >= 0 && v.terminationRemaining == 0)
        {
            const int group = slots[(size_t)v.slot].chokeGroup.load();
            if (group > 0 && group <= 16 && (groups & (1u << group)) != 0)
                v.terminationRemaining = v.terminationTotal =
                    juce::jmax(2, (int)std::ceil(0.003 * currentSampleRate));
        }
}

void MultiSamplomaticAudioProcessor::resetRRHistory()
{
    const juce::ScopedLock lock(getCallbackLock());
    for (auto& cursor : rrNextSlot) cursor.store(0);
    rrLastSlot.fill(-1); rrActiveMode.fill(-1);
    for (auto& played : rrPlayed) played.reset();
}

std::array<bool, MultiSamplomaticAudioProcessor::numSlots> MultiSamplomaticAudioProcessor::audibleSlots() const
{
    std::array<bool, numSlots> audible {}, solo {};
    bool anySolo = false;
    for (int i = 0; i < numSlots; ++i)
    {
        solo[i] = slots[i].soloed.load() && slots[i].sample != nullptr;
        anySolo = anySolo || solo[i];
    }
    for (int i = 0; i < numSlots; ++i)
        audible[i] = !slots[i].muted.load() && (!anySolo || solo[i]);
    return audible;
}

void MultiSamplomaticAudioProcessor::triggerMappedNote(int note, int velocity, int channel, bool keyboardVoice)
{
    const auto audible = audibleSlots();
    std::array<bool, numSlots> eligible {};
    std::array<int, numSlots> rrGroups {};
    unsigned int groups = 0;
    for (int i = 0; i < numSlots; ++i)
    {
        const auto& s = slots[(size_t)i];
        if (!audible[i] || note < s.lowKey.load() || note > s.highKey.load()
            || velocity < s.lowVelocity.load() || velocity > s.highVelocity.load()) continue;
        const auto* sample = s.sample.get();
        if (sample == nullptr || sample->audio.getNumSamples() == 0) continue;
        eligible[(size_t)i] = true;
        rrGroups[(size_t)i] = juce::jlimit(0, 16, s.rrGroup.load());
    }
    // Choose eligible voices before collecting choke groups.
    for (int group = 1; group <= 16; ++group)
    {
        const int mode = rrMode[group].load();
        if (rrActiveMode[group] != mode)
        {
            rrActiveMode[group] = mode;
            rrNextSlot[group].store(0);
            rrLastSlot[group] = -1;
            rrPlayed[group].reset();
        }
        std::array<int, numSlots> candidates {};
        int count = 0;
        for (int i = 0; i < numSlots; ++i)
            if (eligible[i] && rrGroups[i] == group) candidates[count++] = i;
        if (count == 0) continue;
        int chosen = candidates[0];
        if (mode == 0)
        {
            const int cursor = rrNextSlot[group].load();
            for (int j = 0; j < count; ++j)
                if (candidates[j] >= cursor) { chosen = candidates[j]; break; }
        }
        else
        {
            if (mode == 3)
            {
                int remaining = 0;
                for (int j = 0; j < count; ++j)
                    if (!rrPlayed[group].test(candidates[j])) ++remaining;
                if (remaining == 0)
                    for (int j = 0; j < count; ++j) rrPlayed[group].reset(candidates[j]);
                int write = 0;
                for (int j = 0; j < count; ++j)
                    if (!rrPlayed[group].test(candidates[j])) candidates[write++] = candidates[j];
                count = write;
            }
            if ((mode == 2 || mode == 3) && count > 1)
            {
                int write = 0;
                for (int j = 0; j < count; ++j)
                    if (candidates[j] != rrLastSlot[group]) candidates[write++] = candidates[j];
                count = write;
            }
            chosen = candidates[std::uniform_int_distribution<int>(0, count - 1)(rrRandom)];
            if (mode == 3) rrPlayed[group].set(chosen);
        }
        rrLastSlot[group] = chosen;
        rrNextSlot[group].store((chosen + 1) % numSlots);
        for (int i = 0; i < numSlots; ++i)
            if (rrGroups[i] == group && i != chosen) eligible[i] = false;
    }
    for (int i = 0; i < numSlots; ++i)
        if (eligible[(size_t)i])
        {
            const int group = slots[(size_t)i].chokeGroup.load();
            if (group > 0 && group <= 16) groups |= 1u << group;
        }
    // Choke old voices before starting any layers of this note event.
    chokeVoices(groups);
    for (int i = 0; i < numSlots; ++i)
        if (eligible[(size_t)i])
        {
            startVoice(i, velocity / 127.0f, channel, note, keyboardVoice);
            slotTriggerCount[(size_t)i].fetch_add(1, std::memory_order_relaxed);
            if (!keyboardVoice)
            {
                lastMidiTriggeredSlot.store(i);
            }
        }
}

static float shapedVelocity(float velocity, int curve)
{
    return curve == 1 ? std::sqrt(velocity) : curve == 2 ? velocity * velocity : velocity;
}

// Softer notes can begin later in the sample, which takes away more of its attack. The velocity is measured
// within the range of the slot, so that every velocity layer has the whole effect.
int MultiSamplomaticAudioProcessor::framesToSkip(const Slot& slot, const SampleData& sample, float velocity)
{
    const float amount = slot.startVelocity.load();
    if (amount <= 0.0f) return 0;
    const float low = (float)slot.lowVelocity.load() / 127.0f, high = (float)slot.highVelocity.load() / 127.0f;
    const float position = high > low ? (velocity - low) / (high - low) : velocity;
    const float response = shapedVelocity(juce::jlimit(0.0f, 1.0f, position), slot.velocityCurve.load());
    const auto region = playbackRegion({}, slot, sample);
    // At least 5 ms are left to play, and a loop is never entered beyond its end.
    int most = region.last - region.first - juce::jmax(2, (int)(0.005 * sample.sourceRate));
    if (region.looping) most = juce::jmin(most, region.reverse ? region.last - 1 - region.loopFirst : region.loopLast - 1 - region.first);
    const float part = amount * (slot.invertVolumeVelocity.load() ? response : 1.0f - response);
    return juce::jlimit(0, juce::jmax(0, most), (int)(part * (float)(region.last - region.first)));
}

void MultiSamplomaticAudioProcessor::startVoice(int slotIndex, float velocity, int midiChannel, int triggeredNote, bool keyboardVoice, bool auditionVoice)
{
    const auto* sample = slots[(size_t)slotIndex].sample.get();
    if (sample == nullptr || sample->audio.getNumSamples() == 0) return;

    const auto& slot = slots[(size_t)slotIndex];
    const int voiceLimit = juce::jlimit(1, maxNotes, slot.polyphony.load());
    int active = 0, activeForSlot = 0; // without fading voices
    Voice* oldestForSlot = nullptr;
    Voice* oldestOverall = nullptr;
    Voice* freeVoice = nullptr;
    Voice* oldestFading = nullptr;
    for (auto& v : voices)
    {
        if (v.active)
        {
            if (v.terminationRemaining > 0)
            {
                if (oldestFading == nullptr || v.age < oldestFading->age) oldestFading = &v;
                continue;
            }
            ++active;
            if (oldestOverall == nullptr || v.age < oldestOverall->age)
                oldestOverall = &v;
            if (v.slot == slotIndex)
            {
                ++activeForSlot;
                if (oldestForSlot == nullptr || v.age < oldestForSlot->age)
                    oldestForSlot = &v;
            }
        }
        else if (freeVoice == nullptr)
            freeVoice = &v;
    }

    // The displaced note fades out in its own voice while the new one starts in another.
    Voice* chosen = freeVoice != nullptr ? freeVoice : oldestFading;
    if (chosen == nullptr) return;
    if (auto* displaced = activeForSlot >= voiceLimit ? oldestForSlot : active >= maxNotes ? oldestOverall : nullptr)
        displaced->terminationRemaining = displaced->terminationTotal = juce::jmax(2, (int)std::ceil(0.003 * currentSampleRate));

    const auto reverse = slot.reverse.load();
    const auto start = juce::jlimit(0.0f, 0.9999f, slot.start.load());
    const auto end = juce::jlimit(start + 0.0001f, 1.0f, slot.end.load());
    const auto first = (double) sample->audio.getNumSamples() * start;
    const auto last = (double) sample->audio.getNumSamples() * end;
    *chosen = {};
    chosen->active = true;
    chosen->smoothedGain = slot.gain.load();
    chosen->smoothedPan = slot.pan.load();
    chosen->slot = slotIndex;
    chosen->position = std::floor(reverse ? last - 1.0 : first); // on a frame, so that nothing is interpolated without a transposition
    if (slot.loop.load() && !slot.oneShot.load())
    {
        const int total = sample->audio.getNumSamples();
        const int lo = juce::jlimit(0, total - 1, (int)(total * start));
        const int hi = juce::jlimit(lo + 1, total, (int)(total * end));
        chosen->position = reverse ? hi - 1.0 : (double)lo;
    }
    // A preview always begins at START.
    if (const int skip = auditionVoice ? 0 : framesToSkip(slot, *sample, velocity); skip > 0)
    {
        chosen->position += reverse ? -skip : skip;
        chosen->shortestAttack = 0.003f; // no click where the sample is cut
    }
    const int rootKey = juce::jlimit(0, 127, slot.midiNote.load());
    const int noteOffset = triggeredNote >= 0 ? triggeredNote - rootKey : 0;
    chosen->baseIncrement = (sample->sourceRate / currentSampleRate) * std::pow(2.0, ((double)slot.pitch.load() + noteOffset) / 12.0);
    chosen->keepsLength = pitchShifters != nullptr && slot.keepLength.load();
    chosen->directPosition = chosen->position;
    chosen->sourceStep = sample->sourceRate / currentSampleRate;
    chosen->midiChannel = juce::jlimit(1, 16, midiChannel);
    chosen->triggeredNote = triggeredNote;
    chosen->keyboardVoice = keyboardVoice;
    chosen->auditionVoice = auditionVoice;
    const int wheelValue = pitchWheelValues[(size_t)(chosen->midiChannel - 1)].load();
    const double slotBendRange = (double)juce::jlimit(0.0f, 24.0f, slot.bendRange.load());
    const double initialBend = ((double)wheelValue - 8192.0) / 8192.0 * slotBendRange;
    applyVoiceBend(*chosen, std::pow(2.0, initialBend / 12.0));
    chosen->filterTick = 0;
    chosen->cachedCutoff = -1.0f; chosen->cachedResonance = -1.0f;
    chosen->z1L = chosen->z2L = chosen->z1R = chosen->z2R = 0.0f;
    chosen->age = ++ageCounter;
    chosen->velocity = juce::jlimit(0.0f, 1.0f, velocity);
    chosen->envelope = 0.0f;
    chosen->stage = 1;
}

void MultiSamplomaticAudioProcessor::releaseVoice(Voice& voice)
{
    // One-shot voices ignore the release, but must not start looping forever if
    // the slot is switched to a loop mode after the key was released.
    voice.keyReleased = true;
    const auto& slot = slots[(size_t)voice.slot];
    if (slot.oneShot.load()) return;
    const float seconds = juce::jmax(0.003f, slot.release.load());
    voice.releaseStep = voice.envelope / (seconds * (float)currentSampleRate);
    voice.stage = 4;
}

void MultiSamplomaticAudioProcessor::setSustainPedal(int midiChannel, bool down)
{
    const unsigned int channel = 1u << (midiChannel - 1);
    if (down) { sustainPedals |= channel; return; }
    sustainPedals &= ~channel;
    for (auto& v : voices)
        if (v.active && v.heldByPedal && v.midiChannel == midiChannel)
        {
            v.heldByPedal = false;
            if (v.stage != 4 && v.terminationRemaining == 0) releaseVoice(v);
        }
}

void MultiSamplomaticAudioProcessor::releaseVoicesForNote(int note, int midiChannel, bool keyboardVoice)
{
    // The keyboard in the mapping view does not follow the pedal.
    const bool pedalDown = !keyboardVoice && (sustainPedals & (1u << (midiChannel - 1))) != 0;
    for (auto& v : voices)
        if (v.active && v.slot >= 0 && !v.auditionVoice && v.triggeredNote == note && v.midiChannel == midiChannel && v.keyboardVoice == keyboardVoice && v.stage != 4 && v.terminationRemaining == 0)
        {
            if (pedalDown) v.heldByPedal = true;
            else releaseVoice(v);
        }
}

void MultiSamplomaticAudioProcessor::setIHostApplication(Steinberg::FUnknown* host)
{
    reaperPitchShift.connect(host);
    updatePitchShifters();
}

void MultiSamplomaticAudioProcessor::setPitchMode(int mode)
{
    pitchMode.store(juce::jmax(projectPitchMode, mode));
    updatePitchShifters();
    if (pitchMode.load() == projectPitchMode) startTimer(500);
    else stopTimer();
}

void MultiSamplomaticAudioProcessor::updatePitchShifters()
{
    const juce::ScopedLock updateLock(pitchShifterUpdateLock);
    int requested = pitchMode.load();
    if (requested == projectPitchMode) requested = reaperPitchShift.getProjectMode();
    const int mode = reaperPitchShift.isSupported(requested) ? requested : classicPitchMode;
    if (mode == preparedPitchMode && (mode == classicPitchMode || preparedPitchRate == currentSampleRate)) return;

    std::unique_ptr<PitchShifters> replacement;
    if (mode != classicPitchMode)
    {
        replacement = std::make_unique<PitchShifters>();
        for (size_t i = 0; i < replacement->size(); ++i)
        {
            auto& shifter = (*replacement)[i];
            shifter.engine = reaperPitchShift.createShifter(mode, currentSampleRate);
            if (shifter.engine == nullptr) { replacement.reset(); break; }
            // REAPER allocates an engine's buffers on first use: up to about 8 MB each. Doing that
            // while playing live can cause a dropout, so live playback only uses warm engines.
            if (i >= maxLiveShifters) continue;
            std::array<double, 64> output;
            for (int fed = 0; fed < maxPrimingFrames && shifter.engine->GetSamples(32, output.data()) <= 0; fed += 64)
            {
                auto* input = shifter.engine->GetBuffer(64);
                if (input == nullptr) break;
                std::fill_n(input, 128, 0.0);
                shifter.engine->BufferDone(64);
            }
            shifter.engine->Reset();
            shifter.warm = true;
        }
    }
    const int active = replacement != nullptr ? mode : classicPitchMode;
    {
        const juce::ScopedLock lock(getCallbackLock());
        for (auto& voice : voices) voice.active = false; // their playback speed is about to change meaning
        pitchShifters.swap(replacement);
    }
    activePitchMode.store(active);
    preparedPitchMode = mode;
    preparedPitchRate = currentSampleRate;
}

void MultiSamplomaticAudioProcessor::applyVoiceBend(Voice& voice, double bendRatio)
{
    const double pitched = voice.baseIncrement * bendRatio;
    voice.pitchRatio = pitched / voice.sourceStep;
    voice.increment = (voice.keepsLength ? voice.sourceStep : pitched)
        * (slots[(size_t)voice.slot].reverse.load() ? -1.0 : 1.0);
}

// Returns the place within the loop. It is negative in the part played before the loop, which is not repeated.
double MultiSamplomaticAudioProcessor::followLoop(const PlaybackRegion& region, double& position)
{
    const double length = region.loopLast - region.loopFirst;
    double phase = region.reverse ? region.loopLast - 1.0 - position : position - region.loopFirst;
    if (region.looping && phase >= length)
    {
        const double skip = region.crossfading ? region.fade : 0.0;
        phase = skip + std::fmod(phase - length, length - skip);
        position = region.reverse ? region.loopLast - 1.0 - phase : region.loopFirst + phase;
    }
    return phase;
}
// A released voice leaves its loop only outside the crossfade, where the sample continues without a jump.
bool MultiSamplomaticAudioProcessor::crossfadesNow(Voice& voice, const PlaybackRegion& region)
{
    if (!region.crossfading) return false;
    double& position = !voice.keepsLength ? voice.position
        : voice.shifterState == Voice::ShifterState::running ? (*pitchShifters)[(size_t)voice.shifter].readPosition : voice.directPosition;
    return followLoop(region, position) > region.loopLast - region.loopFirst - region.fade;
}


// The value of the sample between its frames. A place exactly on a frame returns that frame unchanged.
void MultiSamplomaticAudioProcessor::readBetweenFrames(const SampleData& sample, const PlaybackRegion& region, double position, bool inLoop, float& left, float& right)
{
    constexpr int taps = Interpolator::taps;
    const float* sourceL = sample.audio.getReadPointer(0);
    const float* sourceR = sample.audio.getNumChannels() > 1 ? sample.audio.getReadPointer(1) : sourceL;
    const int frame = (int)std::floor(position);
    const float fraction = (float)(position - frame);
    if (fraction == 0.0f)
    {
        left = sourceL[frame];
        right = sourceR[frame];
        return;
    }
    const int first = frame - (taps / 2 - 1), total = sample.audio.getNumSamples();
    // The neighbours of a frame at the edge of a loop are at its other edge. A crossfade already joins both.
    const bool wraps = inLoop && !region.crossfading;
    const int low = wraps ? region.loopFirst : 0, high = wraps ? region.loopLast : total;
    if (first >= low && first + taps <= high)
    {
        interpolator.read(sourceL + first, sourceR + first, fraction, left, right);
        return;
    }
    std::array<float, taps> aroundL {}, aroundR {}; // silence before and after the file
    const int length = high - low;
    for (int i = 0; i < taps; ++i)
    {
        int at = first + i;
        if (wraps) at = low + ((at - low) % length + length) % length;
        if (at < 0 || at >= total) continue;
        aroundL[(size_t)i] = sourceL[at];
        aroundR[(size_t)i] = sourceR[at];
    }
    interpolator.read(aroundL.data(), aroundR.data(), fraction, left, right);
}

void MultiSamplomaticAudioProcessor::readFrame(const SampleData& sample, const PlaybackRegion& region, double position, double phase, float& left, float& right)
{
    const bool inLoop = region.looping && phase >= 0.0;
    readBetweenFrames(sample, region, position, inLoop, left, right);
    if (!inLoop || !region.crossfading) return;
    const double incoming = phase - (region.loopLast - region.loopFirst - region.fade);
    if (incoming <= 0.0) return;
    float nextL, nextR;
    readBetweenFrames(sample, region, region.reverse ? region.loopLast - 1.0 - incoming : region.loopFirst + incoming, true, nextL, nextR);
    const float mix = (float)juce::jmin(1.0, incoming / region.fade);
    left = left * (1.0f - mix) + nextL * mix;
    right = right * (1.0f - mix) + nextR * mix;
}

// Reads what a voice plays next and advances it. Returns fewer frames than asked for when the sample ends.
int MultiSamplomaticAudioProcessor::readVoice(Voice& voice, const SampleData& sample, const PlaybackRegion& region, int count, VoiceFrames& frames)
{
    constexpr int before = Interpolator::taps / 2 - 1, after = Interpolator::taps / 2;
    const int total = sample.audio.getNumSamples();
    for (int i = 0; i < count;)
    {
        const double phase = followLoop(region, voice.position);
        const bool inLoop = region.looping && phase >= 0.0;
        // Forward voices stop at END; reverse voices stop below START. A loop has no end.
        const int frame = (int)voice.position;
        if ((!inLoop && (region.reverse ? frame < region.first : frame >= region.last)) || frame < 0 || frame >= total) return i;

        // Far from every edge, many frames are read at once.
        if (!voice.keepsLength)
        {
            int from = region.first, to = region.last;
            if (inLoop)
            {
                const bool fades = region.crossfading;
                from = region.loopFirst + (!fades ? before : region.reverse ? (int)region.fade : 0);
                to = region.loopLast - (!fades ? after : region.reverse ? 0 : (int)region.fade);
            }
            else if (region.looping)
                (region.reverse ? from : to) = region.reverse ? region.loopLast : region.loopFirst;
            from = juce::jmax(from, before);
            to = juce::jmin(to, total - after);
            const double room = region.reverse ? voice.position - from : to - voice.position;
            if (voice.position >= from && voice.position < to && room >= std::abs(voice.increment))
            {
                const int last = i + (int)juce::jmin((double)(count - i), room / std::abs(voice.increment));
                const float* sourceL = sample.audio.getReadPointer(0) - before;
                const float* sourceR = sample.audio.getReadPointer(sample.audio.getNumChannels() > 1 ? 1 : 0) - before;
                const double step = voice.increment;
                double position = voice.position;
                if (position == std::floor(position) && step == std::floor(step))
                    for (; i < last; ++i, position += step)
                    {
                        frames.left[(size_t)i] = sourceL[(int)position + before];
                        frames.right[(size_t)i] = sourceR[(int)position + before];
                        frames.position[(size_t)i] = position;
                    }
                else
                    for (; i < last; ++i, position += step)
                    {
                        const int at = (int)position;
                        interpolator.read(sourceL + at, sourceR + at, (float)(position - at), frames.left[(size_t)i], frames.right[(size_t)i]);
                        frames.position[(size_t)i] = position;
                    }
                voice.position = position;
                continue;
            }
        }

        frames.position[(size_t)i] = voice.position;
        if (voice.keepsLength) readPitchShiftedFrame(voice, sample, region, frames.left[(size_t)i], frames.right[(size_t)i]);
        else readFrame(sample, region, voice.position, phase, frames.left[(size_t)i], frames.right[(size_t)i]);
        voice.position += voice.increment;
        ++i;
    }
    return count;
}

// Reads one frame and advances position, for sources that run apart from their voice. Silent outside the region.
void MultiSamplomaticAudioProcessor::readSourceFrame(const SampleData& sample, const PlaybackRegion& region, double& position, double step, float& left, float& right)
{
    const double phase = followLoop(region, position);
    left = right = 0.0f;
    if (position > region.first - 1.0 && position < region.last) readFrame(sample, region, position, phase, left, right);
    position += region.reverse ? -step : step;
}

// Feeds up to maxFrames of source audio into the voice's pitch shifter until it has output.
// Returns the number of frames fed.
int MultiSamplomaticAudioProcessor::feedPitchShifter(Voice& voice, const SampleData& sample, const PlaybackRegion& region, int maxFrames)
{
    auto& shifter = (*pitchShifters)[(size_t)voice.shifter];
    if (shifter.ratio != voice.pitchRatio)
    {
        shifter.ratio = voice.pitchRatio;
        shifter.engine->set_shift(voice.pitchRatio);
    }
    for (int fed = 0;; fed += 64)
    {
        shifter.available = juce::jmax(0, shifter.engine->GetSamples((int)shifter.frames.size() / 2, shifter.frames.data()));
        if (shifter.available > 0 || fed >= maxFrames) return fed;
        auto* input = shifter.engine->GetBuffer(64);
        if (input == nullptr) return maxFrames;
        for (int i = 0; i < 64; ++i)
        {
            float l, r;
            readSourceFrame(sample, region, shifter.readPosition, voice.sourceStep, l, r);
            input[2 * i] = l;
            input[2 * i + 1] = r;
        }
        shifter.engine->BufferDone(64);
        shifterFramesFed += 64;
    }
}

// Gives the voice a free pitch shifter. Without one the voice keeps playing resampled.
bool MultiSamplomaticAudioProcessor::acquirePitchShifter(Voice& voice)
{
    std::bitset<64> used;
    for (const auto& v : voices)
        if (v.active && v.shifter >= 0) used.set((size_t)v.shifter);
    for (size_t i = 0; i < pitchShifters->size(); ++i)
    {
        auto& shifter = (*pitchShifters)[i];
        if (used.test(i) || !(shifter.warm || isNonRealtime())) continue;
        shifter.engine->Reset();
        shifter.engine->set_shift(voice.pitchRatio);
        shifter.ratio = voice.pitchRatio;
        shifter.readPosition = voice.position;
        shifter.available = 0;
        shifter.primed = shifter.produced = shifter.consumed = 0;
        // Engines compute much of their output at once, every few hundred frames. Notes that start together,
        // also in other instances, would all do so in the same block. Different reserves keep them apart.
        static std::atomic<unsigned> started { 0 };
        const double spread = started.fetch_add(1, std::memory_order_relaxed) * 0.6180339887;
        shifter.reserve = isNonRealtime() ? 0 : (int)((spread - std::floor(spread)) * maxReserve);
        voice.shifter = (int)i;
        voice.shifterLag = 0;
        return true;
    }
    return false;
}

// Continues a length-preserving voice resampled, as in Classic, and frees its pitch shifter.
void MultiSamplomaticAudioProcessor::continueResampled(Voice& voice)
{
    voice.position = voice.directPosition;
    voice.keepsLength = false;
    voice.shifter = -1;
    applyVoiceBend(voice, voice.pitchRatio * voice.sourceStep / voice.baseIncrement);
}

// A pitch shifter needs thousands of frames before its first output. Producing them within one
// block takes longer than a small live buffer lasts, so this work is spread over several blocks.
// Until its shifter has caught up, a voice plays resampled: at the right pitch and without latency.
void MultiSamplomaticAudioProcessor::primePitchShifters(int blockFrames)
{
    const int alreadyFed = std::exchange(shifterFramesFed, 0);
    if (pitchShifters == nullptr) return;
    // Voices that already use their shifter have done part of this block's work.
    int budget = isNonRealtime() ? std::numeric_limits<int>::max()
                                 : juce::jmax(256, 4 * blockFrames, 8 * blockFrames - alreadyFed);
    while (budget > 0)
    {
        Voice* next = nullptr; // oldest first, so that voices become ready one after another
        for (auto& v : voices)
            if (v.active && v.keepsLength && v.shifterState == Voice::ShifterState::priming && (next == nullptr || v.age < next->age)) next = &v;
        if (next == nullptr) return;
        auto& voice = *next;
        const auto& slot = slots[(size_t)voice.slot];
        const auto* sample = slot.sample.get();
        if (sample == nullptr || sample->audio.getNumSamples() == 0) { voice.active = false; continue; }
        const auto region = playbackRegion(voice, slot, *sample);
        if (voice.shifter < 0 && !acquirePitchShifter(voice)) { continueResampled(voice); continue; }
        auto& shifter = (*pitchShifters)[(size_t)voice.shifter];
        while (budget > 0 && voice.keepsLength && voice.shifterState == Voice::ShifterState::priming)
        {
            const int fed = feedPitchShifter(voice, *sample, region, 64);
            budget -= juce::jmax(8, fed);
            shifter.primed += fed;
            if (shifter.available > 0)
            {
                // Output that lies in the past is only kept for aligning the transition.
                shifter.keepOutput();
                if (shifter.produced >= voice.shifterLag + alignmentWindow) joinPitchShifter(voice, *sample, region);
            }
            else if (shifter.primed >= maxPrimingFrames)
                continueResampled(voice);
        }
    }
}

// The shifter has caught up. Start it up to 10 ms late, where its waveform best matches
// the resampled one, so that the crossfade between them does not cancel.
void MultiSamplomaticAudioProcessor::joinPitchShifter(Voice& voice, const SampleData& sample, const PlaybackRegion& region)
{
    auto& shifter = (*pitchShifters)[(size_t)voice.shifter];
    std::array<float, alignmentWindow / 2> direct;
    double position = voice.directPosition;
    for (auto& value : direct)
    {
        float l, r, unused;
        readSourceFrame(sample, region, position, voice.sourceStep * voice.pitchRatio, l, r);
        value = l + r;
        readSourceFrame(sample, region, position, voice.sourceStep * voice.pitchRatio, unused, unused);
    }
    const int longest = juce::jmin(maxAlignment, voice.shifterLag);
    float best = 0.0f;
    int lag = 0;
    for (int candidate = 0; candidate <= longest; candidate += 2)
    {
        float product = 0.0f, energy = 1.0e-9f;
        const int first = voice.shifterLag - candidate;
        for (int i = 0; i < (int)direct.size(); ++i)
        {
            const float value = shifter.history(first + 2 * i, 0) + shifter.history(first + 2 * i, 1);
            product += value * direct[(size_t)i];
            energy += value * value;
        }
        const float match = product > 0.0f ? product * product / energy : 0.0f;
        if (match > best) { best = match; lag = candidate; }
    }
    shifter.consumed = voice.shifterLag - lag;
    voice.shifterState = Voice::ShifterState::running;
}

void MultiSamplomaticAudioProcessor::readPitchShiftedFrame(Voice& voice, const SampleData& sample, const PlaybackRegion& region, float& left, float& right)
{
    using State = Voice::ShifterState;
    // Unshifted notes bypass the shifter: they stay free of its artefacts and CPU cost.
    if (voice.shifterState == State::idle && std::abs(voice.pitchRatio - 1.0) >= 1.0e-6)
    {
        voice.shifterState = State::priming;
        // Offline there is no deadline: use the shifter from the first frame.
        if (isNonRealtime() && acquirePitchShifter(voice))
        {
            voice.shifterState = State::running;
            if (!voice.playedDirect) voice.shiftMix = 1.0f;
        }
    }

    left = right = 0.0f;
    if (voice.shiftMix < 1.0f)
    {
        readSourceFrame(sample, region, voice.directPosition, voice.sourceStep * voice.pitchRatio, left, right);
        voice.playedDirect = true;
    }
    if (voice.shifterState == State::priming) ++voice.shifterLag;
    if (voice.shifterState != State::running) return;

    auto& shifter = (*pitchShifters)[(size_t)voice.shifter];
    float shiftedLeft = 0.0f, shiftedRight = 0.0f;
    if (shifter.produced - shifter.consumed <= shifter.reserve)
    {
        feedPitchShifter(voice, sample, region, isNonRealtime() ? maxPrimingFrames : maxLiveFeed);
        if (shifter.available == 0) shifter.reserve = 0; // no answer: use up what is left before asking again
        shifter.keepOutput();
    }
    if (shifter.consumed < shifter.produced)
    {
        shiftedLeft = shifter.history(shifter.consumed, 0);
        shiftedRight = shifter.history(shifter.consumed, 1);
        ++shifter.consumed;
    }
    else
    {
        // The engine does not answer. Do not ask again for every following frame.
        voice.directPosition = voice.position;
        continueResampled(voice);
        return;
    }
    if (voice.shiftMix < 1.0f)
    {
        voice.shiftMix = juce::jmin(1.0f, voice.shiftMix + 1.0f / (0.005f * (float)currentSampleRate));
        left += voice.shiftMix * (shiftedLeft - left);
        right += voice.shiftMix * (shiftedRight - right);
    }
    else
    {
        left = shiftedLeft;
        right = shiftedRight;
    }
}

void MultiSamplomaticAudioProcessor::forgetHeldNotes()
{
    for (auto& key : heldMidiKeys) key.store(0);
    keyboardRequest.store(0); lastKeyboardRequest = 0; heldKeyboardNote.store(-1);
    // A host that stops playback may never send the pedal's release.
    sustainPedals = 0;
    pendingAuditionSlot.store(-1); heldAuditionSlot.store(-1);
}

void MultiSamplomaticAudioProcessor::setPitchWheel(int midiChannel, int value)
{
    pitchWheelValues[(size_t)(midiChannel - 1)].store(value);
    pitchWheel.store(value, std::memory_order_relaxed);
    for (auto& v : voices)
        if (v.active && v.midiChannel == midiChannel && v.slot >= 0)
        {
            const double slotBendRange = (double)juce::jlimit(0.0f, 24.0f, slots[(size_t)v.slot].bendRange.load());
            const double bend = ((double)value - 8192.0) / 8192.0 * slotBendRange;
            applyVoiceBend(v, std::pow(2.0, bend / 12.0));
        }
}

void MultiSamplomaticAudioProcessor::handleMidiEvent(const juce::MidiMessageMetadata& event, bool& cancelAudition)
{
    if (event.numBytes < 1 || event.numBytes > 3) return; // copying a SysEx message would allocate
    const auto message = event.getMessage();
    if (message.isNoteOn())
    {
        const int note = message.getNoteNumber();
        const int midiVelocity = message.getVelocity();
        const int channel = message.getChannel();
        heldMidiKeys[(size_t)note].fetch_or(1u << (channel - 1));
        triggerMappedNote(note, midiVelocity, channel, false);
    }
    else if (message.isPitchWheel())
        setPitchWheel(message.getChannel(), message.getPitchWheelValue());
    else if (message.isNoteOff())
    {
        heldMidiKeys[(size_t)message.getNoteNumber()].fetch_and(~(1u << (message.getChannel() - 1)));
        releaseVoicesForNote(message.getNoteNumber(), message.getChannel());
    }
    else if (message.isAllNotesOff() || message.isAllSoundOff())
    {
        forgetHeldNotes();
        cancelAudition = true;
        for (auto& v : voices) if (v.active) { v.stage = 4; v.releaseStep = v.envelope / (0.01f * (float)currentSampleRate); }
    }
    else if (message.isResetAllControllers())
    {
        setSustainPedal(message.getChannel(), false);
        setPitchWheel(message.getChannel(), 8192);
    }
    else if (message.isController() && message.getControllerNumber() < 120)
    {
        const int cc = message.getControllerNumber();
        const float t = message.getControllerValue() / 127.0f;
        if (cc != 7 && cc != 10) { lastFilterCC.store(cc); filterCCSerial.fetch_add(1); }
        ccValues[(size_t)cc].store(message.getControllerValue());
        bool changed = false, controlsFilter = false;
        if (cc == 7 && masterVolume.exchange(t) != t) changed = true;
        if (cc == 10) {
            const int v = message.getControllerValue();
            const float pan = (v - 64) / (v < 64 ? 64.0f : 63.0f);
            if (masterPan.exchange(pan) != pan) changed = true;
        }
        auto apply = [&](auto& target, const auto& assignment, const auto& range, bool resonance) {
            if (assignment.load() != cc) return;
            controlsFilter = true;
            const int packed = range.load();
            const float lo = (packed % 101) / 100.0f, hi = (packed / 101) / 100.0f;
            const float x = lo + (hi-lo)*t;
            const float value = resonance ? 0.1f + 9.9f*x : 20.0f*std::pow(1000.0f,x);
            if (target.exchange(value) != value) changed = true;
        };
        apply(globalFilterCutoff, globalCutoffCC, globalCutoffRange, false);
        apply(globalFilterResonance, globalResonanceCC, globalResonanceRange, true);
        for (auto& slot : slots) {
            apply(slot.filterCutoff, slot.cutoffCC, slot.cutoffRange, false);
            apply(slot.filterResonance, slot.resonanceCC, slot.resonanceRange, true);
        }
        if (changed) filterChangeSerial.fetch_add(1);
        // A pedal assigned to a filter keeps that function. Its release always counts,
        // so that assigning it while it is down cannot leave notes hanging.
        if (cc == 64)
        {
            const bool down = message.getControllerValue() >= 64;
            if (!down || !controlsFilter) setSustainPedal(message.getChannel(), down);
        }
    }
}

MultiSamplomaticAudioProcessor::PlaybackRegion MultiSamplomaticAudioProcessor::playbackRegion(const Voice& voice, const Slot& slot, const SampleData& sample)
{
    // Respect the slot's trim range in both playback directions.
    // Forward playback must stop at END; reverse playback must stop at START.
    PlaybackRegion region;
    const int total = sample.audio.getNumSamples();
    const float trimStart = juce::jlimit(0.0f, 0.9999f, slot.start.load());
    const float trimEnd = juce::jlimit(trimStart + 0.0001f, 1.0f, slot.end.load());
    region.first = juce::jlimit(0, total - 1, (int)(total * trimStart));
    region.last = juce::jlimit(region.first + 1, total, (int)(total * trimEnd));
    region.looping = slot.loop.load() && !slot.oneShot.load() && !(slot.sustainLoop.load() && voice.leftLoop);
    region.reverse = slot.reverse.load();
    region.loopFirst = juce::jlimit(region.first, region.last - 1, (int)(total * slot.loopStart.load()));
    region.loopLast = juce::jlimit(region.loopFirst + 1, region.last, (int)(total * slot.loopEnd.load()));
    const double length = region.loopLast - region.loopFirst;
    region.fade = region.looping ? std::floor(std::min(length * 0.5, sample.sourceRate * 0.001 * slot.loopCrossfadeMs.load())) : 0.0;
    region.crossfading = region.fade >= 1.0 && length >= 4.0;
    return region;
}

// In straight lines, like the envelope of the level. The cutoff follows it in octaves.
void MultiSamplomaticAudioProcessor::advanceFilterEnvelope(Voice& voice, const Slot& slot, int frames) const
{
    const auto stepOver = [&](const std::atomic<float>& seconds) { return (float)frames / (juce::jmax(0.001f, seconds.load()) * (float)currentSampleRate); };
    float& level = voice.filterEnvelope;
    if (voice.stage == 4)
    {
        if (voice.filterReleaseStep < 0.0f) voice.filterReleaseStep = level * stepOver(slot.filterRelease);
        level = juce::jmax(0.0f, level - voice.filterReleaseStep);
    }
    else if (!voice.filterAttackDone)
    {
        level = juce::jmin(1.0f, level + stepOver(slot.filterAttack));
        voice.filterAttackDone = level >= 1.0f;
    }
    else // also follows a sustain level that is changed while the note is held
    {
        const float sustain = slot.filterSustain.load(), step = juce::jmax(0.01f, 1.0f - sustain) * stepOver(slot.filterDecay);
        level = level > sustain ? juce::jmax(sustain, level - step) : juce::jmin(sustain, level + step);
    }
}

void MultiSamplomaticAudioProcessor::updateVoiceFilter(Voice& voice, int filterType, float targetCutoff, float targetQ, float envelopeOctaves)
{
    float cutoff = voice.cachedCutoff, resonance = voice.cachedResonance;
    if (cutoff < 0.0f || voice.cachedFilterType != filterType) { cutoff = targetCutoff; resonance = targetQ; }
    else if (++voice.filterTick >= 16) {
        voice.filterTick = 0;
        if (envelopeOctaves != 0.0f) advanceFilterEnvelope(voice, slots[(size_t)voice.slot], 16);
        const float a = 1.0f - std::exp(-16.0f / (0.015f * (float)currentSampleRate));
        cutoff += a * (targetCutoff - cutoff); resonance += a * (targetQ - resonance);
        if (std::abs(cutoff - targetCutoff) < 0.1f) cutoff = targetCutoff;
        if (std::abs(resonance - targetQ) < 0.0001f) resonance = targetQ;
    }
    else return;
    const float applied = envelopeOctaves == 0.0f ? cutoff
        : juce::jlimit(20.0f, (float)(currentSampleRate * 0.45), cutoff * std::exp2(envelopeOctaves * voice.filterEnvelope));
    voice.cachedCutoff = cutoff;
    if (voice.appliedCutoff != applied || voice.cachedResonance != resonance || voice.cachedFilterType != filterType)
    {
        const double w = juce::MathConstants<double>::twoPi * applied / currentSampleRate;
        const double cs = std::cos(w), sn = std::sin(w);
        const double alpha = sn / (2.0 * resonance);
        const double a0 = 1.0 + alpha;
        if (filterType == 1) // RBJ high-pass
        {
            voice.b0 = (float)((1.0 + cs) * 0.5 / a0);
            voice.b1 = (float)(-(1.0 + cs) / a0);
            voice.b2 = voice.b0;
        }
        else if (filterType == 2) // RBJ band-pass, constant 0 dB peak gain
        {
            voice.b0 = (float)(alpha / a0);
            voice.b1 = 0.0f;
            voice.b2 = -voice.b0;
        }
        else if (filterType == 3) // RBJ notch
        {
            voice.b0 = (float)(1.0 / a0);
            voice.b1 = (float)(-2.0 * cs / a0);
            voice.b2 = voice.b0;
        }
        else // RBJ low-pass
        {
            voice.b0 = (float)((1.0 - cs) * 0.5 / a0);
            voice.b1 = (float)((1.0 - cs) / a0);
            voice.b2 = voice.b0;
        }
        voice.a1 = (float)(-2.0 * cs / a0);
        voice.a2 = (float)((1.0 - alpha) / a0);
        voice.appliedCutoff = applied; voice.cachedResonance = resonance; voice.cachedFilterType = filterType;
    }
}

void MultiSamplomaticAudioProcessor::renderChunk(juce::AudioBuffer<float>& buffer, int firstFrame, int numFrames)
{
    jassert(numFrames > 0 && numFrames <= maxChunk);
    const float sampleRate = (float)currentSampleRate;
    const float smoothing = 1.0f - std::exp(-1.0f / (0.015f * sampleRate));
    std::array<float, maxChunk> masterL, masterR;
    const float master = masterVolume.load(), targetPan = masterPan.load();
    if (!std::isfinite(smoothedMasterGain)) smoothedMasterGain = 0.0f;
    if (!std::isfinite(smoothedMasterPan)) smoothedMasterPan = 0.0f;
    for (int i = 0; i < numFrames; ++i)
    {
        smoothedMasterGain += smoothing * (master * master - smoothedMasterGain);
        smoothedMasterPan += smoothing * (targetPan - smoothedMasterPan);
        masterL[(size_t)i] = smoothedMasterGain * (1.0f - juce::jmax(0.0f, smoothedMasterPan));
        masterR[(size_t)i] = smoothedMasterGain * (1.0f + juce::jmin(0.0f, smoothedMasterPan));
    }

    const bool useGlobalFilter = globalFilterMode.load();
    for (auto& voice : voices)
    {
        if (!voice.active || voice.slot < 0) continue;
        const auto& slot = slots[(size_t)voice.slot];
        // Samples are only replaced under the callback lock, which the host wrapper holds here.
        const auto* sample = slot.sample.get();
        if (sample == nullptr || sample->audio.getNumSamples() == 0) { voice.active = false; continue; }
        if (voice.keyReleased && voice.stage != 4 && slot.loop.load()) releaseVoice(voice);

        auto region = playbackRegion(voice, slot, *sample);
        if (region.looping && voice.stage == 4 && slot.sustainLoop.load() && !crossfadesNow(voice, region))
        {
            voice.leftLoop = true;
            region = playbackRegion(voice, slot, *sample);
        }
        if (voice.keepsLength && voice.shifterState != Voice::ShifterState::running && !region.looping
            && !isNonRealtime() && std::abs(voice.pitchRatio - 1.0) >= 1.0e-6)
        {
            // A short sample may end before its shifter is ready. Let it end like a Classic note.
            const double frames = numFrames + 0.003 * currentSampleRate;
            const auto endsSoon = [&](double position, double speed)
            { return (region.reverse ? position - region.first : region.last - position) < speed * frames; };
            if (endsSoon(voice.position, voice.sourceStep)
                || endsSoon(voice.directPosition, voice.sourceStep * voice.pitchRatio))
                continueResampled(voice);
        }
        auto output = getBusBuffer(buffer, false, juce::jlimit(0, numOutputs - 1, slot.output.load()));
        if (output.getNumChannels() < 2) continue;
        float* outL = output.getWritePointer(0) + firstFrame;
        float* outR = output.getWritePointer(1) + firstFrame;

        const float attackStep = 1.0f / (juce::jmax(voice.shortestAttack, slot.attack.load()) * sampleRate);
        const float sustain = slot.sustain.load();
        const float decayStep = (1.0f - sustain) / (juce::jmax(0.001f, slot.decay.load()) * sampleRate);
        const float targetGain = slot.gain.load(), targetVoicePan = slot.pan.load();
        const float sensitivity = slot.volumeVelocitySensitivity.load();
        const float shaped = shapedVelocity(voice.velocity, slot.velocityCurve.load());
        const float response = slot.invertVolumeVelocity.load()
            ? juce::jlimit(0.0f, 1.0f, 128.0f / 127.0f - shaped) : shaped;
        const float velocityGain = sensitivity == 1.0f ? response : 1.0f - sensitivity * (1.0f - response);
        const bool filterOn = useGlobalFilter ? globalFilterEnabled.load() : slot.filterEnabled.load();
        const int filterType = useGlobalFilter ? globalFilterType.load() : slot.filterType.load();
        const float targetCutoff = juce::jlimit(20.0f, (float)(currentSampleRate * 0.45), useGlobalFilter ? globalFilterCutoff.load() : slot.filterCutoff.load());
        const float targetQ = juce::jlimit(0.1f, 10.0f, useGlobalFilter ? globalFilterResonance.load() : slot.filterResonance.load());
        const float envelopeOctaves = slot.filterEnvAmount.load() * (1.0f - slot.filterEnvVelocity.load() * (1.0f - shaped));
        const double step = std::abs(voice.increment);
        const double fadeFrames = region.looping || step <= 0.0 ? 0.0
            : std::min(std::ceil(0.003 * currentSampleRate), std::floor((region.last - region.first) / step * 0.5));

        // Most of the time the end is too far away for this fade.
        const double left = region.reverse ? voice.position - region.first : region.last - voice.position;
        const bool endsSoon = fadeFrames >= 2.0 && (voice.keepsLength || left < (fadeFrames + numFrames + 1.0) * step);
        VoiceFrames frames;
        const int available = readVoice(voice, *sample, region, numFrames, frames);

        const auto channelGains = [](float gain, float voicePan)
        {
            const float pan = juce::jlimit(-1.0f, 1.0f, voicePan);
            return std::pair { gain * (pan > 0.0f ? 1.0f - pan : 1.0f), gain * (pan < 0.0f ? 1.0f + pan : 1.0f) };
        };
        // Most of the time a note is held at its sustain level and nothing else moves either.
        const bool steady = voice.stage == 3 && !filterOn && !endsSoon && voice.terminationRemaining == 0
            && voice.smoothedGain + smoothing * (targetGain - voice.smoothedGain) == voice.smoothedGain
            && voice.smoothedPan + smoothing * (targetVoicePan - voice.smoothedPan) == voice.smoothedPan;
        if (steady)
        {
            const auto [leftGain, rightGain] = channelGains(voice.smoothedGain * velocityGain * voice.envelope, voice.smoothedPan);
            for (int i = 0; i < available; ++i)
            {
                outL[i] += frames.left[(size_t)i] * leftGain * masterL[(size_t)i];
                outR[i] += frames.right[(size_t)i] * rightGain * masterR[(size_t)i];
            }
        }
        else for (int i = 0; i < available && voice.active; ++i)
        {
            switch (voice.stage)
            {
                case 1:
                    voice.envelope += attackStep;
                    if (voice.envelope >= 1.0f) { voice.envelope = 1.0f; voice.stage = 2; }
                    break;
                case 2:
                    voice.envelope -= decayStep;
                    if (voice.envelope <= sustain) { voice.envelope = sustain; voice.stage = 3; }
                    break;
                case 4:
                    voice.envelope -= voice.releaseStep;
                    if (voice.envelope <= 0.0f) voice.active = false;
                    break;
                default: break;
            }
            if (!voice.active) break;

            voice.smoothedGain += smoothing * (targetGain - voice.smoothedGain);
            voice.smoothedPan += smoothing * (targetVoicePan - voice.smoothedPan);
            const auto [leftGain, rightGain] = channelGains(voice.smoothedGain * velocityGain * voice.envelope, voice.smoothedPan);
            float l = frames.left[(size_t)i], r = frames.right[(size_t)i];
            if (filterOn)
            {
                updateVoiceFilter(voice, filterType, targetCutoff, targetQ, envelopeOctaves);
                const float filteredL = voice.b0 * l + voice.z1L;
                voice.z1L = voice.b1 * l - voice.a1 * filteredL + voice.z2L;
                voice.z2L = voice.b2 * l - voice.a2 * filteredL;
                const float filteredR = voice.b0 * r + voice.z1R;
                voice.z1R = voice.b1 * r - voice.a1 * filteredR + voice.z2R;
                voice.z2R = voice.b2 * r - voice.a2 * filteredR;
                l = filteredL; r = filteredR;
            }
            // Apply safety fades after the filter, so its residual state is faded too.
            float safetyGain = 1.0f;
            if (endsSoon)
            {
                // Match the existing integer read boundary (truncation toward zero).
                const double remaining = region.reverse
                    ? std::floor((frames.position[(size_t)i] - region.first) / step) + 1.0
                    : std::ceil((region.last - frames.position[(size_t)i]) / step);
                safetyGain = (float)juce::jlimit(0.0, 1.0, (remaining - 1.0) / (fadeFrames - 1.0));
            }
            if (voice.terminationRemaining > 0)
            {
                safetyGain *= (float)(voice.terminationRemaining - 1) / (float)(voice.terminationTotal - 1);
                if (--voice.terminationRemaining == 0) voice.active = false;
            }
            outL[i] += l * leftGain * masterL[(size_t)i] * safetyGain;
            outR[i] += r * rightGain * masterR[(size_t)i] * safetyGain;
        }
        if (available < numFrames) voice.active = false;
        // An invalid value would otherwise stay in this voice and in the host's mixer.
        if (!std::isfinite(voice.smoothedGain + voice.smoothedPan + voice.envelope + voice.z1L + voice.z2L + voice.z1R + voice.z2R))
        {
            voice.active = false;
            for (int i = 0; i < numFrames; ++i)
            {
                if (!std::isfinite(outL[i])) outL[i] = 0.0f;
                if (!std::isfinite(outR[i])) outR[i] = 0.0f;
            }
        }
    }
}

void MultiSamplomaticAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    if (const double time = resetTime.exchange(0.0); time > 0.0
        && (isNonRealtime() || juce::Time::getMillisecondCounterHiRes() - time > longestRestart)) endAllVoices();
    const auto audible = audibleSlots();
    for (auto& v : voices)
        if (v.active && !v.auditionVoice && v.slot >= 0 && !audible[(size_t)v.slot] && v.terminationRemaining == 0)
            v.terminationRemaining = v.terminationTotal = juce::jmax(2, (int)std::ceil(0.003 * currentSampleRate));

    if (stopRequested.exchange(false))
    {
        forgetHeldNotes();
        // Unlike a release, this fade also ends one-shot sounds. It is longer than the one for
        // stolen voices, because here nothing new covers a click.
        for (auto& v : voices)
            if (v.active && v.terminationRemaining == 0)
                v.terminationRemaining = v.terminationTotal = juce::jmax(2, (int)std::ceil(0.02 * currentSampleRate));
    }

    // GUI audition requests are handed safely to the audio thread. The preview
    // uses the slot's normal trim, reverse, gain, pan, ADSR and output settings.
    const int auditionSlot = pendingAuditionSlot.exchange(-1);
    const int heldAudition = heldAuditionSlot.load();
    const auto releasePreview = [this](Voice& v)
    {
        if (v.active && v.auditionVoice && v.slot >= 0 && v.stage != 4 && v.terminationRemaining == 0)
            releaseVoice(v);
    };
    for (auto& v : voices)
        if (v.auditionVoice && (auditionSlot >= 0 || v.slot != heldAudition))
            releasePreview(v);

    const int request = keyboardRequest.load();
    if (request != lastKeyboardRequest)
    {
        if (lastKeyboardRequest > 0) releaseVoicesForNote((lastKeyboardRequest - 1) / 128, 1, true);
        lastKeyboardRequest = request;
        const int note = request > 0 ? (request - 1) / 128 : -1;
        heldKeyboardNote.store(note);
        if (note >= 0 && note < 128)
        {
            const int velocity = (request - 1) % 128;
            triggerMappedNote(note, velocity, 1, true);
        }
    }

    // Apply the current range to held notes as soon as the user changes it.
    for (auto& v : voices)
        if (v.active && v.slot >= 0)
        {
            const int wheel = pitchWheelValues[(size_t)(v.midiChannel - 1)].load();
            const double slotBendRange = (double)juce::jlimit(0.0f, 24.0f, slots[(size_t)v.slot].bendRange.load());
            const double bend = ((double)wheel - 8192.0) / 8192.0 * slotBendRange;
            applyVoiceBend(v, std::pow(2.0, bend / 12.0));
        }

    bool cancelAudition = false;
    const int numSamples = buffer.getNumSamples();
    auto event = midi.begin();
    const auto eventEnd = midi.end();
    // Voices are rendered in short chunks between MIDI events. Everything that cannot
    // change within a chunk is then read once instead of once per voice and sample.
    for (int n = 0; n < numSamples;)
    {
        // "<=" also accepts events that a host has placed before this block.
        for (; event != eventEnd && (*event).samplePosition <= n; ++event)
            handleMidiEvent(*event, cancelAudition);

        // Start the individual preview after same-frame mapped note events.
        if (n == 0 && !cancelAudition && auditionSlot >= 0 && auditionSlot < numSlots)
        {
            const auto* sample = slots[(size_t)auditionSlot].sample.get();
            const int group = slots[(size_t)auditionSlot].chokeGroup.load();
            if (sample != nullptr && sample->audio.getNumSamples() > 0 && group > 0 && group <= 16)
                chokeVoices(1u << group);
            startVoice(auditionSlot, 1.0f, 1, -1, false, true);
            if (heldAudition != auditionSlot)
                for (auto& v : voices)
                    if (v.slot == auditionSlot) releasePreview(v);
        }

        int end = juce::jmin(numSamples, n + maxChunk);
        if (event != eventEnd) end = juce::jmin(end, (*event).samplePosition);
        renderChunk(buffer, n, end - n);
        n = end;
    }
    primePitchShifters(numSamples);
    // Never drop events placed at or after the end: a lost note-off would leave a note hanging.
    for (; event != eventEnd; ++event)
        handleMidiEvent(*event, cancelAudition);
    publishVoices();
}

void MultiSamplomaticAudioProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    buffer.clear();
    endAllVoices(); // the releases of its notes are not followed here
}

void MultiSamplomaticAudioProcessor::publishVoices()
{
    for (auto& active : activeSlotVoices) active.store(false, std::memory_order_relaxed);
    int count = 0;
    for (size_t i = 0; i < voices.size(); ++i)
    {
        const auto& voice = voices[i];
        juce::uint64 packed = 0;
        if (voice.active && voice.slot >= 0 && voice.slot < numSlots)
        {
            activeSlotVoices[(size_t)voice.slot].store(true, std::memory_order_relaxed);
            ++count;
            const auto* sample = slots[(size_t)voice.slot].sample.get();
            const int length = sample != nullptr ? sample->audio.getNumSamples() : 0;
            // Until its pitch shifter takes over, a transposed note is heard at another place.
            const double position = voice.keepsLength && voice.shiftMix < 0.5f && voice.playedDirect ? voice.directPosition : voice.position;
            const float place = length > 0 ? (float)juce::jlimit(0.0, 1.0, position / length) : 0.0f;
            const bool released = voice.stage == 4 || voice.terminationRemaining > 0;
            packed = (juce::uint64)std::bit_cast<juce::uint32>(place) << 32 | (juce::uint64)(released ? 256 : 0) | (juce::uint64)(voice.slot + 1);
        }
        playPositions[i].store(packed, std::memory_order_relaxed);
    }
    voiceCount.store(count, std::memory_order_relaxed);
    sustainPedalDown.store(sustainPedals != 0, std::memory_order_relaxed);
}

MultiSamplomaticAudioProcessor::PlayPosition MultiSamplomaticAudioProcessor::playPosition(int voice) const noexcept
{
    const auto packed = playPositions[(size_t)voice].load(std::memory_order_relaxed);
    return { (int)(packed & 255) - 1, std::bit_cast<float>((juce::uint32)(packed >> 32)), (packed & 256) != 0 };
}

juce::AudioProcessorEditor* MultiSamplomaticAudioProcessor::createEditor()
{
    return new ui::PluginWindow(*this);
}

MultiSamplomaticAudioProcessor::WaveformView MultiSamplomaticAudioProcessor::getWaveformView(const juce::String& path) const
{
    const juce::ScopedLock lock(waveformViewLock);
    const auto it = waveformViews.find(path);
    return it == waveformViews.end() ? WaveformView{} : it->second;
}

void MultiSamplomaticAudioProcessor::rememberWaveformView(const juce::String& path, double start, double width)
{
    if (path.isEmpty()) return;
    {
        const juce::ScopedLock lock(waveformViewLock);
        const auto it = waveformViews.find(path);
        if (it != waveformViews.end() && it->second.start == start && it->second.width == width) return;
        if (start == 0.0f && width == 1.0f) waveformViews.erase(path);
        else waveformViews[path] = { start, width };
    }
    notifyStateChanged();
}

void MultiSamplomaticAudioProcessor::getStateInformation(juce::MemoryBlock& dest) { copyXmlToBinary(createStateXml(), dest); }

juce::XmlElement MultiSamplomaticAudioProcessor::createStateXml() const
{
    juce::XmlElement xml("MULTISAMPL");
    for (int g = 1; g <= 16; ++g) xml.setAttribute("rrMode" + juce::String(g), rrMode[g].load());
    xml.setAttribute("stateVersion", 9);
    xml.setAttribute("masterVolume", masterVolume.load());
    xml.setAttribute("masterPan", masterPan.load());
    xml.setAttribute("mappingSpan", (double)mappingSpan.load());
    xml.setAttribute("mappingStart", (double)mappingStart.load());
    xml.setAttribute("mappingFollow", mappingFollow.load());
    xml.setAttribute("waveformAutoZoom", waveformAutoZoom.load());
    xml.setAttribute("waveformSnapZero", waveformSnapZero.load());
    {
        const juce::ScopedLock lock(waveformViewLock);
        for (const auto& entry : waveformViews)
        {
            auto* v = xml.createNewChildElement("WAVEFORMVIEW");
            v->setAttribute("path", entry.first);
            v->setAttribute("start", (double)entry.second.start);
            v->setAttribute("width", (double)entry.second.width);
        }
    }
    for (int i = 0; i < numSlots; ++i)
    {
        auto& s = slots[(size_t)i];
        auto* e = xml.createNewChildElement("SLOT");
        e->setAttribute("index", i);
        e->setAttribute("path", getSamplePath(i));
        e->setAttribute("reverse", s.reverse.load());
        e->setAttribute("keepLength", s.keepLength.load());
        e->setAttribute("oneShot", s.oneShot.load());
        e->setAttribute("muted", s.muted.load());
        e->setAttribute("soloed", s.soloed.load());
        e->setAttribute("chokeGroup", s.chokeGroup.load());
        e->setAttribute("rrGroup", s.rrGroup.load());
        e->setAttribute("loop", s.loop.load());
        e->setAttribute("sustainLoop", s.sustainLoop.load());
        e->setAttribute("loopStart", (double)s.loopStart.load());
        e->setAttribute("loopEnd", (double)s.loopEnd.load());
        e->setAttribute("loopCrossfadeMs", (double)s.loopCrossfadeMs.load());
        e->setAttribute("lowVelocity", s.lowVelocity.load());
        e->setAttribute("highVelocity", s.highVelocity.load());
        e->setAttribute("gain", s.gain.load());
        e->setAttribute("pan", s.pan.load());
        e->setAttribute("pitch", s.pitch.load());
        e->setAttribute("bendRange", s.bendRange.load());
        e->setAttribute("output", s.output.load());
        e->setAttribute("note", s.midiNote.load());
        e->setAttribute("wasAssigned", slotWasAssigned[(size_t)i].load());
        e->setAttribute("lowKey", s.lowKey.load());
        e->setAttribute("highKey", s.highKey.load());
        e->setAttribute("start", s.start.load());
        e->setAttribute("end", s.end.load());
        e->setAttribute("volumeVelocitySensitivity", s.volumeVelocitySensitivity.load());
        e->setAttribute("invertVolumeVelocity", s.invertVolumeVelocity.load());
        e->setAttribute("velocityCurve", s.velocityCurve.load()); e->setAttribute("startVelocity", s.startVelocity.load());
        e->setAttribute("attack", s.attack.load());
        e->setAttribute("decay", s.decay.load());
        e->setAttribute("sustain", s.sustain.load());
        e->setAttribute("release", s.release.load());
        e->setAttribute("cutoffRange", s.cutoffRange.load()); e->setAttribute("resonanceRange", s.resonanceRange.load());
        e->setAttribute("cutoffCC", s.cutoffCC.load()); e->setAttribute("resonanceCC", s.resonanceCC.load());
        e->setAttribute("filterEnabled", s.filterEnabled.load());
        e->setAttribute("filterCutoff", s.filterCutoff.load());
        e->setAttribute("filterResonance", s.filterResonance.load());
        e->setAttribute("filterType", s.filterType.load());
        e->setAttribute("filterEnvAmount", s.filterEnvAmount.load()); e->setAttribute("filterEnvVelocity", s.filterEnvVelocity.load());
        e->setAttribute("filterAttack", s.filterAttack.load()); e->setAttribute("filterDecay", s.filterDecay.load());
        e->setAttribute("filterSustain", s.filterSustain.load()); e->setAttribute("filterRelease", s.filterRelease.load());
        e->setAttribute("polyphony", s.polyphony.load());
    }
    xml.setAttribute("globalCutoffRange", globalCutoffRange.load()); xml.setAttribute("globalResonanceRange", globalResonanceRange.load());
    xml.setAttribute("globalCutoffCC", globalCutoffCC.load()); xml.setAttribute("globalResonanceCC", globalResonanceCC.load());
    xml.setAttribute("globalFilterMode", globalFilterMode.load());
    xml.setAttribute("globalFilterEnabled", globalFilterEnabled.load());
    xml.setAttribute("globalFilterType", globalFilterType.load());
    xml.setAttribute("globalFilterCutoff", globalFilterCutoff.load());
    xml.setAttribute("globalFilterResonance", globalFilterResonance.load());
    xml.setAttribute("pitchBendRange", pitchBendRange.load());
    xml.setAttribute("pitchShiftMode", pitchMode.load());
    xml.setAttribute("midiFollowSelection", midiFollowSelection.load());
    return xml;
}

bool MultiSamplomaticAudioProcessor::saveKitToFile(const juce::File& file) const
{
    if (file == juce::File{} || !file.getParentDirectory().exists()) return false;
    juce::MemoryBlock state;
    const_cast<MultiSamplomaticAudioProcessor*>(this)->getStateInformation(state);
    auto xml = getXmlFromBinary(state.getData(), (int)state.getSize());
    if (xml == nullptr) return false;
    xml->setAttribute("kitVersion", 7);
    xml->setAttribute("kitName", file.getFileNameWithoutExtension());

    // Explicitly write the current filter and pitch-bend controls into the kit
    // XML as well as the normal plug-in state. This keeps kit persistence clear
    // and robust as the project-state format evolves.
    xml->setAttribute("globalFilterMode", globalFilterMode.load());
    xml->setAttribute("globalFilterEnabled", globalFilterEnabled.load());
    xml->setAttribute("globalFilterType", globalFilterType.load());
    xml->setAttribute("globalFilterCutoff", globalFilterCutoff.load());
    xml->setAttribute("globalFilterResonance", globalFilterResonance.load());
    xml->setAttribute("pitchBendRange", pitchBendRange.load());
    forEachXmlChildElement(*xml, slotXml)
    {
        if (!slotXml->hasTagName("SLOT")) continue;
        const int index = (int)slotXml->getIntAttribute("index", -1);
        if (index < 0 || index >= numSlots) continue;
        const auto& slot = slots[(size_t)index];
        slotXml->setAttribute("filterEnabled", slot.filterEnabled.load());
        slotXml->setAttribute("filterCutoff", slot.filterCutoff.load());
        slotXml->setAttribute("filterResonance", slot.filterResonance.load());
        slotXml->setAttribute("filterType", slot.filterType.load());
        slotXml->setAttribute("polyphony", slot.polyphony.load());
        slotXml->setAttribute("bendRange", slot.bendRange.load());
    }
    return file.replaceWithText(xml->toString());
}

juce::Result MultiSamplomaticAudioProcessor::savePortableKit(const juce::File& parent, juce::File& savedKit, int& missing)
{
    missing = 0;
    if (!parent.isDirectory()) return juce::Result::fail("Choose an existing destination folder.");
    juce::MemoryBlock state;
    getStateInformation(state);
    auto xml = getXmlFromBinary(state.getData(), (int)state.getSize());
    if (xml == nullptr) return juce::Result::fail("Could not capture kit state.");
    const auto folder = parent.getNonexistentChildFile("MultiSamplomatic Kit", "", false);
    const auto samples = folder.getChildFile("Samples");
    if (!samples.createDirectory().wasOk()) return juce::Result::fail("Could not create kit folder.");
    std::map<juce::String, juce::String> copied;
    forEachXmlChildElement(*xml, e)
    {
        if (!e->hasTagName("SLOT")) continue;
        const auto path = e->getStringAttribute("path");
        if (path.isEmpty()) continue;
        const juce::File source(path);
        const int index = e->getIntAttribute("index", -1);
        if (index < 0 || index >= numSlots || isSampleMissing(index) || !source.existsAsFile())
        {
            ++missing;
            continue;
        }
        auto it = copied.find(path);
        if (it == copied.end())
        {
            const auto relative = "Samples/" + juce::String((int)copied.size() + 1) + "/" + source.getFileName();
            const auto target = folder.getChildFile(relative);
            if (!target.getParentDirectory().createDirectory().wasOk() || target.exists()
                || !source.copyFileTo(target) || target.getSize() != source.getSize())
                return juce::Result::fail("Copy failed: " + path + "\nIncomplete export left at: " + folder.getFullPathName());
            it = copied.emplace(path, relative).first;
        }
        e->setAttribute("path", it->second);
        e->setAttribute("portableRelative", true);
    }
    forEachXmlChildElement(*xml, e)
    {
        if (!e->hasTagName("WAVEFORMVIEW")) continue;
        const auto it = copied.find(e->getStringAttribute("path"));
        if (it != copied.end())
        {
            e->setAttribute("path", it->second);
            e->setAttribute("portableRelative", true);
        }
    }
    xml->setAttribute("kitVersion", 8);
    xml->setAttribute("kitName", folder.getFileName());
    const auto file = folder.getChildFile(folder.getFileName() + ".mskit");
    if (!file.replaceWithText(xml->toString()))
        return juce::Result::fail("Could not write kit. Incomplete export left at: " + folder.getFullPathName());
    savedKit = file;
    return juce::Result::ok();
}

int MultiSamplomaticAudioProcessor::loadKitFromFile(const juce::File& file, bool recordUndo)
{
    if (!file.existsAsFile()) return -1;
    auto xml = juce::XmlDocument::parse(file);
    if (xml == nullptr || !xml->hasTagName("MULTISAMPL")) return -1;
    int missing = 0;
    forEachXmlChildElement(*xml, e)
    {
        if (!e->getBoolAttribute("portableRelative", false)) continue;
        if (!e->hasTagName("SLOT") && !e->hasTagName("WAVEFORMVIEW")) continue;
        const auto relative = e->getStringAttribute("path");
        if (relative.isEmpty() || juce::File::isAbsolutePath(relative)) return -1;
        const auto resolved = file.getParentDirectory().getChildFile(relative);
        if (!resolved.isAChildOf(file.getParentDirectory())) return -1;
        e->setAttribute("path", resolved.getFullPathName());
        e->removeAttribute("portableRelative");
    }
    juce::MemoryBlock state;
    copyXmlToBinary(*xml, state);
    if (recordUndo)
    {
        recordUndoState();
        undoHistory.back().master = { masterVolume.load(), masterPan.load() };
    }
    setStateInformation(state.getData(), (int)state.getSize());
    rememberKitFile(file);
    missing = 0;
    for (int i = 0; i < numSlots; ++i) if (isSampleMissing(i)) ++missing;
    return missing;
}

void MultiSamplomaticAudioProcessor::startNewKit()
{
    const auto now = makeUndoSnapshot();
    UndoSnapshot state;
    for (int i = 0; i < numSlots; ++i)
    {
        auto& slot = state.slots[(size_t)i];
        slot.lowKey = slot.midiNote = slot.highKey = defaultMidiNoteForSlot(i);
    }
    state.midiFollowSelection = now.midiFollowSelection;
    state.pitchMode = now.pitchMode;
    recordUndoState();
    restoreUndoSnapshot(state);
    pruneUndoHistoryMemory();
}

void MultiSamplomaticAudioProcessor::rememberKitFile(const juce::File& file)
{
    kitFingerprints[file.getFullPathName()] = kitFingerprint();
    setKitFile(file);
}

bool MultiSamplomaticAudioProcessor::isKitChanged() const
{
    const auto known = kitFingerprints.find(getKitFile().getFullPathName());
    return known != kitFingerprints.end() && known->second != kitFingerprint();
}

juce::int64 MultiSamplomaticAudioProcessor::kitFingerprint() const
{
    auto xml = createStateXml();
    for (const char* view : { "mappingSpan", "mappingStart", "mappingFollow", "waveformAutoZoom",
                              "waveformSnapZero", "midiFollowSelection" })
        xml.removeAttribute(view);
    xml.deleteAllChildElementsWithTagName("WAVEFORMVIEW");
    return xml.toString(juce::XmlElement::TextFormat().singleLine()).hashCode64();
}

void MultiSamplomaticAudioProcessor::setStateInformation(const void* data, int size)
{
    auto xml = getXmlFromBinary(data, size);
    if (xml == nullptr || !xml->hasTagName("MULTISAMPL")) return;
    setKitFile({});
    for (int g = 1; g <= 16; ++g) rrMode[g].store(juce::jlimit(0, 3, xml->getIntAttribute("rrMode" + juce::String(g), 0)));
    resetRRHistory();
    masterVolume.store(juce::jlimit(0.0f,1.0f,(float)xml->getDoubleAttribute("masterVolume",1.0)));
    masterPan.store(juce::jlimit(-1.0f,1.0f,(float)xml->getDoubleAttribute("masterPan",0.0)));
    globalCutoffRange.store(juce::jlimit(0,10200,xml->getIntAttribute("globalCutoffRange",10100)));
    globalResonanceRange.store(juce::jlimit(0,10200,xml->getIntAttribute("globalResonanceRange",10100)));
    globalCutoffCC.store(juce::jlimit(-1,119,xml->getIntAttribute("globalCutoffCC",-1)));
    globalResonanceCC.store(juce::jlimit(-1,119,xml->getIntAttribute("globalResonanceCC",-1)));
    globalFilterMode.store(xml->getBoolAttribute("globalFilterMode", false));
    globalFilterEnabled.store(xml->getBoolAttribute("globalFilterEnabled", false));
    globalFilterType.store(juce::jlimit(0, 3, xml->getIntAttribute("globalFilterType", 0)));
    globalFilterCutoff.store((float)xml->getDoubleAttribute("globalFilterCutoff", 12000.0));
    globalFilterResonance.store((float)xml->getDoubleAttribute("globalFilterResonance", 0.707));
    pitchBendRange.store(juce::jlimit(0.0f, 24.0f, (float)xml->getDoubleAttribute("pitchBendRange", 24.0)));
    setPitchMode(xml->getIntAttribute("pitchShiftMode", classicPitchMode));
    midiFollowSelection.store(xml->getBoolAttribute("midiFollowSelection", true));
    mappingSpan.store(juce::jlimit(4.0f, 128.0f, (float)xml->getDoubleAttribute("mappingSpan", 128.0)));
    mappingStart.store(juce::jlimit(0.0f, 128.0f - mappingSpan.load(), (float)xml->getDoubleAttribute("mappingStart", 0.0)));
    mappingFollow.store(xml->getBoolAttribute("mappingFollow", true));
    waveformAutoZoom.store(xml->getBoolAttribute("waveformAutoZoom", false));
    waveformSnapZero.store(xml->getBoolAttribute("waveformSnapZero", false));
    {
        const juce::ScopedLock lock(waveformViewLock);
        waveformViews.clear();
        forEachXmlChildElement(*xml, v)
        {
            if (!v->hasTagName("WAVEFORMVIEW")) continue;
            const auto path = v->getStringAttribute("path");
            const auto w = v->getDoubleAttribute("width", 1.0);
            const auto x = v->getDoubleAttribute("start", 0.0);
            if (path.isEmpty() || !std::isfinite(w) || !std::isfinite(x)) continue;
            const double width = juce::jlimit(1.0e-9, 1.0, w);
            waveformViews[path] = { juce::jlimit(0.0, 1.0 - width, x), width };
        }
    }
    for (int i = 0; i < numSlots; ++i)
    {
        slotWasAssigned[(size_t)i].store(false);
        slots[(size_t)i].cutoffRange.store(10100); slots[(size_t)i].resonanceRange.store(10100);
        slots[(size_t)i].cutoffCC.store(-1); slots[(size_t)i].resonanceCC.store(-1);
        slots[(size_t)i].lowVelocity.store(1);
        slots[(size_t)i].highVelocity.store(127);
        clearSample(i);
    }
    forEachXmlChildElement(*xml, e)
    {
        if (!e->hasTagName("SLOT")) continue;
        const int i = (int)e->getIntAttribute("index", -1);
        if (i < 0 || i >= numSlots) continue;
        auto& s = slots[(size_t)i];
        s.reverse.store(e->getBoolAttribute("reverse", false));
        s.keepLength.store(e->getBoolAttribute("keepLength", true));
        s.oneShot.store(e->getBoolAttribute("oneShot", false));
        s.muted.store(e->getBoolAttribute("muted", false));
        s.soloed.store(e->getBoolAttribute("soloed", false));
        s.chokeGroup.store(juce::jlimit(0, 16, e->getIntAttribute("chokeGroup", 0)));
        s.rrGroup.store(juce::jlimit(0, 16, e->getIntAttribute("rrGroup", 0)));
        s.loop.store(e->getBoolAttribute("loop", false) && !s.oneShot.load());
        s.sustainLoop.store(e->getBoolAttribute("sustainLoop", false));
        auto readLoop = [&](const char* key, float fallback) { const double v = e->getDoubleAttribute(key, fallback); return std::isfinite(v) ? (float)juce::jlimit(0.0, 1.0, v) : fallback; };
        s.loopStart.store(readLoop("loopStart", 0.0f)); s.loopEnd.store(readLoop("loopEnd", 1.0f));
        const double fadeMs = e->getDoubleAttribute("loopCrossfadeMs", 0.0);
        s.loopCrossfadeMs.store(std::isfinite(fadeMs) ? (float)juce::jlimit(0.0, 100.0, fadeMs) : 0.0f);
        s.lowVelocity.store(juce::jlimit(1, 127, e->getIntAttribute("lowVelocity", 1)));
        s.highVelocity.store(juce::jlimit(s.lowVelocity.load(), 127, e->getIntAttribute("highVelocity", 127)));
        s.gain.store((float)e->getDoubleAttribute("gain", 1.0));
        s.pan.store((float)e->getDoubleAttribute("pan", 0.0));
        s.pitch.store((float)e->getDoubleAttribute("pitch", 0.0));
        s.bendRange.store(juce::jlimit(0.0f, 24.0f, (float)e->getDoubleAttribute("bendRange", pitchBendRange.load())));
        s.output.store(juce::jlimit(0, numOutputs - 1, (int)e->getIntAttribute("output", 0)));
        const int legacyNote = juce::jlimit(0, 127, (int)e->getIntAttribute("note", defaultMidiNoteForSlot(i)));
        s.midiNote.store(legacyNote);
        s.lowKey.store(juce::jlimit(0, 127, (int)e->getIntAttribute("lowKey", legacyNote)));
        s.highKey.store(juce::jlimit(s.lowKey.load(), 127, (int)e->getIntAttribute("highKey", legacyNote)));
        s.midiNote.store(juce::jlimit(s.lowKey.load(), s.highKey.load(), legacyNote));
        slotWasAssigned[(size_t)i].store(e->getBoolAttribute("wasAssigned", e->getStringAttribute("path").isNotEmpty()));
        s.start.store((float)e->getDoubleAttribute("start", 0.0));
        s.end.store((float)e->getDoubleAttribute("end", 1.0));
        s.volumeVelocitySensitivity.store(juce::jlimit(0.0f, 1.0f, (float)e->getDoubleAttribute("volumeVelocitySensitivity", 1.0)));
        s.invertVolumeVelocity.store(e->getBoolAttribute("invertVolumeVelocity", false));
        s.velocityCurve.store(juce::jlimit(0, 2, e->getIntAttribute("velocityCurve", 0)));
        const double skipped = e->getDoubleAttribute("startVelocity", 0.0);
        s.startVelocity.store(std::isfinite(skipped) ? (float)juce::jlimit(0.0, 1.0, skipped) : 0.0f);
        s.attack.store((float)e->getDoubleAttribute("attack", 0.005));
        s.decay.store((float)e->getDoubleAttribute("decay", 0.080));
        s.sustain.store((float)e->getDoubleAttribute("sustain", 0.85));
        s.release.store((float)e->getDoubleAttribute("release", 0.120));
        s.cutoffRange.store(juce::jlimit(0,10200,e->getIntAttribute("cutoffRange",10100)));
        s.resonanceRange.store(juce::jlimit(0,10200,e->getIntAttribute("resonanceRange",10100)));
        s.cutoffCC.store(juce::jlimit(-1,119,e->getIntAttribute("cutoffCC",-1)));
        s.resonanceCC.store(juce::jlimit(-1,119,e->getIntAttribute("resonanceCC",-1)));
        s.filterEnabled.store(e->getBoolAttribute("filterEnabled", false));
        s.filterCutoff.store((float)e->getDoubleAttribute("filterCutoff", 12000.0));
        s.filterResonance.store((float)e->getDoubleAttribute("filterResonance", 0.707));
        s.filterType.store(juce::jlimit(0, 3, e->getIntAttribute("filterType", 0)));
        const auto readEnvelope = [&](std::atomic<float>& value, const char* key, double low, double high, double fallback)
        { const double v = e->getDoubleAttribute(key, fallback); value.store((float)(std::isfinite(v) ? juce::jlimit(low, high, v) : fallback)); };
        readEnvelope(s.filterEnvAmount, "filterEnvAmount", -8.0, 8.0, 0.0); readEnvelope(s.filterEnvVelocity, "filterEnvVelocity", 0.0, 1.0, 0.0);
        readEnvelope(s.filterAttack, "filterAttack", 0.001, 5.0, 0.005); readEnvelope(s.filterDecay, "filterDecay", 0.02, 5.0, 0.2);
        readEnvelope(s.filterSustain, "filterSustain", 0.0, 1.0, 0.0); readEnvelope(s.filterRelease, "filterRelease", 0.02, 10.0, 0.2);
        s.polyphony.store(juce::jlimit(1, 64, (int)e->getIntAttribute("polyphony", 64)));
        const juce::File f(e->getStringAttribute("path"));
        const auto path = e->getStringAttribute("path");
        if (path.isNotEmpty() && !loadSample(i, f))
        {
            auto missing = std::make_shared<SampleData>();
            missing->path = path;
            setSlotSample(i, missing);
            slotWasAssigned[(size_t)i].store(true);
        }
    }
    ++waveformViewRevision;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MultiSamplomaticAudioProcessor();
}
