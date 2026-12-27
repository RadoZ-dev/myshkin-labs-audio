// Loads the real GuitaRack.vst3 through a VST3 host, because that's where MIDI gets lost: VST3 turns
// CCs into hidden parameters and Program Changes into the "Program" parameter. Tests that feed MIDI
// straight into the engine can't see any of that.
#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>
using namespace juce;

static int fails = 0;
static String pluginPath = GUITARACK_VST3;        // or the first argument, to try another build
#define CHECK(c) do { if (! (c)) { ++fails; std::cout << "FAIL line " << __LINE__ << ": " #c "\n"; } } while (0)

struct Daw
{
    std::unique_ptr<AudioPluginInstance> p;
    AudioBuffer<float> io { 2, 64 };
    MidiBuffer midi;

    Daw()
    {
        VST3PluginFormat fmt; OwnedArray<PluginDescription> found; String err;
        fmt.findAllTypesForFile (found, pluginPath);
        if (! found.isEmpty()) p = fmt.createInstanceFromDescription (*found[0], 48000.0, 64, err);
        if (p == nullptr) { std::cout << "can't load GuitaRack: " << err << "\n"; std::exit (1); }
        p->enableAllBuses(); p->prepareToPlay (48000.0, 64);
        io.setSize (jmax (2, p->getTotalNumInputChannels(), p->getTotalNumOutputChannels()), 64);
    }

    void run (int blocks = 4)   { for (int i = 0; i < blocks; ++i) { io.clear(); p->processBlock (io, midi); midi.clear(); } }
    void idle (int ms = 250)    { MessageManager::getInstance()->runDispatchLoopUntil (ms); run(); }
    void send (MidiMessage m)   { midi.addEvent (m, 3); run(); idle (30); }

    // the plugin's own saved state, out of the VST3 host's wrapping
    std::unique_ptr<XmlElement> outer; MemoryBlock inner;
    std::unique_ptr<XmlElement> state()
    {
        MemoryBlock mb; p->getStateInformation (mb);
        outer = AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
        inner.reset(); inner.fromBase64Encoding (outer->getChildByName ("IComponent")->getAllSubText());
        return AudioProcessor::getXmlFromBinary (inner.getData(), (int) inner.getSize());
    }
    void load (const XmlElement& x)
    {
        state();
        const auto used = 8 + (size_t) ByteOrder::littleEndianInt (addBytesToPointer (inner.getData(), 4));
        MemoryBlock b, whole; AudioProcessor::copyXmlToBinary (x, b);
        b.append (addBytesToPointer (inner.getData(), used), inner.getSize() - used);
        auto* c = outer->getChildByName ("IComponent"); c->deleteAllTextElements(); c->addTextElement (b.toBase64Encoding());
        AudioProcessor::copyXmlToBinary (*outer, whole);
        p->setStateInformation (whole.getData(), (int) whole.getSize());
        idle();
    }
    int preset()                { return state()->getIntAttribute ("currentPreset", -1); }
    AudioProcessorParameter* param (const String& n)
    {
        for (auto* q : p->getParameters()) if (q->getName (64) == n) return q;
        return nullptr;
    }
};

int main (int argc, char** argv)
{
    if (argc > 1) pluginPath = argv[1];
    ScopedJuceInitialiser_GUI init;
    Daw d; d.run();

    // a session with four presets, CC 20 = next preset, CC 21 = preset 4
    auto x = d.state();
    if (x->toString().isEmpty()) return 1;
    auto* presets = x->getChildByName ("Presets"); const XmlElement first (*presets->getFirstChildElement());
    presets->deleteAllChildElements();
    for (auto* n : { "One", "Two", "Three", "Four" }) { auto* c = new XmlElement (first); c->setAttribute ("name", n); presets->addChildElement (c); }
    x->setAttribute ("currentPreset", 0);
    auto map = [&] (int cc, int target, int index)
    {
        auto* e = x->getChildByName ("Midi")->createNewChildElement ("Map");
        e->setAttribute ("cc", cc); e->setAttribute ("target", target); e->setAttribute ("index", index); e->setAttribute ("follow", false);
    };
    map (20, 1, 0); map (21, 0, 3);
    d.load (*x);
    CHECK (d.preset() == 0);

    // CCs: hidden parameters, turned back into MIDI by the plugin wrapper
    d.send (MidiMessage::controllerEvent (1, 20, 127)); CHECK (d.preset() == 1);
    d.send (MidiMessage::controllerEvent (1, 21, 127)); CHECK (d.preset() == 3);
    std::cout << "mapped CCs checked\n";

    // Program Change: what Cubase / Reaper do with PC n is set the program parameter to step n of 128
    auto* program = d.param ("Program");
    CHECK (program != nullptr);
    if (program != nullptr)
    {
        CHECK (d.p->getNumPrograms() == 128);
        for (int pc : { 2, 0, 3, 1 })
        {
            program->setValueNotifyingHost ((float) pc / 127.0f); d.idle (30);
            CHECK (d.preset() == pc);
        }
        CHECK (program->getText (2.0f / 127.0f, 64) == "Three");     // presets show by name in the DAW
        program->setValueNotifyingHost (60.0f / 127.0f); d.idle (30);
        CHECK (d.preset() == 1);                            // no such preset: stay put
        program->setValueNotifyingHost (2.0f / 127.0f); d.idle (30); CHECK (d.preset() == 2);

        // changed from inside the plugin: the DAW hears about it, and the same PC works again afterwards
        d.send (MidiMessage::controllerEvent (1, 20, 127)); d.idle();
        CHECK (d.preset() == 3 && roundToInt (program->getValue() * 127.0f) == 3);
        program->setValueNotifyingHost (2.0f / 127.0f); d.idle (30); CHECK (d.preset() == 2);
        std::cout << "program changes checked\n";
    }

    // next / previous as parameters
    auto* next = d.param ("Next preset"); auto* prev = d.param ("Previous preset");
    CHECK (next != nullptr && prev != nullptr);
    if (next != nullptr && prev != nullptr)
    {
        auto press = [&] (AudioProcessorParameter* q) { q->setValueNotifyingHost (1.0f); d.idle (30); q->setValueNotifyingHost (0.0f); d.idle (30); };
        press (next); CHECK (d.preset() == 3);
        press (next); CHECK (d.preset() == 0);
        press (prev); CHECK (d.preset() == 3);
        press (prev); CHECK (d.preset() == 2);
        std::cout << "next / previous parameters checked\n";
    }

    // saved project: comes back on its own preset, and nothing in the loading moves it
    auto saved = d.state();
    Daw again; again.run(); again.load (*saved); again.idle();
    CHECK (again.preset() == 2);
    if (auto* q = again.param ("Program")) CHECK (roundToInt (q->getValue() * 127.0f) == 2);

    std::cout << (fails == 0 ? "ALL PASSED\n" : "FAILURES\n");
    return fails;
}
