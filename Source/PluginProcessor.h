#pragma once
#include <JuceHeader.h>
#include <array>
#include <bitset>
#include <random>
#include <map>
#include <memory>
#include <algorithm>
#include <deque>
#include <unordered_set>
#include "ReaperPitchShift.h"

class MultiSamplomaticAudioProcessor final : public juce::AudioProcessor,
                                             private juce::VST3ClientExtensions,
                                             private juce::Timer
{
public:
    static constexpr int numSlots = 128;
    static constexpr int numOutputs = 16;
    // Sequential default mapping: slot 1 starts at MIDI note 36 and
    // advances one semitone per slot, wrapping after MIDI note 127.
    // All 128 slots therefore receive one distinct MIDI note (0-127).
    static constexpr int defaultMidiNoteForSlot(int index)
    {
        return (36 + index) % 128;
    }

    struct SampleData
    {
        juce::AudioBuffer<float> audio;
        double sourceRate = 44100.0;
        juce::String path;
        juce::Time modified;
        juce::int64 fileSize = 0;
    };

    struct Slot
    {
        // Replaced only through setSlotSample() or under the callback lock, so the audio thread can
        // read it directly. Other threads use std::atomic_load, which takes a process-wide lock in
        // MSVC's library and must therefore never be used while rendering.
        std::shared_ptr<const SampleData> sample;
        std::atomic<bool> reverse { false };
        std::atomic<bool> keepLength { true }; // when transposed in a pitch shift mode
        std::atomic<bool> oneShot { false };
        std::atomic<bool> muted { false }, soloed { false };
        std::atomic<int> chokeGroup { 0 };
        std::atomic<int> rrGroup { 0 };
        std::atomic<bool> loop { false };
        std::atomic<bool> sustainLoop { false };
        std::atomic<float> loopStart { 0.0f }, loopEnd { 1.0f };
        std::atomic<float> loopCrossfadeMs { 0.0f };
        std::atomic<int> lowVelocity { 1 }, highVelocity { 127 };
        std::atomic<float> volumeVelocitySensitivity { 1.0f };
        std::atomic<bool> invertVolumeVelocity { false };
        std::atomic<int> velocityCurve { 0 }; // 0 linear, 1 soft, 2 hard
        std::atomic<float> startVelocity { 0.0f }; // how much of START-END the softest notes skip
        std::atomic<float> gain { 1.0f };
        std::atomic<float> pan { 0.0f };
        std::atomic<float> pitch { 0.0f }; // semitones
        std::atomic<float> bendRange { 1.0f }; // per-slot MIDI pitch bend range, semitones in either direction
        std::atomic<int> output { 0 };
        std::atomic<int> midiNote { 60 }; // root key (legacy single-note mapping)
        std::atomic<int> lowKey { 60 };
        std::atomic<int> highKey { 60 };
        std::atomic<float> start { 0.0f };
        std::atomic<float> end { 1.0f };
        std::atomic<float> attack { 0.005f };
        std::atomic<float> decay { 0.080f };
        std::atomic<float> sustain { 0.85f };
        std::atomic<float> release { 0.120f };
        std::atomic<int> cutoffCC { -1 }, resonanceCC { -1 };
        std::atomic<int> cutoffRange { 10100 }, resonanceRange { 10100 };
        std::atomic<bool> filterEnabled { false };
        std::atomic<float> filterCutoff { 12000.0f };
        std::atomic<float> filterResonance { 0.707f };
        std::atomic<int> filterType { 0 }; // 0 low-pass, 1 high-pass, 2 band-pass, 3 notch
        // Moves the cutoff of this sound's voices, also of the shared filter.
        std::atomic<float> filterEnvAmount { 0.0f };   // octaves at the top of the envelope, 0 = off
        std::atomic<float> filterEnvVelocity { 0.0f }; // 0..1, how much softer notes reduce the amount
        std::atomic<float> filterAttack { 0.005f }, filterDecay { 0.2f }, filterSustain { 0.0f }, filterRelease { 0.2f };
        std::atomic<int> polyphony { 64 }; // maximum simultaneous voices for this sample slot
    };

    MultiSamplomaticAudioProcessor();
    ~MultiSamplomaticAudioProcessor() override { stopTimer(); }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "MultiSamplomatic Live"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    juce::VST3ClientExtensions* getVST3ClientExtensions() override { return this; }

    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    bool loadSample(int slot, const juce::File& file);
    void applyEmbeddedWaveLoop(int slot, const juce::File& file);
    bool locateMissingSamples(const juce::String& originalPath, const juce::File& file, bool recordUndo = true, int onlySlot = -1);
    juce::String audioFileWildcard() const { return formatManager.getWildcardForAllFormats(); }
    void assignNextAvailableKey(int slot);
    bool hasSlotBeenAssigned(int slot) const { return slot >= 0 && slot < numSlots && slotWasAssigned[(size_t)slot].load(); }
    bool requestAudition(int slot);
    void releaseAudition() noexcept { heldAuditionSlot.store(-1); }
    // GUI publishes a single held key; audio thread owns all voices.
    std::atomic<int> keyboardRequest { 0 }; // 0 = released; otherwise 1 + note*128 + velocity
    std::array<std::atomic<int>, 17> rrMode {};
    std::array<std::atomic<unsigned int>, 128> heldMidiKeys {};
    std::atomic<int> heldKeyboardNote { -1 };
    void clearSample(int slot);
    // Copies to the first empty slots, in one undo step. Returns the new slots in the same order,
    // or nothing if there is no room for all of them.
    std::vector<int> duplicateSlots(const std::vector<int>& sources);
    struct NewSound
    {
        juce::File file;
        int low = 60, root = 60, high = 60, bottom = 1, top = 127, rrGroup = 0;
        double startSeconds = 0.0, endSeconds = 0.0; // the part to play, both zero = the whole file
    };
    // Fills the first empty slots, in one undo step. Returns them in the same order. If there is no room
    // for all sounds, or one of the files cannot be read, nothing changes and the result is empty.
    // With a first slot, the files go to the slots from there on. Slots that are in use keep their keys and
    // sound settings, only the part to play and the loop points start anew. A missing file is never replaced.
    std::vector<int> addSounds(const std::vector<NewSound>& sounds, juce::File& unreadable, int firstSlot = -1);
    Slot& getSlot(int i) { return slots[(size_t) juce::jlimit(0, numSlots - 1, i)]; }
    const Slot& getSlot(int i) const { return slots[(size_t) juce::jlimit(0, numSlots - 1, i)]; }
    bool isSampleMissing(int i) const;
    juce::String getSamplePath(int i) const;
    bool saveKitToFile(const juce::File& file) const;
    juce::Result savePortableKit(const juce::File& parent, juce::File& savedKit, int& missing);
    int loadKitFromFile(const juce::File& file, bool recordUndo = false); // returns number of missing sample files, or -1 on failure
    void startNewKit(); // in one undo step; the master, the pitch mode and the view stay

    // The kit file that the sounds were loaded from or saved to since the project was opened. Undo brings
    // back the previous one. Message thread only, except for getKitFile.
    juce::File getKitFile() const { const juce::ScopedLock lock(kitFileLock); return kitFile; }
    void rememberKitFile(const juce::File& file); // call when it holds the current sounds
    bool isKitChanged() const;                    // compared with that file, apart from the view
    std::atomic<int> globalCutoffCC { -1 }, globalResonanceCC { -1 };
    std::atomic<int> globalCutoffRange { 10100 }, globalResonanceRange { 10100 };
    std::array<std::atomic<int>, 120> ccValues {};
    std::atomic<int> lastFilterCC { -1 };
    std::atomic<unsigned> filterCCSerial { 0 }, filterChangeSerial { 0 };
    std::atomic<float> masterVolume { 1.0f }, masterPan { 0.0f }; // normalized volume, bipolar balance
    std::atomic<bool> globalFilterMode { false }; // false = per sample, true = all samples
    std::atomic<bool> globalFilterEnabled { false };
    std::atomic<int> globalFilterType { 0 };
    std::atomic<float> globalFilterCutoff { 12000.0f };
    std::atomic<float> globalFilterResonance { 0.707f };
    std::atomic<float> pitchBendRange { 24.0f }; // semitones in either direction; 0 disables pitch bend
    // How notes are transposed: classicPitchMode resamples (pitch and length change together);
    // projectPitchMode follows the REAPER project's default pitch shift mode; any other value is
    // a REAPER pitch shifter, (mode << 16) + submode. REAPER's pitch shifters keep the length.
    // A mode this host cannot provide is remembered but plays as classic.
    static constexpr int classicPitchMode = -1, projectPitchMode = -2;
    int getPitchMode() const noexcept { return pitchMode.load(); }
    int getActivePitchMode() const noexcept { return activePitchMode.load(); } // what is really used: classic or a pitch shifter
    void setPitchMode(int mode);
    const ReaperPitchShiftApi& getReaperPitchShift() const noexcept { return reaperPitchShift; }
    std::atomic<bool> midiFollowSelection { true }; // MIDI notes select their sound
    std::atomic<int> lastMidiTriggeredSlot { -1 };
    std::array<std::atomic<unsigned int>, numSlots> slotTriggerCount {}; // notes started by MIDI or the on-screen keyboard
    std::array<std::atomic<bool>, numSlots> activeSlotVoices {};
    std::atomic<int> voiceCount { 0 };            // playing now, fading ones included
    std::atomic<bool> sustainPedalDown { false }; // on any MIDI channel
    std::atomic<int> pitchWheel { 8192 };         // the one moved last, 0..16383, centre 8192
    // Where a voice was in its file at the end of the last block, 0..1.
    static constexpr int maxNotes = 64, maxVoices = maxNotes + 16; // the others let displaced notes fade out
    struct PlayPosition { int slot = -1; float place = 0.0f; bool released = false; };
    PlayPosition playPosition(int voice) const noexcept; // slot -1: the voice is silent
    // Fades out everything that sounds, whatever holds it. Safe to call from any thread: the audio
    // thread does it at the start of its next block. Notes that arrive later play normally.
    void stopAllNotes() noexcept { stopRequested.store(true); }
    std::atomic<float> mappingSpan { 128.0f }, mappingStart { 0.0f };
    std::atomic<bool> mappingFollow { true };
    std::atomic<bool> waveformAutoZoom { false };
    std::atomic<bool> waveformSnapZero { false };
    struct WaveformView { double start = 0.0, width = 1.0; };
    WaveformView getWaveformView(const juce::String& path) const;
    void rememberWaveformView(const juce::String& path, double start, double width);
    std::atomic<unsigned> waveformViewRevision { 0 };
    std::array<std::atomic<bool>, numSlots> slotWasAssigned {};
    // Session-local, RAM-bounded undo/redo. Audio is retained through shared_ptrs,
    // so a replaced sample remains available while its history entry exists.
    void recordUndoState();
    void recordMasterUndoState(int target);
    void editMasterFromUI(int target, float value);
    void editSlotMixFromUI(int index, bool pan, float value);
    void editSlotFilterFromUI(int index, bool resonance, float value);
    void editGlobalFilterFromUI(bool resonance, float value);
    bool undo();
    bool redo();
    bool canUndo() const { return !undoHistory.empty(); }
    bool canRedo() const { return !redoHistory.empty(); }
    void notifyStateChanged() { updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true)); }

private:
    mutable juce::CriticalSection waveformViewLock;
    std::map<juce::String, WaveformView> waveformViews;
    juce::AudioProcessorParameter* masterVolumeParameter = nullptr;
    juce::AudioProcessorParameter* masterPanParameter = nullptr;
    juce::AudioProcessorParameter* globalFrequencyParameter = nullptr;
    juce::AudioProcessorParameter* globalQParameter = nullptr;
    std::array<juce::AudioProcessorParameter*, numSlots> slotVolumeParameters {}, slotPanParameters {};
    std::array<juce::AudioProcessorParameter*, numSlots> slotFrequencyParameters {}, slotQParameters {};
    struct Voice
    {
        bool active = false;
        int slot = -1;
        double position = 0.0;
        double increment = 1.0;
        double baseIncrement = 1.0;
        int midiChannel = 1;
        int triggeredNote = -1;
        bool keyReleased = false;
        bool leftLoop = false; // plays on to the end of the sample after its release
        bool heldByPedal = false; // key is up, but the sustain pedal is down
        bool keyboardVoice = false;
        bool auditionVoice = false;
        float cachedCutoff = -1.0f, cachedResonance = -1.0f;
        int cachedFilterType = -1;
        int filterTick = 0;
        float appliedCutoff = -1.0f; // the cached one moved by the filter's envelope
        float filterEnvelope = 0.0f, filterReleaseStep = -1.0f; // the step is negative before the release
        bool filterAttackDone = false;
        float a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, mixInput = 0.0f, mixBand = 0.0f, mixLow = 0.0f;
        float bandL = 0.0f, lowL = 0.0f, bandR = 0.0f, lowR = 0.0f;
        int age = 0;
        float smoothedGain = 1.0f, smoothedPan = 0.0f;
        float velocity = 1.0f;
        float envelope = 0.0f;
        float releaseStep = 0.0f;
        float shortestAttack = 0.001f; // seconds
        int terminationRemaining = 0, terminationTotal = 0;
        int stage = 0; // 0 off, 1 attack, 2 decay, 3 sustain, 4 release
        // Length-preserving playback: position runs at the original speed and pitchRatio
        // is applied by this voice's entry in pitchShifters.
        bool keepsLength = false;
        double sourceStep = 1.0;
        double pitchRatio = 1.0;
        // idle: untransposed so far; priming: plays resampled while its shifter catches up.
        enum class ShifterState { idle, priming, running };
        ShifterState shifterState = ShifterState::idle;
        int shifter = -1;       // index in pitchShifters
        int shifterLag = 0;     // frames played since priming began
        double directPosition = 0.0; // position of the resampled signal
        bool playedDirect = false;
        float shiftMix = 0.0f;  // 0 resampled, 1 pitch shifter
    };

    // How far the start of a pitch shifter may be moved to align it with the resampled signal.
    static constexpr int maxAlignment = 480, alignmentWindow = 480;
    static constexpr int maxReserve = alignmentWindow; // that much is ready when a shifter takes over
    static constexpr int maxPrimingFrames = 1 << 17, maxLiveFeed = 1 << 13;
    // REAPER's engines need up to 8 MB each, so only this many are kept ready for live playback.
    static constexpr size_t maxLiveShifters = 16;

    // Reads ahead of its voice so that the shifter's latency is never heard.
    struct PitchShifter
    {
        std::unique_ptr<IReaperPitchShift> engine;
        bool warm = false;
        double readPosition = 0.0;
        double ratio = 1.0;
        int available = 0;
        std::array<double, 64> frames {}; // interleaved stereo
        // Most recent output, addressed by the number of frames since the start.
        int primed = 0, produced = 0, consumed = 0;
        int reserve = 0; // frames of output kept ready
        std::array<float, 2048 * 2> recent {};
        float& history(int frame, int channel) { return recent[(size_t)(2 * (frame & 2047) + channel)]; }
        void keepOutput()
        {
            for (int i = 0; i < available; ++i, ++produced)
                for (int channel = 0; channel < 2; ++channel) history(produced, channel) = (float)frames[(size_t)(2 * i + channel)];
            available = 0;
        }
    };

    struct PlaybackRegion
    {
        int first = 0, last = 1, loopFirst = 0, loopLast = 1;
        double fade = 0.0;
        bool looping = false, crossfading = false, reverse = false;
    };

    static constexpr int maxChunk = 64;
    // What one voice plays in a chunk, before its envelope, filter and level.
    struct VoiceFrames
    {
        std::array<float, maxChunk> left, right;
        std::array<double, maxChunk> position;
    };

    struct SlotSnapshot
    {
        std::shared_ptr<const SampleData> sample;
        bool assigned = false, reverse = false, keepLength = true, filterEnabled = false, oneShot = false, loop = false;
        bool muted = false, soloed = false;
        int chokeGroup = 0;
        int rrGroup = 0;
        bool sustainLoop = false;
        float loopStart = 0.0f, loopEnd = 1.0f;
        float loopCrossfadeMs = 0.0f;
        int lowVelocity = 1, highVelocity = 127;
        float volumeVelocitySensitivity = 1.0f;
        bool invertVolumeVelocity = false;
        int velocityCurve = 0;
        float startVelocity = 0.0f;
        float gain = 1.0f, pan = 0.0f, pitch = 0.0f, bendRange = 1.0f;
        int output = 0, midiNote = 60, lowKey = 60, highKey = 60, filterType = 0, polyphony = 64;
        float start = 0.0f, end = 1.0f, attack = 0.005f, decay = 0.080f, sustain = 0.85f, release = 0.120f;
        float filterCutoff = 12000.0f, filterResonance = 0.707f;
        float filterEnvAmount = 0.0f, filterEnvVelocity = 0.0f;
        float filterAttack = 0.005f, filterDecay = 0.2f, filterSustain = 0.0f, filterRelease = 0.2f;
        int cutoffCC = -1, resonanceCC = -1;
        int cutoffRange = 10100, resonanceRange = 10100;
    };
    struct UndoSnapshot
    {
        int masterTarget = 0; // 0: regular snapshot, 1: volume, 2: pan
        float masterValue = 0.0f;
        std::array<SlotSnapshot, numSlots> slots;
        std::array<int, 17> rrModes {};
        bool globalFilterMode = false, globalFilterEnabled = false, midiFollowSelection = true;
        int globalFilterType = 0, globalCutoffCC = -1, globalResonanceCC = -1;
        int globalCutoffRange = 10100, globalResonanceRange = 10100;
        float globalFilterCutoff = 12000.0f, globalFilterResonance = 0.707f, pitchBendRange = 24.0f;
        int pitchMode = classicPitchMode;
        juce::File kitFile;
        std::optional<std::pair<float, float>> master; // volume and pan, only where another kit was loaded
    };
    juce::XmlElement createStateXml() const;
    juce::int64 kitFingerprint() const;
    void setKitFile(const juce::File& file) { const juce::ScopedLock lock(kitFileLock); kitFile = file; }
    juce::CriticalSection kitFileLock;
    juce::File kitFile;
    std::map<juce::String, juce::int64> kitFingerprints; // of the files, when they were loaded or saved
    UndoSnapshot makeUndoSnapshot() const;
    void restoreUndoSnapshot(const UndoSnapshot& snapshot);
    void pruneUndoHistoryMemory();
    std::deque<UndoSnapshot> undoHistory, redoHistory;
    static constexpr size_t maxUndoSteps = 20;
    static constexpr size_t maxUndoRetainedAudioBytes = 256u * 1024u * 1024u;
    std::array<Slot, numSlots> slots;
    std::array<Voice, maxVoices> voices;
    std::array<std::atomic<juce::uint64>, maxVoices> playPositions {}; // each in one piece, so that its parts belong together
    using PitchShifters = std::array<PitchShifter, 64>; // shared by the voices
    std::unique_ptr<PitchShifters> pitchShifters; // null while playing classic; swapped under the callback lock
    std::atomic<int> pitchMode { classicPitchMode };
    ReaperPitchShiftApi reaperPitchShift;
    std::atomic<int> activePitchMode { classicPitchMode };
    int preparedPitchMode = classicPitchMode; // differs from the active mode if REAPER could not create it
    double preparedPitchRate = 0.0;
    juce::CriticalSection pitchShifterUpdateLock; // always taken before the callback lock
    void timerCallback() override { updatePitchShifters(); } // notices changes of the project's default mode
    void setIHostApplication(Steinberg::FUnknown* host) override;
    void updatePitchShifters();
    void applyVoiceBend(Voice& voice, double bendRatio);
    static double followLoop(const PlaybackRegion& region, double& position);
    bool crossfadesNow(Voice&, const PlaybackRegion&);
    static void readBetweenFrames(const SampleData& sample, const PlaybackRegion& region, double position, bool inLoop, float& left, float& right);
    static void readFrame(const SampleData& sample, const PlaybackRegion& region, double position, double phase, float& left, float& right);
    int readVoice(Voice& voice, const SampleData& sample, const PlaybackRegion& region, int count, VoiceFrames& frames);
    static void readSourceFrame(const SampleData& sample, const PlaybackRegion& region, double& position, double step, float& left, float& right);
    int shifterFramesFed = 0; // in the current block
    int feedPitchShifter(Voice& voice, const SampleData& sample, const PlaybackRegion& region, int maxFrames);
    bool acquirePitchShifter(Voice& voice);
    void continueResampled(Voice& voice);
    void primePitchShifters(int blockFrames);
    void joinPitchShifter(Voice& voice, const SampleData& sample, const PlaybackRegion& region);
    void readPitchShiftedFrame(Voice& voice, const SampleData& sample, const PlaybackRegion& region, float& left, float& right);
    juce::AudioFormatManager formatManager;
    float smoothedMasterGain = 1.0f, smoothedMasterPan = 0.0f;
    double currentSampleRate = 44100.0;
    int ageCounter = 0;
    std::atomic<bool> stopRequested { false };
    std::atomic<double> resetTime { 0.0 }; // of a reset that no block has followed yet
    static constexpr double longestRestart = 200.0; // ms, it takes up to about 25
    std::atomic<int> pendingAuditionSlot { -1 };
    std::atomic<int> heldAuditionSlot { -1 };
    std::array<std::atomic<int>, 16> pitchWheelValues; // 0..16383, centre 8192

    std::array<std::atomic<int>, 17> rrNextSlot {};
    std::array<int, 17> rrLastSlot {}, rrActiveMode {};
    std::array<std::bitset<numSlots>, 17> rrPlayed {};
    std::mt19937 rrRandom { std::random_device{}() };
    void resetRRHistory();
    std::shared_ptr<const SampleData> readSample(const juce::File& file);
    void setSlotSample(int index, std::shared_ptr<const SampleData> sample);
    void handleMidiEvent(const juce::MidiMessageMetadata& event, bool& cancelAudition);
    void renderChunk(juce::AudioBuffer<float>& buffer, int firstFrame, int numFrames);
    void updateVoiceFilter(Voice& voice, int filterType, float targetCutoff, float targetQ, float envelopeOctaves);
    void advanceFilterEnvelope(Voice& voice, const Slot& slot, int frames) const;
    static int framesToSkip(const Slot& slot, const SampleData& sample, float velocity);
    static PlaybackRegion playbackRegion(const Voice& voice, const Slot& slot, const SampleData& sample);
    void releaseVoice(Voice& voice);
    void setSustainPedal(int midiChannel, bool down);
    void forgetHeldNotes(); // keys, pedals, the on-screen keyboard and previews
    void endAllVoices(); // at once, for when nothing is heard
    void publishVoices();
    void setPitchWheel(int midiChannel, int value);
    unsigned int sustainPedals = 0; // one bit per MIDI channel, audio thread only
    int lastKeyboardRequest = 0;
    void chokeVoices(unsigned int groups);
    std::array<bool, numSlots> audibleSlots() const;
    void triggerMappedNote(int note, int velocity, int channel, bool keyboardVoice);
    void startVoice(int slot, float velocity, int midiChannel = 1, int triggeredNote = -1, bool keyboardVoice = false, bool auditionVoice = false);
    void releaseVoicesForNote(int note, int midiChannel, bool keyboardVoice = false);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MultiSamplomaticAudioProcessor)
};
