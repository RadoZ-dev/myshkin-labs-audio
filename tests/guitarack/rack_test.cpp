#include <juce_audio_utils/juce_audio_utils.h>
#include <memory>
#include <functional>
#define private public
#include "Engine.h"
#include "MainComponent.h"
#undef private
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

struct FakeHost : AudioPlayHead {
    double bpm = 97.0, ppq = 8.0; bool playing = true;
    Optional<PositionInfo> getPosition() const override {
        PositionInfo i; i.setBpm (bpm); i.setPpqPosition (ppq); i.setIsPlaying (playing); return i; }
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
    e.stereoInput = true; run (nullptr, 2); run (nullptr, 2);
    CHECK (near (L(), 60.0f) && near (R(), 15.0f));                      // stereo pair: input 2 kept separate
    e.stereoInput = false;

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
    std::cout << (fails == 0 ? "ALL PASSED\n" : "FAILURES\n");
    return fails;
}
