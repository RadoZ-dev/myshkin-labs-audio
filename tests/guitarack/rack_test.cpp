#include <juce_audio_utils/juce_audio_utils.h>
#include <memory>
#include <functional>
#define private public
#include "Engine.h"
#include "MainComponent.h"
#undef private
#include "../the-double/pluck.h"
using namespace juce; using namespace rack;

struct GainPlug : AudioPluginInstance {
    float g; String nm; double seenBpm = 0, seenPpq = -1;
    GainPlug (float gain, int latency = 0, bool monoIn = false, String n = "Gain")
      : AudioPluginInstance (BusesProperties().withInput ("in", monoIn ? AudioChannelSet::mono() : AudioChannelSet::stereo())
                                               .withOutput ("out", AudioChannelSet::stereo())), g (gain), nm (n) { setLatencySamples (latency); }
    const String getName() const override { return nm; }
    void prepareToPlay (double, int) override {} void releaseResources() override {}
    std::vector<std::pair<int,int>> got;   // (sample position, CC number or 1000+PC or 2000+note)
    void processBlock (AudioBuffer<float>& b, MidiBuffer& mb) override {
        for (const auto meta : mb) { auto m = meta.getMessage(); got.push_back ({ meta.samplePosition,
            m.isController() ? m.getControllerNumber() : m.isProgramChange() ? 1000 + m.getProgramChangeNumber() : 2000 + m.getNoteNumber() }); }
        mb.clear();   // a plugin may eat the buffer: the next one must still get its copy
        if (auto* ph = getPlayHead()) if (auto p = ph->getPosition()) { seenBpm = p->getBpm().orFallback (0.0); seenPpq = p->getPpqPosition().orFallback (-1.0); }
        if (getTotalNumInputChannels() == 1) b.copyFrom (1, 0, b, 0, 0, b.getNumSamples());
        b.applyGain (g); }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; } bool producesMidi() const override { return false; }
    AudioProcessorEditor* createEditor() override { return nullptr; } bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {} const String getProgramName (int) override { return {}; }
    void changeProgramName (int, const String&) override {}
    void getStateInformation (MemoryBlock&) override {} void setStateInformation (const void*, int) override {}
    void fillInPluginDescription (PluginDescription& d) const override { d.name = nm; }
    bool isBusesLayoutSupported (const BusesLayout&) const override { return true; }
};

// A minimal synth: outputs a constant 1.0 while any note is on, so hanging notes are easy to see.
struct SynthPlug : AudioPluginInstance {
    int down = 0, ons = 0, lastNote = -1, lastBend = 8192; bool gotFootswitch = false;
    SynthPlug() : AudioPluginInstance (BusesProperties().withOutput ("out", AudioChannelSet::stereo())) {}
    const String getName() const override { return "Synth"; }
    void prepareToPlay (double, int) override {} void releaseResources() override {}
    void processBlock (AudioBuffer<float>& b, MidiBuffer& mb) override {
        for (const auto e : mb) { auto m = e.getMessage(); if (m.isNoteOn()) { ++down; ++ons; lastNote = m.getNoteNumber(); } else if (m.isNoteOff()) --down;
            else if (m.isPitchWheel()) lastBend = m.getPitchWheelValue(); }
        for (int c = 0; c < b.getNumChannels(); ++c) FloatVectorOperations::fill (b.getWritePointer (c), down > 0 ? 1.0f : 0.0f, b.getNumSamples()); }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return true; } bool producesMidi() const override { return false; }
    AudioProcessorEditor* createEditor() override { return nullptr; } bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {} const String getProgramName (int) override { return {}; }
    void changeProgramName (int, const String&) override {}
    void getStateInformation (MemoryBlock&) override {} void setStateInformation (const void*, int) override {}
    void fillInPluginDescription (PluginDescription& d) const override { d.name = "Synth"; d.isInstrument = true; }
};

struct FakeHost : AudioPlayHead {
    double bpm = 97.0, ppq = 8.0; bool playing = true;
    Optional<PositionInfo> getPosition() const override {
        PositionInfo i; i.setBpm (bpm); i.setPpqPosition (ppq); i.setIsPlaying (playing); return i; }
};

struct KnobPlug final : public GainPlug     // a gain with a real parameter
{
    struct Knob final : HostedParameter {
        std::atomic<float> v { 0.7f }; float get() const { return v.load(); }
        float getValue() const override { return v.load(); } void setValue (float x) override { v = x; } float getDefaultValue() const override { return 0.7f; }
        String getName (int) const override { return "Knob"; } String getLabel() const override { return {}; } float getValueForText (const String& t) const override { return t.getFloatValue(); }
        String getParameterID() const override { return "k"; } };
    Knob* k;
    KnobPlug() : GainPlug (1.0f)  { auto p = std::make_unique<Knob>(); k = p.get(); addHostedParameter (std::move (p)); }
    void processBlock (AudioBuffer<float>& b, MidiBuffer& m) override { g = k->get(); GainPlug::processBlock (b, m); }
};

struct WindowPlug final : public GainPlug   // like many synths: says its real size only when it's already on the screen
{
    static inline int w = 900, h = 600; static inline bool canResize = false, canScale = false;
    struct Ed final : AudioProcessorEditor, Timer { Ed (AudioProcessor& p) : AudioProcessorEditor (p) { setSize (300, 200); setResizable (canResize, false); startTimer (30); } void timerCallback() override { stopTimer(); setSize (w, h); }
        void setScaleFactor (float s) override { if (canScale) setSize ((int) (w * s), (int) (h * s)); } };
    WindowPlug() : GainPlug (1.0f) {}
    bool hasEditor() const override { return true; } AudioProcessorEditor* createEditor() override { return new Ed (*this); }
};

static int fails = 0;
#define CHECK(c) do { if (! (c)) { ++fails; std::cout << "FAIL line " << __LINE__ << ": " #c "\n"; } } while (0)
static bool near (float a, float b) { return std::abs (a - b) < 1e-3f; }

static Engine* gE = nullptr;
static GainPlug* add (Chain& c, float g, int lat = 0, bool mono = false, String n = "Gain") {
    auto s = std::make_unique<Slot>(); auto* p = new GainPlug (g, lat, mono, n);
    s->plugin.reset (p); s->plugin->setPlayHead (&gE->playHead); s->desc.name = n;
    s->prepare (48000.0, 64); c.slots.push_back (std::move (s)); return p; }

int main()
{
    ScopedJuceInitialiser_GUI init;
    Engine e; gE = &e;
    e.prepare (48000.0, 64);
    add (e.inputChain, 2.0f, 0, false, "Tube Screamer");
    add (e.presets[0]->a, 3.0f, 0, false, "Efx MOTIONS");
    add (e.presets[0]->b, 5.0f, 10, false, "Valhalla Delay");
    e.addPreset ("Lead"); add (e.presets[1]->a, 0.5f, 0, true, "Whammy");
    auto* outPlug = add (e.outputChain, 10.0f, 0, false, "Archetype: Cory Wong");
    e.selectPreset (0);

    AudioBuffer<float> io (2, 200); MidiBuffer midi;
    auto run = [&] (AudioPlayHead* host = nullptr, int numIn = 1) {
        for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 200; ++i) io.setSample (ch, i, ch == 0 ? 1.0f : 0.25f);
        e.process (io, numIn, 2, midi, host); midi.clear(); };
    auto L = [&] { return io.getSample (0, 199); }; auto R = [&] { return io.getSample (1, 199); };

    run(); run();
    CHECK (near (L(), 60.0f) && near (R(), 60.0f));                      // mono guitar -> both sides, chunked 200 > 64
    run (nullptr, 2); run (nullptr, 2); CHECK (near (L(), 60.0f) && near (R(), 60.0f) && near (e.micLevel.load(), 0.25f));      // the mic on input 2 stays out of it
    e.micToOutput = true; run (nullptr, 2); run (nullptr, 2); CHECK (near (L(), 60.25f) && near (R(), 60.25f));      // ...and is added after all the effects
    e.micGainDb = 6.0206f; run (nullptr, 2); run (nullptr, 2); CHECK (near (L(), 60.5f)); e.micGainDb = 0.0f;
    run (nullptr, 1); run (nullptr, 1); CHECK (near (L(), 60.0f)); e.micToOutput = false; run (nullptr, 2);

    e.presets[0]->mode = modeParallel; run(); run(); CHECK (near (L(), 160.0f));
    CHECK (e.pathLatency.load() == 10);                                  // reported plugin latency
    e.presets[0]->mode = modeAB; run(); run(); CHECK (near (L(), 60.0f));

    // footswitch via MIDI coming from the DAW buffer
    MidiMapping m; m.target = MidiMapping::toggleAB; m.followValue = true; e.beginLearn (m);
    midi.addEvent (MidiMessage::controllerEvent (1, 20, 64), 0); run(); CHECK (e.pollLearn());
    midi.addEvent (MidiMessage::controllerEvent (1, 20, 64), 0); run(); run(); CHECK (near (L(), 100.0f));
    midi.addEvent (MidiMessage::programChange (1, 1), 5); run(); run();
    CHECK (e.currentPreset.load() == 1 && near (L(), 10.0f));
    midi.addEvent (MidiMessage::programChange (1, 9), 0); run(); CHECK (e.currentPreset.load() == 1);

    // tempo from the DAW
    FakeHost host; run (&host); run (&host);
    CHECK (e.tempoFromHost.load() && std::abs (e.bpm.load() - 97.0) < 1e-9);
    CHECK (std::abs (outPlug->seenBpm - 97.0) < 1e-9 && outPlug->seenPpq >= 8.0);
    e.requestedBpm = 140.0; run (&host); CHECK (std::abs (e.bpm.load() - 97.0) < 1e-9);   // UI can't override the DAW
    host.playing = false; const double b0 = e.beatNow.load();
    for (int i = 0; i < 240; ++i) run (&host);                           // DAW stopped: free-run at 97 BPM for 1 s
    CHECK (std::abs ((e.beatNow.load() - b0) - 97.0 / 60.0) < 0.03);
    run (nullptr); CHECK (! e.tempoFromHost.load());                     // standalone: own clock again

    // save / restore (fake plugins can't be re-created from disk -> warnings, rest restored)
    e.renamePreset (1, "Lead solo");
    auto xml = e.toXml();
    Engine e2; e2.prepare (48000.0, 64);
    auto warnings = e2.restore (*xml);
    CHECK (e2.presets.size() == 2 && e2.presets[1]->name == "Lead solo");
    CHECK (e2.mappings.size() == 1 && e2.mappings[0].cc == 20);
    CHECK (e2.currentPreset.load() == 1 && e2.presets[0]->mode.load() == modeAB);
    CHECK (warnings.size() == 5);
    std::cout << "restore warnings: " << warnings.size() << " (expected: fake test plugins)\n";
    io.clear(); e2.process (io, 1, 2, midi, nullptr);                    // restored engine processes fine

    // ---- render the UI with plugins loaded ------------------------------------------------
    e.selectPreset (0); e.presets[0]->mode = modeParallel;
    e.inputChain.slots[0]->bypassed = false;
    add (e.inputChain, 1.0f, 0, false, "Compressor")->g = 1.0f;
    e.inputChain.slots[1]->bypassed = true;
    {
        SharedResourcePointer<brand::LookAndFeel> lnf;
        MainComponent mc (e);
        mc.setLookAndFeel (&lnf.get());
        mc.setSize (1240, 760);
        mc.timerCallback(); mc.timerCallback();
        auto img = mc.createComponentSnapshot (mc.getLocalBounds());
        File::getSpecialLocation (File::tempDirectory).getChildFile ("ui.png").deleteFile();
        FileOutputStream os (File::getSpecialLocation (File::tempDirectory).getChildFile ("ui.png")); PNGImageFormat().writeImageToStream (img, os);
        mc.setLookAndFeel (nullptr);
    }
    // ---- MIDI is passed on to hosted plugins (e.g. StarLooper's MIDI learn) ----
    {
        e.selectPreset (0); e.presets[0]->mode = modeAB; run(); run();
        auto* first = dynamic_cast<GainPlug*> (e.inputChain.slots[0]->plugin.get());
        first->got.clear(); outPlug->got.clear();
        midi.addEvent (MidiMessage::controllerEvent (1, 64, 127), 70);   // not mapped in GuitaRack, 2nd chunk
        midi.addEvent (MidiMessage::controllerEvent (1, 20, 0), 10);     // mapped (A/B): GuitaRack keeps it
        midi.addEvent (MidiMessage::programChange (1, 9), 20);           // no preset 10: passed on
        midi.addEvent (MidiMessage::noteOn (1, 60, 0.5f), 150);
        run();
        auto has = [] (GainPlug* p, int what, int pos) { for (auto& g : p->got) if (g.second == what && g.first == pos) return true; return false; };
        CHECK (has (outPlug, 64, 70 - 64));            // right chunk, right offset
        CHECK (has (outPlug, 1009, 20));
        CHECK (has (outPlug, 2060, 150 - 128));
        CHECK (! has (outPlug, 20, 10));               // GuitaRack's own footswitch isn't duplicated
        CHECK (has (first, 64, 70 - 64));              // every plugin gets its own copy
        CHECK (outPlug->got.size() == 3);
        midi.addEvent (MidiMessage::programChange (1, 1), 0); run(); run();
        CHECK (e.currentPreset.load() == 1);           // PCs for existing presets still switch GuitaRack
        CHECK (outPlug->got.size() == 3);
        std::cout << "MIDI pass-through checked\n";
    }
    // ---- the real StarLooper VST3 inside GuitaRack: MIDI learn ----
    {
        VST3PluginFormat fmt; OwnedArray<PluginDescription> found;
        fmt.findAllTypesForFile (found, STARLOOPER_VST3);
        CHECK (found.size() == 1);
        if (found.size() == 1)
        {
            String err;
            auto inst = fmt.createInstanceFromDescription (*found[0], 48000.0, 64, err);
            CHECK (inst != nullptr);
            auto* sl = inst.get();
            auto slot = std::make_unique<Slot>(); slot->plugin = std::move (inst); slot->plugin->setPlayHead (&e.playHead);
            slot->desc = *found[0]; slot->prepare (48000.0, 64);
            e.outputChain.slots.push_back (std::move (slot));
            run();
            // the learn state isn't reachable through VST3, so drive it the way a user would: via the editor's right-click would call learn();
            // here we check the end result through the footswitch behaviour: map loop 1 REC/PLAY by sending its state
            MemoryBlock mb; sl->getStateInformation (mb);
            auto xml = AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
            CHECK (xml != nullptr);
            if (xml != nullptr)
            {
                // the VST3 host keeps the plugin's own state base64-encoded inside <IComponent>
                auto* comp = xml->getChildByName ("IComponent");
                CHECK (comp != nullptr);
                MemoryBlock inner; inner.fromBase64Encoding (comp->getAllSubText());
                auto pluginXml = AudioProcessor::getXmlFromBinary (inner.getData(), (int) inner.getSize());
                CHECK (pluginXml != nullptr);
                const int used = 8 + (int) ByteOrder::littleEndianInt (addBytesToPointer (inner.getData(), 4));
                pluginXml->setAttribute ("midiMap", "65601 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1");   // CC 65 ch1 -> loop 1 REC/PLAY
                MemoryBlock rebuilt; AudioProcessor::copyXmlToBinary (*pluginXml, rebuilt);
                rebuilt.append (addBytesToPointer (inner.getData(), used), inner.getSize() - (size_t) used);
                comp->deleteAllTextElements(); comp->addTextElement (rebuilt.toBase64Encoding());
                MemoryBlock nb; AudioProcessor::copyXmlToBinary (*xml, nb);
                sl->setStateInformation (nb.getData(), (int) nb.getSize());
            }
            for (int i = 0; i < 10; ++i) run();
            for (auto* p : sl->getParameters())
            {
                if (p->getName (64) == "Dry through") p->setValueNotifyingHost (0.0f);
                if (p->getName (64) == "Tempo") p->setValueNotifyingHost (1.0f);     // first loop sets it
            }
            for (int i = 0; i < 10; ++i) run();
            const float silentBefore = io.getMagnitude (0, 200);
            midi.addEvent (MidiMessage::controllerEvent (1, 65, 127), 3); run();         // switch: REC
            for (int i = 0; i < 300; ++i) run();                                          // ~1.25 s of guitar
            midi.addEvent (MidiMessage::controllerEvent (1, 65, 0), 3); run();           // switch again: PLAY
            float peak = 0; for (int i = 0; i < 100; ++i) { run(); peak = std::max (peak, io.getMagnitude (0, 200)); }
            CHECK (silentBefore < 1e-6f);
            CHECK (peak > 1.0f);
            std::cout << "StarLooper inside GuitaRack: silent before " << silentBefore << ", loop playing back at peak " << peak << "\n";
        }
    }
    // ---- the real The Double VST3 turns guitar into notes for synths further down the chain ----
    {
        Engine g; g.prepare (48000.0, 64);
        VST3PluginFormat fmt; OwnedArray<PluginDescription> found; fmt.findAllTypesForFile (found, THEDOUBLE_VST3);
        CHECK (found.size() == 1 && ! found[0]->isInstrument);
        String err;
        auto addDouble = [&] (Chain& c) { auto s = std::make_unique<Slot>(); s->plugin = fmt.createInstanceFromDescription (*found[0], 48000.0, 64, err); CHECK (s->plugin != nullptr);
            s->desc = *found[0]; s->configureLayout(); s->prepare (48000.0, 64);
            for (auto* q : s->plugin->getParameters()) if (q->getName (64) == "Guitar") q->setValueNotifyingHost (0.0f);      // synths only
            auto* r = s.get(); c.slots.push_back (std::move (s)); return r; };
        auto addSynth = [&] (Chain& c) { auto s = std::make_unique<Slot>(); auto* p = new SynthPlug(); s->plugin.reset (p); s->desc.isInstrument = true; s->prepare (48000.0, 64); c.slots.push_back (std::move (s)); return p; };
        auto addFx = [&] (Chain& c) { auto s = std::make_unique<Slot>(); auto* p = new GainPlug (1.0f); s->plugin.reset (p); s->prepare (48000.0, 64); c.slots.push_back (std::move (s)); return p; };

        auto* conv = addDouble (g.inputChain);
        CHECK (conv->makesMidi && ! conv->isSynth);
        auto* fx = addFx (g.inputChain);
        g.addPreset ("Two"); g.addPreset ("No synth");
        auto* s1 = addSynth (g.presets[0]->a); auto* s2 = addSynth (g.presets[1]->a);
        CHECK (g.presets[0]->a.slots[0]->isSynth);
        auto* sOut = addSynth (g.outputChain);
        g.selectPreset (0);

        AudioBuffer<float> b (2, 200); MidiBuffer m; float last = 0;
        auto play = [&] (const std::vector<float>& x) { for (size_t i = 0; i + 200 <= x.size(); i += 200) { b.clear(); b.copyFrom (0, 0, x.data() + i, 200); g.process (b, 1, 2, m, nullptr); m.clear(); } last = b.getSample (0, 199); };
        auto rest = [&] (double s) { play (std::vector<float> ((size_t) (s * 48000))); };

        play (pluck (52, 0.3));
        CHECK (s1->down == 1 && s1->lastNote == 52 && sOut->down == 1);        // preset synth and output synth both play
        CHECK (s2->ons == 0 && fx->got.empty());                               // other presets silent; effects don't see the notes
        CHECK (near (last, 2.0f));                                             // two synths added together
        g.presets[0]->a.slots[0]->level = 0.5f; play (pluck (52, 0.05)); CHECK (near (last, 1.5f)); g.presets[0]->a.slots[0]->level = 1.0f;
        rest (0.3); CHECK (s1->down == 0 && sOut->down == 0 && near (last, 0.0f));

        {
            SharedResourcePointer<brand::LookAndFeel> look; MainComponent ui (g); ui.setLookAndFeel (&look.get()); ui.setSize (1240, 600); ui.timerCallback();
            auto img = ui.createComponentSnapshot (ui.getLocalBounds(), true, 1.0f);
            ui.setLookAndFeel (nullptr);
            const auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("guitarack-synth.png"); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (img, os);
        }

        // change preset in the middle of a note: the new synth joins in, nothing hangs
        play (pluck (55, 0.3)); const int onsOut = sOut->ons; g.selectPreset (1);
        { auto x = pluck (55, 0.9); play ({ x.begin() + 14400, x.begin() + 24000 }); }
        CHECK (s2->down == 1 && s2->lastNote == 55 && sOut->down == 1 && sOut->ons - onsOut <= 1);
        rest (0.4); CHECK (s2->down == 0 && sOut->down == 0);
        g.selectPreset (0); rest (0.1); CHECK (s1->down == 0);                 // the old one was told to let go
        play (pluck (57, 0.3)); CHECK (s1->down == 1); rest (0.3); CHECK (s1->down == 0);

        // bends arrive too (VST3 out of the converter, through the rack)
        { auto x = pluck (59, 1.2); std::vector<float> y; double pos = 0; for (int i = 0; i < 40000; ++i) { const int k = (int) pos; y.push_back (x[(size_t) k] + (float) (pos - k) * (x[(size_t) k + 1] - x[(size_t) k])); pos += std::pow (2.0, jlimit (0.0, 1.0, (i - 16000) / 9000.0) / 12.0); }
          play (y); CHECK (std::abs (s1->lastBend - 12288) < 400); std::cout << "one-semitone bend at the synth: " << s1->lastBend << " (12288 = exactly)\n"; rest (0.3); }

        // converter switched off / removed in the middle of a note
        play (pluck (52, 0.3)); CHECK (s1->down == 1); conv->bypassed = true; rest (0.05); CHECK (s1->down == 0 && sOut->down == 0); conv->bypassed = false;
        rest (0.2); play (pluck (52, 0.3)); CHECK (s1->down == 1);
        auto xml = g.toXml(); CHECK (xml->toString().contains ("level="));
        g.removeSlot (secInput, 0); rest (0.05); CHECK (s1->down == 0 && sOut->down == 0);

        // converter inside a preset, synth in the output section: switching away ends the note
        g.outputChain.slots.clear(); auto* so = addSynth (g.outputChain); addDouble (g.presets[2]->a);
        g.selectPreset (2); rest (0.1); play (pluck (52, 0.3)); CHECK (so->down == 1);
        g.selectPreset (0); rest (0.1); CHECK (so->down == 0);

        // parallel chains: converter in A feeds the output synth once, B hears the input section's notes only
        g.presets[2]->mode = modeParallel; auto* sb = addSynth (g.presets[2]->b); g.selectPreset (2); rest (0.1); const int before = so->ons;
        play (pluck (52, 0.3)); CHECK (so->ons == before + 1 && sb->ons == 0); rest (0.4); CHECK (so->down == 0);
        std::cout << "guitar -> The Double -> synths inside GuitaRack checked\n";
    }
    // ---- the mic on input 2 reaches the plugins that listen to it, and nothing else ----
    for (const char* path : { INQUISITOR_VST3, STARLOOPER_VST3 })
    {
        Engine g; g.prepare (48000.0, 64); gE = &g; VST3PluginFormat fmt; OwnedArray<PluginDescription> found; fmt.findAllTypesForFile (found, path); CHECK (found.size() == 1);
        const auto err = g.addPlugin (secOutput, *found[0]); CHECK (err.isEmpty()); if (err.isNotEmpty()) { std::cout << err << "\n"; continue; }
        auto& s = *g.outputChain.slots[0]; CHECK (s.hasSidechain() && s.hearsMic && s.mainIn == 2 && s.numIn == 4);
        auto set = [&] (const String& n, float v) { bool ok = false; for (auto* q : s.plugin->getParameters()) if (q->getName (64) == n) { q->setValueNotifyingHost (v); ok = true; } CHECK (ok); };
        AudioBuffer<float> b (2, 256); MidiBuffer m; int64 t = 0; float peak = 0;
        auto play = [&] (int blocks, bool guitar, bool mic) { peak = 0; for (int k = 0; k < blocks; ++k) { for (int i = 0; i < 256; ++i, ++t) { const double x = (double) t / 48000; float saw = 0, voice = 0; for (int h = 1; h < 40; ++h) { saw += (float) std::sin (2 * M_PI * 110 * h * x) / (float) h; voice += (float) std::sin (2 * M_PI * 150 * h * x) / (float) h; } b.setSample (0, i, guitar ? 0.2f * saw : 0.0f); b.setSample (1, i, mic ? 0.15f * voice : 0.0f); } g.process (b, 2, 2, m, nullptr); m.clear(); if (k > blocks / 2) peak = std::max (peak, b.getMagnitude (0, 0, 256)); } };
        if (String (path) == String (INQUISITOR_VST3))
        {
            play (100, true, false); CHECK (peak < 1e-3f); play (100, true, true); const float speaks = peak; CHECK (speaks > 0.05f);
            g.setHearsMic (s, false); CHECK (s.numIn == 2);
            g.setHearsMic (s, true); play (100, true, true); CHECK (peak > 0.05f);
            Engine h; h.prepare (48000.0, 64); auto xml = g.toXml(); g.setHearsMic (s, false); auto off = g.toXml(); h.restore (*xml); CHECK (h.outputChain.slots[0]->hearsMic); h.restore (*off); CHECK (! h.outputChain.slots[0]->hearsMic && h.outputChain.slots[0]->numIn == 2);
            std::cout << "The Grand Inquisitor inside GuitaRack hears the mic: peak " << speaks << "\n";
        }
        else
        {
            // loop only the mic, while the guitar plays too
            AudioProcessorParameter *in = nullptr, *rec = nullptr;
            for (auto* q : s.plugin->getParameters()) { const auto n = q->getName (64); if (in == nullptr && n.containsIgnoreCase ("input")) in = q; if (rec == nullptr && n.containsIgnoreCase ("rec") && n.containsIgnoreCase ("footswitch")) rec = q; }
            CHECK (in != nullptr && rec != nullptr); if (in == nullptr || rec == nullptr) continue;
            CHECK (in->getText (1.0f, 40).containsIgnoreCase ("side")); in->setValueNotifyingHost (1.0f); set ("Dry through", 0.0f); set ("Tempo", 1.0f); play (4, true, true);
            rec->setValueNotifyingHost (1.0f); play (200, true, true); CHECK (peak < 1e-3f); rec->setValueNotifyingHost (0.0f); play (4, false, false); std::vector<float> x; for (int k = 0; k < 100; ++k) { play (1, false, false); for (int i = 0; i < 256; ++i) x.push_back (b.getSample (0, i)); }
            auto level = [&] (double f) { double c = 0, d = 0; for (size_t i = 0; i < 24000; ++i) { c += x[i] * std::cos (2 * M_PI * f * (double) i / 48000); d += x[i] * std::sin (2 * M_PI * f * (double) i / 48000); } return std::sqrt (c * c + d * d) / 12000; };
            CHECK (level (150) > 0.05 && level (110) < 0.02 * level (150)); std::cout << "StarLooper inside GuitaRack loops the mic alone: voice " << level (150) << ", guitar " << level (110) << "\n";
        }
    }
    // ---- the mic line: a tape speaks through the vocoder, the guitar stays out of it ----
    {
        const auto wav = File::getSpecialLocation (File::tempDirectory).getChildFile ("rack-tape.wav"); wav.deleteFile();
        { AudioBuffer<float> v (1, 48000); for (int i = 0; i < 48000; ++i) { float s = 0; for (int h = 1; h < 40; ++h) s += (float) std::sin (2 * M_PI * 150 * h * i / 48000.0) / (float) h; v.setSample (0, i, 0.2f * s); }
          std::unique_ptr<OutputStream> os = wav.createOutputStream(); auto w = WavAudioFormat().createWriterFor (os, AudioFormatWriterOptions().withSampleRate (48000).withNumChannels (1).withBitsPerSample (24)); w->writeFromAudioSampleBuffer (v, 0, 48000); }
        Engine g; g.prepare (48000.0, 128); gE = &g; VST3PluginFormat fmt; OwnedArray<PluginDescription> thumb, inq; fmt.findAllTypesForFile (thumb, THUMBELINA_VST3); fmt.findAllTypesForFile (inq, INQUISITOR_VST3); CHECK (thumb.size() == 1 && inq.size() == 1);
        AudioBuffer<float> b (2, 256); MidiBuffer m; int64 t = 0; float peak = 0; const auto wait = [] (int ms) { MessageManager::getInstance()->runDispatchLoopUntil (ms); };
        auto play = [&] (Engine& e, int blocks, bool guitar, float mic) { peak = 0; for (int k = 0; k < blocks; ++k) { for (int i = 0; i < 256; ++i, ++t) { float saw = 0; for (int h = 1; h < 40; ++h) saw += (float) std::sin (2 * M_PI * 110 * h * (double) t / 48000) / (float) h; b.setSample (0, i, guitar ? 0.2f * saw : 0.0f); b.setSample (1, i, mic * (float) std::sin (2 * M_PI * 500 * (double) t / 48000)); } e.process (b, 2, 2, m, nullptr); m.clear(); if (k > blocks / 2) peak = std::max (peak, b.getMagnitude (0, 0, 256)); } };
        auto param = [] (Slot& s, const String& n) -> AudioProcessorParameter* { for (auto* q : s.plugin->getParameters()) if (q->getName (64) == n) return q; return nullptr; };

        play (g, 20, false, 0.3f); CHECK (peak == 0.0f); g.micToOutput = true; play (g, 20, false, 0.3f); CHECK (std::abs (peak - 0.3f) < 0.001f); g.micToOutput = false; play (g, 4, false, 0.0f);     // an empty section changes nothing
        CHECK (g.addPlugin (secMic, *thumb[0]).isEmpty() && g.addPlugin (secOutput, *inq[0]).isEmpty() && g.micChain.size() == 1 && g.getChain (secMic) == &g.micChain); auto& tape = *g.micChain.slots[0];
        {   // put a tape in, the way a saved rig does
            MemoryBlock mb, inner, x, whole; tape.plugin->getStateInformation (mb); auto outer = AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize()); auto* c = outer->getChildByName ("IComponent"); inner.fromBase64Encoding (c->getAllSubText());
            auto s = AudioProcessor::getXmlFromBinary (inner.getData(), (int) inner.getSize()); s->setAttribute ("tapes", "<Tapes><T path=\"" + wav.getFullPathName() + "\" start=\"0\" end=\"1\"/></Tapes>");
            const auto used = 8 + (size_t) ByteOrder::littleEndianInt (addBytesToPointer (inner.getData(), 4)); AudioProcessor::copyXmlToBinary (*s, x); x.append (addBytesToPointer (inner.getData(), used), inner.getSize() - used);
            c->deleteAllTextElements(); c->addTextElement (x.toBase64Encoding()); AudioProcessor::copyXmlToBinary (*outer, whole); tape.plugin->setStateInformation (whole.getData(), (int) whole.getSize()); wait (400);
        }
        play (g, 100, true, 0.0f); CHECK (peak < 1e-3f);                                                                        // no tape running, no mic: the vocoder has nothing to say
        CHECK (param (tape, "Play") != nullptr); param (tape, "Play")->setValueNotifyingHost (1.0f); wait (100); play (g, 150, true, 0.0f); const float speaks = peak; CHECK (speaks > 0.05f);
        play (g, 100, false, 0.0f); play (g, 60, false, 0.0f); CHECK (peak < 1e-3f);                                             // tape without guitar: not heard by itself
        g.outputChain.slots[0]->bypassed = true; play (g, 20, false, 0.0f); CHECK (peak < 1e-6f); g.micToOutput = true; play (g, 40, false, 0.0f); CHECK (peak > 0.2f);      // "Mic out": now it is
        param (tape, "Tape")->setValueNotifyingHost (0.0f); wait (50); play (g, 60, false, 0.3f); CHECK (std::abs (peak - 0.3f) < 0.01f);                                       // the mic goes on through the player
        param (tape, "Input")->setValueNotifyingHost (0.0f); wait (50); play (g, 60, false, 0.3f); CHECK (peak < 1e-3f);                                                       // INPUT down: only the tape
        param (tape, "Tape")->setValueNotifyingHost (0.6667f); param (tape, "Input")->setValueNotifyingHost (0.6667f); g.micToOutput = false; g.outputChain.slots[0]->bypassed = false; wait (50);

        // footswitch from the MIDI map, a sequencer, presets, and saving
        MidiMapping mm; mm.section = secMic; mm.index = 0; mm.cc = 50; mm.target = MidiMapping::slotBypass; g.mappings.push_back (mm); m.addEvent (MidiMessage::controllerEvent (1, 50, 0), 0); play (g, 1, false, 0); CHECK (tape.bypassed.load()); m.addEvent (MidiMessage::controllerEvent (1, 50, 127), 0); play (g, 1, false, 0); CHECK (! tape.bypassed.load());
        CHECK (mm.describe().contains ("Mic & tape")); g.addSequencer(); CHECK (g.addSeqTarget (0, secMic, tape.uid, param (tape, "Tape speed")->getParameterIndex())); g.removeSequencer (0);
        g.addPreset ("Other"); g.selectPreset (1); play (g, 100, true, 0.0f); play (g, 60, true, 0.0f); CHECK (peak > 0.05f);     // presets don't stop the tape
        auto xml = g.toXml(); Engine h; h.prepare (48000.0, 128); gE = &h; const auto warn = h.restore (*xml); CHECK (warn.isEmpty() && h.micChain.size() == 1 && h.outputChain.size() == 1); wait (400);
        play (h, 100, true, 0.0f); CHECK (peak < 1e-3f); param (*h.micChain.slots[0], "Play")->setValueNotifyingHost (1.0f); wait (100); play (h, 150, true, 0.0f); CHECK (peak > 0.05f);      // comes back with its tape in, and waits for PLAY
        xml->deleteAllChildElementsWithTagName ("Mic"); CHECK (h.restore (*xml).isEmpty() && h.micChain.size() == 0);           // a rig from before 0.12
        g.removeSlot (secMic, 0); CHECK (g.micChain.size() == 0); gE = &g; play (g, 100, true, 0.0f); CHECK (peak < 1e-3f);
        std::cout << "a tape on the mic line speaks through The Grand Inquisitor: peak " << speaks << "\n";

        CHECK (g.addPlugin (secMic, *thumb[0]).isEmpty()); SharedResourcePointer<brand::LookAndFeel> look; MainComponent ui (g); ui.setLookAndFeel (&look.get()); ui.setSize (1240, 760); ui.timerCallback(); CHECK (ui.micView.isVisible() && ui.micView.getBottom() <= 760 && ui.inputView.getBottom() < ui.micView.getY()); const auto img = ui.createComponentSnapshot (ui.getLocalBounds()); const auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("guitarack-mic.png"); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (img, os); ui.setLookAndFeel (nullptr);
        wav.deleteFile();
    }
    // ---- plugin windows ----
    {
        const auto screen = Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea; const auto wait = [] { MessageManager::getInstance()->runDispatchLoopUntil (250); };
        struct Case { int w, h; bool resize, scale; const char* what; };
        for (auto c : { Case { 900, 600, false, false, "fits" }, Case { screen.getWidth() + 400, screen.getHeight() + 300, true, false, "too big, resizable" }, Case { screen.getWidth() + 400, screen.getHeight() + 300, false, true, "too big, scalable" }, Case { screen.getWidth() + 400, screen.getHeight() + 300, false, false, "too big, stubborn" } })
        {
            WindowPlug::w = c.w; WindowPlug::h = c.h; WindowPlug::canResize = c.resize; WindowPlug::canScale = c.scale;
            Engine g; g.prepare (48000.0, 64); Slot s; s.plugin = std::make_unique<WindowPlug>(); g.openEditor (s); wait(); const auto b = s.window->getBounds();
            std::cout << "window " << c.what << ": " << b.toString() << " on " << screen.toString() << "\n";
            CHECK (b.getX() >= screen.getX() && b.getY() >= screen.getY());
            if (String (c.what) != "too big, stubborn") CHECK (screen.contains (b) && std::abs (b.getCentreX() - screen.getCentreX()) <= 1 && std::abs (b.getCentreY() - screen.getCentreY()) <= 20);
            if (String (c.what) == "fits") { s.window->setTopLeftPosition (40, 50); wait(); s.plugin->getActiveEditor()->setSize (700, 500); wait(); CHECK (s.window->getPosition() == Point<int> (40, 50)); s.window->setVisible (false); g.openEditor (s); wait(); CHECK (s.window->getPosition() == Point<int> (40, 50)); }
            if (c.scale) { g.setWindowScale (s, 0.5f); wait(); CHECK (std::abs (s.window->getWidth() - c.w / 2) <= 2 && screen.contains (s.window->getBounds())); }
        }
    }
    // ---- step sequencers ----
    {
        Engine g; g.prepare (48000.0, 512); gE = &g; FakeHost head; head.bpm = 120; head.playing = true; head.ppq = 0;
        auto knob = [&] (Chain& c) { auto s = std::make_unique<Slot>(); auto* p = new KnobPlug(); s->plugin.reset (p); static int uid = 9000; s->uid = ++uid; s->prepare (48000.0, 512); c.slots.push_back (std::move (s)); return p; };
        g.addPreset ("Two"); g.selectPreset (0);
        auto* out = knob (g.outputChain); auto* in1 = knob (g.presets[0]->a);
        g.addSequencer(); auto& q = *g.presets[0]->sequencers[0]; q.steps = 4; q.rate = 5; for (int i = 0; i < 4; ++i) q.values[(size_t) i] = (float) i / 3.0f;       // 1/8: 12000 samples a step
        CHECK (g.addSeqTarget (0, secOutput, g.outputChain.slots[0]->uid, 0)); CHECK (! g.addSeqTarget (0, secOutput, g.outputChain.slots[0]->uid, 0));      // one sequencer per knob
        CHECK (! g.addSeqTarget (0, secOutput, 12345, 0));
        AudioBuffer<float> b (2, 512); MidiBuffer m; std::vector<float> rec;
        auto play = [&] (int samples) { rec.clear(); while ((int) rec.size() < samples) { for (int i = 0; i < 512; ++i) { b.setSample (0, i, 1.0f); b.setSample (1, i, 1.0f); } g.process (b, 1, 2, m, &head); m.clear(); head.ppq += 512.0 / 24000.0; for (int i = 0; i < 512; ++i) rec.push_back (b.getSample (0, i)); } };
        in1->k->setValueNotifyingHost (1.0f);
        play (48000 * 2);
        bool ok = true; int worst = 0;
        for (int st = 0; st < 8; ++st)
        {
            const float want = (float) (st % 4) / 3.0f; int at = st * 12000; while (at < (st + 1) * 12000 && ! near (rec[(size_t) at], want)) ++at;
            worst = std::max (worst, at - st * 12000); for (int i = at; i < (st + 1) * 12000; ++i) ok &= near (rec[(size_t) i], want);
        }
        CHECK (ok && worst <= 128);
        std::cout << "sequencer: steps land within " << worst / 48.0 << " ms with 512-sample buffers\n";

        g.presets[0]->sequencers[0]->targets[0]->lo = 0.5f; g.presets[0]->sequencers[0]->targets[0]->hi = 0.2f; head.ppq = 0; play (48000);
        CHECK (near (rec[6000], 0.5f) && near (rec[42000], 0.2f));                                        // range, upside down
        q.glide = 1.0f; head.ppq = 4; play (48000); CHECK (rec[18000] < 0.499f && rec[18000] > 0.401f); q.glide = 0.0f;
        const auto seen = [&] { std::vector<int> v; for (int i = 0; i < 8; ++i) v.push_back (q.indexAt (i)); return v; };
        q.direction = 1; CHECK ((seen() == std::vector<int> { 3, 2, 1, 0, 3, 2, 1, 0 })); q.direction = 2; CHECK ((seen() == std::vector<int> { 0, 1, 2, 3, 2, 1, 0, 1 })); q.direction = 3; for (int i : seen()) CHECK (i >= 0 && i < 4); q.direction = 0;

        // the knob goes back to where it was: off, another preset, removed
        q.on = false; play (4096); CHECK (near (out->k->get(), 0.7f)); out->k->setValueNotifyingHost (0.6f); q.on = true; play (4096); CHECK (! near (out->k->get(), 0.6f));
        g.selectPreset (1); play (4096); CHECK (near (out->k->get(), 0.6f)); g.selectPreset (0); play (4096); CHECK (! near (out->k->get(), 0.6f));

        // footswitches
        MidiMapping mm; mm.cc = 40; mm.target = MidiMapping::seqOnOff; mm.index = 0; mm.followValue = false; g.mappings.push_back (mm); mm.cc = 41; mm.target = MidiMapping::seqRestart; g.mappings.push_back (mm);
        m.addEvent (MidiMessage::controllerEvent (1, 40, 127), 0); play (1024); CHECK (! q.on.load() && near (out->k->get(), 0.6f)); m.addEvent (MidiMessage::controllerEvent (1, 40, 127), 0); play (1024); CHECK (q.on.load());
        head.ppq = 5.5 + 0.1; m.addEvent (MidiMessage::controllerEvent (1, 41, 127), 0); play (512); CHECK (q.shownStep.load() == 0 && std::abs (q.start - 5.5) < 1e-9);

        // moving a plugin keeps the target, saving keeps everything, removing the plugin forgets it
        knob (g.outputChain); g.moveSlot (secOutput, 0, 1); play (1024); CHECK (near (out->k->get(), q.targets[0]->lo.load() + (q.targets[0]->hi.load() - q.targets[0]->lo.load()) * q.valueAt (head.ppq - 0.03)));
        auto back = StepSequencer::fromXml (*q.toXml()); CHECK (back->steps == 4 && back->rate == 5 && back->targets.size() == 1 && near (back->targets[0]->hi, 0.2f) && near (back->targets[0]->rest, 0.6f) && near (back->values[2], 2.0f / 3.0f));
        g.addSequencer(); g.addSequencer();
        {
            SharedResourcePointer<brand::LookAndFeel> look; MainComponent ui (g); ui.setLookAndFeel (&look.get()); ui.setSize (1240, 760); ui.seqBtn.setToggleState (true, dontSendNotification); ui.seqBtn.onClick(); ui.timerCallback();
            ui.seqPanel.chosen = 0; ui.seqPanel.rebuild();
            // assign by moving a knob, while the sequencer moves its own
            ui.seqPanel.beginTouch(); play (13000); ui.timerCallback(); CHECK (q.targets.size() == 1); in1->k->setValueNotifyingHost (0.3f); ui.timerCallback(); CHECK (q.targets.size() == 2 && q.targets[1]->section == secMidA); play (1024); ui.timerCallback();
            auto img = ui.createComponentSnapshot (ui.getLocalBounds(), true, 1.0f); ui.setLookAndFeel (nullptr);
            const auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("guitarack-seq.png"); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (img, os);
        }
        g.removeSeqTarget (0, 1); play (512); CHECK (near (in1->k->get(), 0.3f)); g.removeSlot (secOutput, 1); CHECK (q.targets.empty()); g.removeSequencer (0); CHECK (g.presets[0]->sequencers.size() == 2); play (512);
        std::cout << "sequencers: range, glide, directions, knobs put back, footswitches, saving, assigning checked\n";
    }
    // ---- the values on the sequencer's faders, with the real Demons ----
    {
        const auto says = [] (const char* text, const char* unit, const char* value, const char* note) { const auto r = SequencerPanel::reading (text, unit); if (r.value != value || r.note != note) std::cout << "reading: " << text << " -> " << r.value << " | " << r.note << "\n"; return r.value == value && r.note == note; };
        CHECK (says ("440 Hz", "", "440 Hz", "A4")); CHECK (says ("233", "Hz", "233 Hz", "A#3")); CHECK (says ("226 Hz", "", "226 Hz", "A3 +47")); CHECK (says ("1.05 kHz", "", "1.05 kHz", "C6"));
        CHECK (says ("1,25 kHz", "", "1,25 kHz", "D#6")); CHECK (says ("1,250.0 Hz", "Hz", "1,250.0 Hz", "D#6")); CHECK (says ("1,250 Hz", "", "1,250 Hz", "D#6"));
        CHECK (says ("220 Hz  A3", "", "220 Hz", "A3")); CHECK (says ("2.00 Hz", "", "2.00 Hz", "")); CHECK (says ("12.00 kHz", "", "12.00 kHz", ""));
        CHECK (says ("-6.0", "dB", "-6.0 dB", "")); CHECK (says ("60 %", "%", "60 %", "")); CHECK (says ("Triangle", "", "Triangle", "")); CHECK (says ("", "Hz", "", ""));

        Engine g; g.prepare (48000.0, 512); gE = &g; VST3PluginFormat fmt; OwnedArray<PluginDescription> found; fmt.findAllTypesForFile (found, DEMONS_VST3); CHECK (found.size() == 1); String err;
        auto s = std::make_unique<Slot>(); s->plugin = fmt.createInstanceFromDescription (*found[0], 48000.0, 512, err); CHECK (s->plugin != nullptr); s->uid = 7100; s->prepare (48000.0, 512);
        auto& ps = s->plugin->getParameters(); int freq = -1, wave = -1; for (int i = 0; i < ps.size(); ++i) { if (ps[i]->getName (40) == "Frequency") freq = i; if (ps[i]->getName (40) == "Wave") wave = i; } CHECK (freq >= 0 && wave >= 0);
        g.outputChain.slots.push_back (std::move (s)); g.addSequencer(); auto& q = *g.presets[0]->sequencers[0]; CHECK (g.addSeqTarget (0, secOutput, 7100, freq)); CHECK (g.addSeqTarget (0, secOutput, 7100, wave));

        SharedResourcePointer<brand::LookAndFeel> look; MainComponent ui (g); ui.setLookAndFeel (&look.get()); ui.setSize (1240, 760); ui.seqBtn.setToggleState (true, dontSendNotification); ui.seqBtn.onClick(); ui.timerCallback();
        const int midi[] = { 45, 57, 60, 64, 69, 72, 76, 81 };
        for (int i = 0; i < 32; ++i) q.values[(size_t) i] = i % 8 == 7 ? 0.5f : ps[freq]->getValueForText (String (440.0 * std::exp2 ((midi[i % 8] - 69) / 12.0), 3));
        const auto shot = [&] (const char* name) { ui.timerCallback(); auto img = ui.createComponentSnapshot (ui.getLocalBounds(), true, 1.0f); const auto f = File::getSpecialLocation (File::tempDirectory).getChildFile (name); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (img, os); };
        AudioBuffer<float> b (2, 512); MidiBuffer m; const auto play = [&] { b.clear(); g.process (b, 1, 2, m, nullptr); }; play();
        q.steps = 8; shot ("guitarack-seq-8.png"); q.steps = 16; shot ("guitarack-seq-16.png"); q.steps = 32; shot ("guitarack-seq-32.png");

        // what a fader says is what the plugin gets, over a range and upside down too; the other knob on request
        const auto fader = [&] (int i) { return ui.seqPanel.readingAt (i); }; std::cout << "fader: " << fader (4).value << " " << fader (4).note << "\n"; CHECK (fader (4).note == "A4" && fader (4).value == "440 Hz");
        q.targets[0]->lo = 0.8f; q.targets[0]->hi = 0.2f; q.steps = 1; q.restart = true; for (int i = 0; i < 4; ++i) play();
        const auto now = SequencerPanel::reading (ps[freq]->getText (0.8f - 0.6f * q.values[0].load(), 32), {}); CHECK (fader (0).value == now.value && std::abs (ps[freq]->getValue() - (0.8f - 0.6f * q.values[0].load())) < 1.0e-3f);
        ui.seqPanel.readIndex = 1; q.steps = 8; q.values[0] = 0.0f; q.values[1] = 1.0f; CHECK (fader (0).value == "Sine" && fader (1).value == "Square"); ui.seqPanel.showWhichIsRead(); shot ("guitarack-seq-wave.png");
        // typing, scrolling, keys, snapping
        {
            auto& sp = ui.seqPanel; auto& t = *q.targets[0]; const auto is = [&] (int i, const char* v, const char* n) { const auto r = fader (i); if (r.value != v || r.note != n) std::cout << "step " << i << ": " << r.value << " | " << r.note << "\n"; return r.value == v && r.note == n; };
            CHECK (noteIn ("A4") == 69 && noteIn ("c#4") == 61 && noteIn ("Bb2") == 46 && noteIn ("b3") == 59 && noteIn ("C-1") == 0 && ! noteIn ("A") && ! noteIn ("H3") && ! noteIn ("12") && ! noteIn (" ") && ! noteIn ("Saw"));
            CHECK (sp.type (2, "square") && is (2, "Square", "")); CHECK (sp.type (2, "tri") && is (2, "Triangle", "")); CHECK (! sp.type (2, "banjo") && is (2, "Triangle", "")); sp.nudge (2, 1); CHECK (is (2, "Saw", "")); sp.nudge (2, -9); CHECK (is (2, "Sine", ""));
            sp.readIndex = 0;
            for (const bool down : { false, true })     // also upside down and over a part of the range
            {
                t.lo = down ? 0.9f : 0.0f; t.hi = down ? 0.1f : 1.0f;
                CHECK (sp.type (0, "A3") && is (0, "220 Hz", "A3")); CHECK (sp.type (1, "c#4") && is (1, "277 Hz", "C#4")); CHECK (sp.type (2, "440") && is (2, "440 Hz", "A4")); CHECK (sp.type (3, "1.2k") && fader (3).value == "1.20 kHz"); CHECK (sp.type (3, "1,5 khz") && fader (3).value == "1.50 kHz");
                sp.nudge (0, 1); CHECK (is (0, down ? "208 Hz" : "233 Hz", down ? "G#3" : "A#3")); sp.nudge (0, -13); CHECK (is (0, down ? "440 Hz" : "110 Hz", down ? "A4" : "A2"));
                for (int note = 36; note <= 100; ++note) { CHECK (sp.type (4, MidiMessage::getMidiNoteName (note, true, true, 4))); CHECK (fader (4).note == MidiMessage::getMidiNoteName (note, true, true, 4)); }
                const float a = q.values[2]; sp.nudge (2, 1, true); CHECK (near (q.values[2], a + 0.001f));
                q.toNotes = false; for (int i = 0; i < 8; ++i) q.values[(size_t) i] = 0.42f + 0.037f * (float) i; q.toNotes = true; sp.snapToNotes(); for (int i = 0; i < 8; ++i) CHECK (fader (i).note.isNotEmpty() && ! fader (i).note.containsChar (' '));
            }
            CHECK (sp.type (5, "5000") && near (q.values[5], 0.0f)); t.lo = 0.0f; t.hi = 1.0f;         // outside the range: stops at its end
            CHECK (StepSequencer::fromXml (*q.toXml())->toNotes.load());

            // every number of every knob of Demons can be typed back
            for (auto* p : ps) { KnobFinder f; if (! p->isAutomatable() || p->getName (16).startsWith ("MIDI")) continue; for (float x : { 0.13f, 0.5f, 0.77f }) { const auto want = p->getText (x, 32); const auto got = f.find (*p, want, want); if (! got || p->getText (*got, 32) != want) { std::cout << p->getName (40) << ": " << want << " -> " << (got ? p->getText (*got, 32) : String ("?")) << "\n"; CHECK (false); } } }

            // mouse and keys, the way they arrive
            auto* view = sp.getChildComponent (0); q.toNotes = false; q.steps = 8; q.values[1] = 0.5f; ui.timerCallback();
            const auto ev = [&] (float x, float y, int clicks) { return MouseEvent (Desktop::getInstance().getMainMouseSource(), { x, y }, ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, view, view, Time::getCurrentTime(), { x, y }, Time::getCurrentTime(), clicks, false); };
            const float x1 = (float) view->getWidth() * 1.5f / 8.0f; TextEditor* box = nullptr; for (auto* c : view->getChildren()) if (auto* e = dynamic_cast<TextEditor*> (c)) box = e; CHECK (box != nullptr);
            view->mouseDown (ev (x1, (float) view->getHeight() - 8.0f, 1)); CHECK (box->isVisible() && near (q.values[1], 0.5f)); shot ("guitarack-seq-type.png"); box->setText ("E4"); box->onReturnKey(); CHECK (! box->isVisible() && is (1, "330 Hz", "E4"));
            view->mouseDown (ev (x1, 20.0f, 1)); CHECK (! box->isVisible() && q.values[1] > 0.8f); view->mouseDown (ev (x1, 20.0f, 2)); CHECK (box->isVisible() && is (1, "330 Hz", "E4")); view->mouseDrag (ev (x1, 22.0f, 2)); box->onEscapeKey(); CHECK (! box->isVisible() && is (1, "330 Hz", "E4"));
            view->keyPressed (KeyPress (KeyPress::upKey)); CHECK (is (1, "349 Hz", "F4")); view->keyPressed (KeyPress (KeyPress::rightKey)); view->keyPressed (KeyPress ('a', {}, 'a')); CHECK (box->isVisible() && box->getText() == "a"); box->setText ("a2"); box->keyPressed (KeyPress (KeyPress::tabKey)); CHECK (is (2, "110 Hz", "A2") && box->isVisible()); box->onEscapeKey();
            MouseWheelDetails w {}; w.deltaY = 0.234f; view->mouseWheelMove (ev (x1, 20.0f, 1), w); CHECK (is (1, "370 Hz", "F#4")); w.deltaY = -0.05f; for (int i = 0; i < 9; ++i) view->mouseWheelMove (ev (x1, 20.0f, 1), w); CHECK (is (1, "330 Hz", "E4"));
            q.toNotes = true; ui.timerCallback(); CHECK (sp.notesBtn.isEnabled()); view->mouseDown (ev (x1, 60.0f, 1)); CHECK (! fader (1).note.containsChar (' ')); shot ("guitarack-seq-notes.png"); q.toNotes = false;
            std::cout << "sequencer faders: typing, scrolling, keys, snapping to notes checked\n";
        }
        g.removeSeqTarget (0, 1); ui.timerCallback(); CHECK (ui.seqPanel.readIndex == 0 && ui.seqPanel.readTarget() == q.targets[0].get());
        g.removeSlot (secOutput, 0); CHECK (fader (0).value.isEmpty()); shot ("guitarack-seq-none.png"); ui.setLookAndFeel (nullptr);
        std::cout << "sequencer faders: values, notes, ranges, choosing the knob checked\n";
    }
    // ---- FX loops: effects for one plugin's sound only ----
    {
        Engine g; g.prepare (48000.0, 64); gE = &g; auto& c = g.outputChain;
        AudioBuffer<float> b (2, 200); MidiBuffer m;
        auto out = [&] { for (int k = 0; k < 2; ++k) { for (int i = 0; i < 200; ++i) { b.setSample (0, i, 1.0f); b.setSample (1, i, 0.0f); } g.process (b, 1, 2, m, nullptr); m.clear(); } return b.getSample (0, 199); };
        auto uid = 100; auto push = [&] (float gain, bool loop, int lat = 0) { add (c, gain, lat, false, "G" + String (gain)); c.slots.back()->inLoop = loop; c.slots.back()->uid = ++uid; return c.slots.back().get(); };
        auto order = [&] { String t; for (auto& s : c.slots) t << (s->inLoop ? "(" : "") << s->desc.name.substring (1) << (s->inLoop ? ")" : "") << " "; return t.trim(); };

        push (2.0f, false); auto* own = push (3.0f, false, 10); auto* fx1 = push (5.0f, true, 7); push (7.0f, true); push (11.0f, false);
        CHECK (near (out(), (2.0f + 2.0f * 3 * 5 * 7) * 11.0f));                    // guitar around it, its sound through the loop
        CHECK (g.pathLatency.load() == 0);                                          // the guitar isn't late
        fx1->bypassed = true; CHECK (near (out(), (2.0f + 2.0f * 3 * 7) * 11.0f)); fx1->bypassed = false;
        own->bypassed = true; CHECK (near (out(), 2.0f * 11.0f)); own->bypassed = false;        // off: no guitar into the loop

        // numbers for footswitches: the chain counts as if the loop weren't there
        CHECK (c.numberOf (0) == 0 && c.numberOf (1) == 1 && c.numberOf (2) == 2000 && c.numberOf (3) == 2001 && c.numberOf (4) == 2);
        for (int i = 0; i < 5; ++i) CHECK (c.indexOf (c.numberOf (i)) == i);
        CHECK (c.indexOf (3) == -1 && c.indexOf (2002) == -1 && c.indexOf (1000) == -1 && Chain::describeNumber (2001) == "slot 2 FX loop 2");
        MidiMapping mm; mm.section = secOutput; mm.index = c.numberOf (4); mm.cc = 30; g.mappings.push_back (mm); mm.index = c.numberOf (3); mm.cc = 31; g.mappings.push_back (mm);
        m.addEvent (MidiMessage::controllerEvent (1, 30, 0), 0); CHECK (near (out(), 2.0f + 2.0f * 3 * 5 * 7));
        m.addEvent (MidiMessage::controllerEvent (1, 30, 127), 0); m.addEvent (MidiMessage::controllerEvent (1, 31, 0), 0); CHECK (near (out(), (2.0f + 2.0f * 3 * 5) * 11.0f));
        m.addEvent (MidiMessage::controllerEvent (1, 31, 127), 0); out();

        // moving
        CHECK (order() == "2 3 (5) (7) 11" && c.canMove (2, 1) && ! c.canMove (2, -1) && ! c.canMove (3, 1) && c.canMove (1, 1) && ! c.canMove (4, 1) && ! c.canMove (0, -1));
        g.moveSlot (secOutput, 2, 1);  CHECK (order() == "2 3 (7) (5) 11");
        g.moveSlot (secOutput, 1, -1); CHECK (order() == "3 (7) (5) 2 11");
        g.moveSlot (secOutput, 0, 1);  CHECK (order() == "2 3 (7) (5) 11");
        g.moveSlot (secOutput, 4, -1); CHECK (order() == "2 11 3 (7) (5)");
        g.moveSlot (secOutput, 1, 1);  CHECK (order() == "2 3 (7) (5) 11");
        CHECK (c.canEnterLoop (4) && c.canEnterLoop (1) == false && ! c.canEnterLoop (0));
        g.setInLoop (secOutput, 4, true);  CHECK (order() == "2 3 (7) (5) (11)" && near (out(), 2.0f + 2.0f * 3 * 7 * 5 * 11));
        g.setInLoop (secOutput, 2, false); CHECK (order() == "2 3 (5) (11) 7" && near (out(), (2.0f + 2.0f * 3 * 5 * 11) * 7));

        // saved and loaded (these test plugins can't be loaded again, so look at the file), an effect without its plugin
        auto xml = g.chainToXml (c, "Output"); StringArray flags; for (auto* e : xml->getChildWithTagNameIterator ("Slot")) flags.add (e->getStringAttribute ("fxLoop", "-"));
        CHECK (flags.joinIntoString (" ") == "- - 1 1 -");

        {
            SharedResourcePointer<brand::LookAndFeel> look; MainComponent ui (g); ui.setLookAndFeel (&look.get()); ui.setSize (1240, 600); ui.timerCallback();
            auto img = ui.createComponentSnapshot (ui.getLocalBounds(), true, 1.5f); ui.setLookAndFeel (nullptr);
            const auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("guitarack-fxloop.png"); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (img, os);
        }
        g.removeSlot (secOutput, 2); CHECK (order() == "2 3 (11) 7");
        g.removeSlot (secOutput, 1); CHECK (order() == "2 7" && near (out(), 14.0f));
        std::cout << "FX loop: routing, numbers, moving\n";
    }
    {
        // the real Netochka: only the strings, whatever GUITAR, its presets or EFFECT say; and through a save and load
        Engine g; g.prepare (48000.0, 256); gE = &g; VST3PluginFormat fmt; OwnedArray<PluginDescription> found, st; fmt.findAllTypesForFile (found, NETOCHKA_VST3); fmt.findAllTypesForFile (st, STARLOOPER_VST3);
        CHECK (g.addPlugin (secOutput, *found[0]).isEmpty()); auto* net = g.outputChain.slots[0].get(); CHECK (net->wetLink != nullptr && g.outputChain.canHaveLoop (0));
        auto param = [] (Slot& s, const String& n) { for (auto* p : s.plugin->getParameters()) if (p->getName (64) == n) return p; CHECK (false); return (AudioProcessorParameter*) nullptr; };
        AudioBuffer<float> b (2, 256); MidiBuffer m; double ph = 0;
        // level of the guitar (a 1 kHz tone no string knows) in the output, after `blocks`
        auto tone = [&] (int blocks) { double re = 0, im = 0; for (int k = 0; k < blocks + 150; ++k) { for (int i = 0; i < 256; ++i) { const float x = 0.3f * (float) std::sin (ph + MathConstants<double>::twoPi * i / 48.0); b.setSample (0, i, x); b.setSample (1, i, 0); }
            const double p0 = ph; ph = std::fmod (ph + MathConstants<double>::twoPi * 256 / 48.0, MathConstants<double>::twoPi); g.process (b, 1, 2, m, nullptr); if (k >= blocks) for (int i = 0; i < 256; ++i) { const double a = p0 + MathConstants<double>::twoPi * i / 48.0; re += b.getSample (0, i) * std::sin (a); im += b.getSample (0, i) * std::cos (a); } }
            return std::hypot (re, im) * 2 / (150 * 256) / 0.3; };
        param (*net, "Strings")->setValue (0.0f); const double plain = tone (100); CHECK (std::abs (plain - 1.0) < 0.02);
        CHECK (g.addToLoop (secOutput, 0, *st[0]).isEmpty()); auto* fx = g.outputChain.slots[1].get(); CHECK (fx->inLoop);
        CHECK (std::abs (tone (100) - 1.0) < 0.02);                                             // around it once, not twice
        param (*net, "Effect on")->setValue (0.0f); CHECK (std::abs (tone (100) - 1.0) < 0.02);   // EFFECT off
        param (*net, "Effect on")->setValue (1.0f);

        auto xml = g.toXml(); Engine h; h.prepare (48000.0, 256); CHECK (h.restore (*xml).isEmpty());
        CHECK (h.outputChain.size() == 2 && h.outputChain.slots[1]->inLoop && ! h.outputChain.slots[0]->inLoop && h.outputChain.hasLoop (0));
        auto* outXml = xml->getChildByName ("Output"); outXml->getChildByName ("Slot")->getChildByName ("PLUGIN")->setAttribute ("file", "/nowhere/Gone.vst3");
        Engine q; q.prepare (48000.0, 256); const auto warn = q.restore (*xml); CHECK (warn.size() == 2 && q.outputChain.size() == 1 && ! q.outputChain.slots[0]->inLoop && q.outputChain.slots[0]->bypassed.load());

        g.removeSlot (secOutput, 1); CHECK (std::abs (tone (100) - 1.0) < 0.02 && ! g.outputChain.hasLoop (0));
        g.outputChain.slots[0]->bypassed = false; param (*net, "Guitar")->setValue (0.0f); CHECK (tone (200) < 0.02);        // its own knob works again
        std::cout << "FX loop: the real Netochka, strings only\n";
    }

    // ---- the real StarLooper sets GuitaRack's tempo; a DAW sets both ----
    {
        Engine g; g.prepare (48000.0, 256); gE = &g; g.requestedBpm = 133.0;
        g.addSequencer(); auto& q = *g.presets[0]->sequencers[0];
        VST3PluginFormat fmt; OwnedArray<PluginDescription> found; fmt.findAllTypesForFile (found, STARLOOPER_VST3); String err;
        auto addSlot = [&] (Chain& c, std::unique_ptr<AudioPluginInstance> p, const PluginDescription& d) { auto s = std::make_unique<Slot>(); s->plugin = std::move (p); s->plugin->setPlayHead (&g.playHead); s->desc = d; s->prepare (48000.0, 256); auto* r = s.get(); c.slots.push_back (std::move (s)); return r; };
        auto* sl = addSlot (g.outputChain, fmt.createInstanceFromDescription (*found[0], 48000.0, 256, err), *found[0]);
        auto* fx = new GainPlug (1.0f); auto* other = addSlot (g.presets[0]->a, std::unique_ptr<AudioPluginInstance> (fx), {});
        CHECK (sl->tempoLink != nullptr && other->tempoLink == nullptr);

        AudioBuffer<float> b (2, 256); MidiBuffer m; FakeHost daw; AudioPlayHead* host = nullptr;
        auto run = [&] (int blocks) { for (int i = 0; i < blocks; ++i) { for (int k = 0; k < 256; ++k) { b.setSample (0, k, 0.3f); b.setSample (1, k, 0.0f); } g.process (b, 1, 2, m, host); if (daw.playing) daw.ppq += 256 / 48000.0 * daw.bpm / 60.0; } };
        bool sw = false;
        auto param = [&] (const String& n) { for (auto* p : sl->plugin->getParameters()) if (p->getName (64) == n) return p; CHECK (false); return (AudioProcessorParameter*) nullptr; };
        auto press = [&] { sw = ! sw; param ("Loop 1 REC/PLAY (footswitch)")->setValueNotifyingHost (sw ? 1.0f : 0.0f); };
        auto clear = [&] { static bool c = false; c = ! c; param ("Loop 1 CLEAR (footswitch)")->setValueNotifyingHost (c ? 1.0f : 0.0f); run (2); };

        run (37); CHECK (std::abs (g.bpm.load() - 133.0) < 1e-9 && ! g.tempoFromLoop.load());
        q.start = 5.5;
        press(); run (450);                                                             // 450 x 256 samples = 2.4 s = 4 beats at 100
        CHECK (std::abs (g.bpm.load() - 133.0) < 1e-9);                                 // recording began at once, tempo still ours
        press(); run (2);
        CHECK (g.tempoFromLoop.load() && ! g.tempoFromHost.load() && std::abs (g.bpm.load() - 100.0) < 1e-6 && std::abs (fx->seenBpm - 100.0) < 1e-6);
        CHECK (std::abs (q.start) < 1e-9);
        std::cout << "loop of 2.4 s: GuitaRack at " << g.bpm.load() << " BPM\n";
        // the loop began at block 37: ours and the plugins' beat 0 is exactly there, and stays there
        CHECK (std::abs (fx->seenPpq - 451 * 256 / 28800.0) < 1e-6);
        run (20000); CHECK (std::abs (fx->seenPpq - 20451 * 256 / 28800.0) < 1e-6);
        g.requestedBpm = 80.0; run (2); CHECK (std::abs (g.bpm.load() - 100.0) < 1e-6);        // the loop leads
        {
            SharedResourcePointer<brand::LookAndFeel> look; MainComponent ui (g); ui.setLookAndFeel (&look.get()); ui.setSize (1240, 600); ui.timerCallback();
            CHECK (ui.tempoLabel.getText() == "Tempo from loop" && ! ui.bpmSlider.isEnabled());
            auto img = ui.createComponentSnapshot (ui.getLocalBounds(), true, 1.0f); ui.setLookAndFeel (nullptr);
            const auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("guitarack-loop.png"); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (img, os);
        }
        // ---- the recorder: exactly what you hear, StarLooper's loop included ----
        {
            auto& rec = g.recorder; rec.folder = File::getSpecialLocation (File::tempDirectory).getChildFile ("guitarack-rec-test"); rec.folder.deleteRecursively();
            std::vector<float> heard; auto play = [&] (int blocks) { for (int i = 0; i < blocks; ++i) { run (1); for (int k = 0; k < 256; ++k) heard.push_back (b.getSample (0, k)); if (i % 400 == 399) Thread::sleep (20); } };
            auto load = [] (const File& f, AudioBuffer<float>& into) { AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f)); if (r == nullptr) return false; into.setSize (2, (int) r->lengthInSamples); r->read (&into, 0, into.getNumSamples(), 0, true, true); return r->numChannels == 2 && r->bitsPerSample == 24 && r->sampleRate == 48000.0; };
            AudioBuffer<float> x;
            CHECK (rec.start (48000.0) && rec.isRecording()); play (3000); CHECK (std::abs (rec.seconds() - 16.0) < 0.01);
            CHECK (load (rec.getFile(), x) && x.getNumSamples() > 4 * 48000);               // as after a crash: already playable
            {
                SharedResourcePointer<brand::LookAndFeel> look; MainComponent ui (g); ui.setLookAndFeel (&look.get()); ui.setSize (1240, 600); ui.timerCallback(); CHECK (ui.recBtn.getButtonText() == "REC 0:16");
                for (int w : { 1240, 1140 }) { ui.setSize (w, 600); auto img = ui.createComponentSnapshot (ui.getLocalBounds(), true, 1.0f);
                    const auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("guitarack-rec-" + String (w) + ".png"); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (img, os); }
                ui.recBtn.onClick(); CHECK (! rec.isRecording()); ui.timerCallback(); CHECK (ui.status.getText().startsWith ("Saved ") && ui.status.getText().endsWith ("(0:16)")); ui.setLookAndFeel (nullptr);
            }
            CHECK (load (rec.getFile(), x) && x.getNumSamples() == (int) heard.size());
            float worst = 0, loud = 0; for (int i = 0; i < x.getNumSamples(); ++i) { worst = jmax (worst, std::abs (x.getSample (0, i) - heard[(size_t) i])); loud = jmax (loud, std::abs (heard[(size_t) i])); }
            CHECK (worst < 1e-6f && loud > 0.5f);                                           // guitar 0.3 + loop 0.3
            // footswitches: latching (127, then 0 with the next press) and momentary (127 press, 0 release)
            MidiMapping map; map.target = MidiMapping::record; map.cc = 70; g.mappings.push_back (map);
            auto cc = [&] (int v, int blocks) { m.addEvent (MidiMessage::controllerEvent (1, 70, v), 0); run (1); m.clear(); rec.service (48000.0); run (blocks); return rec.isRecording(); };
            CHECK (cc (127, 400)); CHECK (! cc (0, 400)); CHECK (cc (127, 400)); CHECK (! cc (0, 400));
            rec.start (48000.0); run (400); CHECK (cc (127, 400)); CHECK (! cc (0, 400));     // started with the mouse, stopped with a latching switch
            rec.start (48000.0); run (400); cc (127, 20); CHECK (! cc (0, 400));              // ...and with a momentary one, not seen before
            CHECK (cc (127, 20)); CHECK (cc (0, 400)); CHECK (! cc (127, 20)); CHECK (! cc (0, 400)); CHECK (cc (127, 20)); CHECK (cc (0, 400));
            g.prepare (48000.0, 256); CHECK (rec.isRecording()); g.prepare (44100.0, 256); CHECK (! rec.isRecording() && rec.message().contains ("sample rate") && rec.message().contains ("Saved"));
            g.prepare (48000.0, 256); g.mappings.clear();
            rec.folder.getChildFile ("file").create(); const auto good = rec.folder; rec.folder = good.getChildFile ("file").getChildFile ("x"); CHECK (! rec.start (48000.0) && rec.message().startsWith ("Can't record")); rec.folder = good;
            CHECK (rec.folder.getNumberOfChildFiles (File::findFiles, "*.wav") == 7); rec.folder.deleteRecursively();
            std::cout << "recorder: file = output, footswitches, sample rate change checked\n";
            clear(); press(); run (450); press(); run (2);       // the 44.1 kHz detour emptied the looper: a fresh loop for what follows
        }

        sl->bypassed = true; const double before = g.beatNow.load(); run (100); CHECK (! g.tempoFromLoop.load() && std::abs (g.beatNow.load() - before - 100 * 256 / 28800.0) < 1e-6); sl->bypassed = false; run (3);
        clear(); CHECK (! g.tempoFromLoop.load() && std::abs (g.bpm.load() - 100.0) < 1e-6);    // cleared: tempo stays...
        g.requestedBpm = 90.0; run (2); CHECK (std::abs (g.bpm.load() - 90.0) < 1e-9);          // ...and is ours again

        // a DAW: both follow it
        host = &daw; daw.bpm = 120.0; daw.ppq = 0.5; daw.playing = true; run (1);
        press(); run (100); CHECK (std::abs (g.bpm.load() - 120.0) < 1e-9 && g.tempoFromHost.load());
        tempolink::ITempoLink& link = *sl->tempoLink; double lb = 0, beat = 0;
        CHECK (link.getLoopClock (&lb, &beat) == 0);
        run (650); press(); run (400);                                                  // about a bar: becomes exactly one, from bar line to bar line
        CHECK (link.getLoopClock (&lb, &beat) != 0 && std::abs (lb - 120.0) < 1e-9 && std::abs (std::remainder (beat - daw.ppq, 4.0)) < 0.001);
        CHECK (std::abs (g.bpm.load() - 120.0) < 1e-9 && ! g.tempoFromLoop.load() && std::abs (fx->seenPpq - (daw.ppq - 256 / 24000.0)) < 1e-6);
        clear();

        // the DAW stands still: its tempo, but recording starts at once and the bars are the loop's
        daw.playing = false; run (13);
        press(); run (370); press(); run (20);
        CHECK (link.getLoopClock (&lb, &beat) != 0 && std::abs (lb - 120.0) < 1e-9 && std::abs (g.bpm.load() - 120.0) < 1e-9 && std::abs (fx->seenPpq - 389 * 256 / 24000.0) < 1e-6);
        clear();

        // "First loop always sets it": the looper ignores the DAW, GuitaRack doesn't
        param ("Tempo")->setValueNotifyingHost (1.0f); daw.playing = true; run (3); press(); run (450); press(); run (3);
        CHECK (link.getLoopClock (&lb, &beat) != 0 && std::abs (lb - 100.0) < 1e-6 && std::abs (g.bpm.load() - 120.0) < 1e-9 && ! g.tempoFromLoop.load());
        std::cout << "tempo: loop leads GuitaRack, DAW leads both\n";
    }
    std::cout << (fails == 0 ? "ALL PASSED\n" : "FAILURES\n");
    return fails;
}
