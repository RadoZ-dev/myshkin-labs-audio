#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "StepSequencer.h"
#include "SessionRecorder.h"
#include "TempoLink.h"
#include "FxLoopLink.h"

namespace rack
{
using namespace juce;

// Sections of the rig. The middle section has two chains (A and B).
// The mic section is a line of its own: input 2 and whatever is put on it, on their way to the sidechains.
enum SectionId { secInput = 0, secMidA = 1, secMidB = 2, secOutput = 3, secMic = 4, numSections };     // saved as numbers
enum ChainMode { modeSingle = 0, modeParallel = 1, modeAB = 2 };

//==============================================================================
// Which notes are on, so none is ever left hanging when a plugin is switched off or away.
struct HeldNotes
{
    std::array<std::array<uint8, 128>, 16> velocity {};     // 0 = off
    std::array<int, 16> bend;
    int count = 0;

    HeldNotes()  { clear(); }
    void clear();
    void update (const MidiMessage&);
    void addNoteOffs (MidiBuffer& dest, int pos);           // ...and forgets them
    void addNoteOns  (MidiBuffer& dest, int pos) const;     // with their pitch bend
};

// MIDI on its way through the chains, for one block.
struct MidiBus
{
    MidiBuffer external;        // footswitches, keyboard: every plugin gets it
    MidiBuffer notes;           // made by plugins (guitar-to-MIDI): goes to the synths after them
    MidiBuffer scratch;
    const HeldNotes* upstream = nullptr;    // notes already sounding when a synth is switched on
    const float* mic = nullptr; // the mic line, for plugins with a sidechain input
    int rigClock = tempolink::ownClock;     // who sets the tempo, for StarLooper
    double loopBpm = 0.0, loopBeat = 0.0;   // StarLooper's answer: its clock at the end of this block (0 = no loop)
    uint32 panic = 0;           // changes => synths let go of everything
};

struct Slot
{
    std::unique_ptr<AudioPluginInstance> plugin;
    tempolink::ITempoLink* tempoLink = nullptr; // StarLooper; part of the plugin
    fxloop::IFxLoop* wetLink = nullptr;         // our plugins that can leave the guitar out; part of the plugin
    PluginDescription desc;
    int uid = 0;                                // stays with the plugin when it is moved or saved
    std::atomic<bool> bypassed { false };
    bool inLoop = false;                        // an effect in the FX loop of the plugin before it (see Chain)
    AudioBuffer<float> loopBuf;                 // the sound in our own FX loop

    int numIn = 2, numOut = 2;                  // all channels
    int mainIn = 2;                             // without the sidechain
    bool hearsMic = false;                      // input 2 goes to its sidechain input
    AudioBuffer<float> scratch;
    bool wasActive = false;                     // audio thread only

    bool isSynth = false;                       // adds its sound to the guitar instead of replacing it
    bool makesMidi = false;                     // e.g. The Double
    std::atomic<float> level { 1.0f };          // synths: volume
    float lastLevel = 1.0f;
    HeldNotes heldIn, heldOut;
    MidiBuffer known, added;                    // working space
    uint32 seenPanic = 0;

    float windowScale = 1.0f;                   // for plugins that are too big for the screen
    std::unique_ptr<DocumentWindow> window;     // declared after plugin => destroyed first

    bool hasSidechain() const;
    void configureLayout();
    void prepare (double sampleRate, int blockSize);
    void process (AudioBuffer<float>& stereo, int numSamples, MidiBus&);
};

// Plugins in order. A plugin can have an FX loop: the slots right after it with `inLoop` set. They get
// that plugin's own sound only; the guitar goes around the whole group, and the result is added to it.
struct Chain
{
    std::vector<std::unique_ptr<Slot>> slots;

    int  size() const                           { return (int) slots.size(); }
    int  ownerOf (int index) const;             // of an effect in a loop; any other slot is its own
    int  groupEnd (int index) const;            // first slot after the plugin and its FX loop
    bool hasLoop (int index) const              { return ! slots[(size_t) index]->inLoop && groupEnd (index) > index + 1; }
    bool canHaveLoop (int index) const          { return ! slots[(size_t) index]->inLoop && ! slots[(size_t) index]->makesMidi; }
    bool canMove (int index, int delta) const;
    bool canEnterLoop (int index) const;        // of the plugin before it

    // MIDI mappings keep a slot by number: 0, 1, 2... for the chain, and 1000 x (its plugin + 1) + 0, 1, 2...
    // for effects in a loop. So a new effect in a loop doesn't move everybody else's footswitches.
    int  numberOf (int index) const;
    int  indexOf (int number) const;            // -1 if it isn't there
    static String describeNumber (int number);

    void prepare (double sampleRate, int blockSize);
    void process (AudioBuffer<float>& stereo, int numSamples, MidiBus&);
    void releaseNotes (MidiBuffer& dest, int pos);      // note-offs for what its MIDI makers left on
    int  latency() const;
    void markStale();                           // plugins get reset() before next use
};

struct Preset
{
    String name { "Preset" };
    std::atomic<int>   mode    { modeSingle };
    std::atomic<float> mix     { 0.5f };        // parallel: 0 = only A, 0.5 = both full, 1 = only B
    std::atomic<bool>  bActive { false };       // A/B mode: which chain is heard
    Chain a, b;
    std::vector<std::unique_ptr<StepSequencer>> sequencers;
};

//==============================================================================
struct MidiMapping
{
    enum Target
    {
        presetSelect = 0, presetNext, presetPrev, toggleAB,
        slotBypass, slotParam, masterVolume, inputGain, abMix,
        tapTempo,
        slotLevel,      // synth volume
        seqOnOff,       // index = sequencer of the current preset
        seqRestart,
        micOnOff, micVolume,
        record                  // Keep new targets at the end: saved sessions store the number
    };

    bool isSwitch() const   { return target <= slotBypass || target == tapTempo || (target >= seqOnOff && target <= micOnOff) || target == record; }

    int  cc = -1;
    int  target = slotBypass;
    int  section = secMidA;     // slotBypass / slotParam
    int  index = 0;             // slot index, or preset index for presetSelect
    int  param = 0;             // slotParam
    bool followValue = true;    // switches: true => CC value 0 = off, >0 = on; false => every message toggles

    bool sameTarget (const MidiMapping& o) const
    {
        return target == o.target && section == o.section && index == o.index && param == o.param;
    }

    String describe() const;
};

//==============================================================================
// Averages the last few taps. Returns the new BPM, or -1 if there isn't one yet.
struct TapTempo
{
    double last = -1.0, intervals[4] {};
    int count = 0;

    double tap (double seconds)
    {
        if (last >= 0.0)
        {
            const double d = seconds - last;

            if (d < 0.2)            // faster than 300 BPM: switch bounce, ignore
                return -1.0;

            if (d > 2.0)            // slower than 30 BPM: start a new measurement
                count = 0;
            else
                intervals[count++ % 4] = d;
        }

        last = seconds;

        if (count == 0)
            return -1.0;

        const int k = jmin (count, 4);
        double sum = 0.0;

        for (int i = 0; i < k; ++i)
            sum += intervals[i];

        return 60.0 / (sum / k);
    }
};

// What plugins see when they ask the host for tempo / position.
struct RackPlayHead final : public AudioPlayHead
{
    PositionInfo info;      // written and read on the audio thread only
    Optional<PositionInfo> getPosition() const override   { return info; }
};

//==============================================================================
struct StereoDelay
{
    enum { size = 1 << 15 };
    std::vector<float> buf[2];
    int pos = 0;

    StereoDelay()  { for (auto& b : buf) b.assign ((size_t) size, 0.0f); }
    void process (AudioBuffer<float>& b, int n, int delaySamples);
};

//==============================================================================
// The whole rig. It no longer owns an audio device: the plugin wrapper (inside
// Ableton) or the standalone wrapper hands it audio + MIDI through process().
class Engine : private ChangeListener
{
public:
    Engine();
    ~Engine() override;

    // ---- shared objects (message thread) -----------------------------------
    AudioPluginFormatManager formatManager;
    KnownPluginList          knownPlugins;

    // ---- model: only the message thread changes structure, always under `lock`
    CriticalSection lock;
    Chain inputChain, outputChain, micChain;
    std::vector<std::unique_ptr<Preset>> presets;
    std::vector<MidiMapping> mappings;

    std::atomic<int>   currentPreset { 0 }, pendingPreset { 0 };
    std::atomic<float> inputGainDb { 0.0f }, masterDb { 0.0f };
    // input 2 is a line of its own: it goes through the mic section, never through the guitar chains
    std::atomic<float> micGainDb { 0.0f }, micLevel { 0.0f };
    std::atomic<bool>  micToOutput { false };       // off: only the plugins with a sidechain hear it
    std::atomic<float> inLevel { 0.0f }, outLevel { 0.0f };
    std::atomic<uint32> changeCounter { 0 };
    std::atomic<int>    pendingSteps { 0 };             // next/previous presses waiting for the audio thread
    std::atomic<float> cpuLoad { 0.0f };            // set by the plugin wrapper
    std::atomic<int>   pathLatency { 0 };           // samples, current signal path
    std::atomic<bool>  tempoFromHost { false };     // true inside a DAW that reports a tempo
    std::atomic<bool>  tempoFromLoop { false };     // no DAW, and StarLooper has a loop: we follow it
    bool runningAsPlugin = false;                   // set by the wrapper (false = standalone app)

    // ---- tempo -----------------------------------------------------------------------
    std::atomic<double> bpm { 120.0 };              // current tempo, for display
    std::atomic<double> requestedBpm { -1.0 };      // set by UI / tap, applied by audio thread
    std::atomic<double> beatNow { 0.0 };            // for the beat light

    SessionRecorder recorder;                       // the wrapper's timer calls its service()

    // ---- audio (called by the wrapper) ------------------------------------------
    void prepare (double sampleRate, int maxBlockSize);
    void release();
    void process (AudioBuffer<float>& io, int numInputChannels, int numOutputChannels,
                  MidiBuffer& midi, AudioPlayHead* hostPlayHead);
    double getSampleRate() const    { return sampleRate; }

    // ---- persistence (message thread) ---------------------------------------
    static File dataDir();
    static File legacySessionFile() { return dataDir().getChildFile ("session.xml"); }
    static File knownPluginsFile()  { return dataDir().getChildFile ("known-plugins.xml"); }
    std::unique_ptr<XmlElement> toXml();
    StringArray restore (const XmlElement&);       // returns warnings (e.g. missing plugins)
    bool saveToFile (const File&);
    StringArray loadFromFile (const File&);
    void closeAllPluginWindows();

    // ---- editing (message thread) ---------------------------------------------
    Preset* viewedPreset();
    Chain*  getChain (int section);
    static String sectionName (int section);

    String addPlugin (int section, const PluginDescription&);
    String addToLoop (int section, int ownerIndex, const PluginDescription&);     // adds an effect to its FX loop
    void   setInLoop (int section, int index, bool);    // into the loop of the plugin before it / out of it
    void   removeSlot (int section, int index);         // and its FX loop
    void   moveSlot (int section, int index, int delta);
    void   openEditor (Slot&);
    void   setWindowScale (Slot&, float);
    void   setHearsMic (Slot&, bool);

    void selectPreset (int index);
    void programChangeFromHost (int program);           // how a VST3 host delivers a Program Change
    void stepPreset (int delta);                        // next/previous, wrapping round
    void addPreset (const String& name);
    void duplicatePreset (int index);
    void deletePreset (int index);
    void movePreset (int index, int delta);
    void renamePreset (int index, const String& name);

    // ---- step sequencers of the preset on screen --------------------------------
    std::vector<std::unique_ptr<StepSequencer>>* sequencers();
    void addSequencer();
    void removeSequencer (int index);
    bool addSeqTarget (int index, int section, int slotUid, int param);
    void removeSeqTarget (int index, int target);
    Slot* findSlot (int section, int uid, int presetIndex);
    Slot* findSlot (int section, int uid)       { return findSlot (section, uid, pendingPreset.load()); }

    // ---- MIDI learn -------------------------------------------------------------
    void beginLearn (const MidiMapping& templateMapping);
    void cancelLearn();
    bool isLearning() const     { return learnActive.load(); }
    bool pollLearn();           // call from a UI timer; true when a mapping was added
    void removeMapping (int index);
    String lastMidiText() const;

private:
    void changeListenerCallback (ChangeBroadcaster*) override;   // known plugin list changed
    void forEachChain (const std::function<void (Chain&)>&);
    void processChunk (const float* const* in, int numIn, float* const* out, int numOut, int offset, int n);
    void processMiddle (Preset&, AudioBuffer<float>& main, int n);
    bool handleMidiOnAudioThread (const MidiMessage&);   // true = GuitaRack used it
    void applyMapping (const MidiMapping&, int value);
    void runSequencers (int presetIndex, double beat);
    void rest (SeqTarget&, int presetIndex);             // puts the knob back where it was
    void restAll (int presetIndex);
    void forgetMissingTargets();
    Chain* chainFor (int section, int presetIndex);

    std::unique_ptr<XmlElement> chainToXml (const Chain&, const String& tag);
    void chainFromXml (Chain&, const XmlElement*, StringArray& warnings);
    std::unique_ptr<XmlElement> presetToXml (const Preset&);
    std::unique_ptr<Preset> presetFromXml (const XmlElement&, StringArray& warnings);
    std::unique_ptr<Slot> createSlot (const PluginDescription&, String& error);

    // DAW playing > StarLooper's loop > our own clock (BPM box, taps)
    void updateTempo (int64 blockStart, int offset, int numSamples);
    int  currentLatency (const Preset&) const;

    RackPlayHead playHead;
    TapTempo midiTapper;
    double internalBpm = 120.0, internalBeat = 0.0, audioTimeSec = 0.0;
    int64 samplePos = 0;
    double hostBpm = -1.0, hostBeat = 0.0;
    bool hostBeatValid = false;

    double sampleRate = 48000.0;
    int    blockSize  = 512;
    std::atomic<bool> prepared { false };

    // audio-thread state
    AudioBuffer<float> mainBuf, sideBuf, micBuf, micLine;       // micBuf: mono, what the sidechains get
    float lastMicGain = 1.0f, lastMicOut = 0.0f;
    MidiBuffer forwardMidi;                     // MIDI GuitaRack doesn't use goes on to the hosted plugins
    MidiBus bus;
    MidiBuffer notesFromInput, notesBefore, notesB;             // parallel chains: both start from the same notes
    HeldNotes inputNotes;                       // made in the input section and still sounding
    std::atomic<uint32> panicCount { 0 };
    uint32 seenPanic = 0;
    int lastChainMode = modeSingle;
    StereoDelay delayA, delayB;
    float lastInGain = 1.0f, lastMaster = 1.0f, lastGA = 1.0f, lastGB = 1.0f;
    bool  activeB = false, fadeInNext = false;

    // learn
    std::atomic<bool> learnActive { false };
    std::atomic<int>  learnedCC { -1 };
    std::atomic<int>  lastMidi { -1 };      // (type << 16) | (number << 8) | value
    MidiMapping learnTemplate;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Engine)
};

} // namespace rack
