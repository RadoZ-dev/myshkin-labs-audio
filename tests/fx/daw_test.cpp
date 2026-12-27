// Loads every plugin's real VST3 through a VST3 host and controls it like a DAW does: Program Changes
// through the program parameter, CCs and notes as VST3 events. Arguments: the .vst3 files.
#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>
using namespace juce;

static int fails = 0;
#define CHECK(c) do { if (! (c)) { ++fails; std::cout << "  FAIL line " << __LINE__ << ": " #c "\n"; } } while (0)

struct Daw
{
    std::unique_ptr<AudioPluginInstance> p; AudioBuffer<float> io; MidiBuffer midi; std::unique_ptr<XmlElement> outer; MemoryBlock inner; float peak = 0;
    explicit Daw (const String& path)
    {
        VST3PluginFormat fmt; OwnedArray<PluginDescription> found; String err;
        fmt.findAllTypesForFile (found, path);
        if (! found.isEmpty()) p = fmt.createInstanceFromDescription (*found[0], 48000.0, 64, err);
        if (p == nullptr) { std::cout << "can't load " << path << ": " << err << "\n"; std::exit (1); }
        p->prepareToPlay (48000.0, 64); io.setSize (jmax (4, p->getTotalNumInputChannels(), p->getTotalNumOutputChannels()), 64);
    }
    void run (int blocks = 4, float in = 0.0f)
    {
        peak = 0;
        for (int i = 0; i < blocks; ++i) { io.clear(); if (in > 0) for (int k = 0; k < 64; ++k, ++t) for (int c = 0; c < 2; ++c) io.setSample (c, k, in * (float) std::sin (t * 0.03)); p->processBlock (io, midi); midi.clear(); peak = jmax (peak, io.getMagnitude (0, 0, 64)); }
    }
    int64 t = 0;
    void idle (int ms = 60)     { MessageManager::getInstance()->runDispatchLoopUntil (ms); run(); }
    std::unique_ptr<XmlElement> state()
    {
        MemoryBlock mb; p->getStateInformation (mb); outer = AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
        inner.reset(); inner.fromBase64Encoding (outer->getChildByName ("IComponent")->getAllSubText());
        return AudioProcessor::getXmlFromBinary (inner.getData(), (int) inner.getSize());
    }
    void load (const XmlElement& x)
    {
        state(); const auto used = 8 + (size_t) ByteOrder::littleEndianInt (addBytesToPointer (inner.getData(), 4)); MemoryBlock b, whole; AudioProcessor::copyXmlToBinary (x, b);
        b.append (addBytesToPointer (inner.getData(), used), inner.getSize() - used); auto* c = outer->getChildByName ("IComponent"); c->deleteAllTextElements(); c->addTextElement (b.toBase64Encoding());
        AudioProcessor::copyXmlToBinary (*outer, whole); p->setStateInformation (whole.getData(), (int) whole.getSize()); idle (150);
    }
    String preset()             { return state()->getStringAttribute ("preset"); }
    AudioProcessorParameter* param (const String& n)    { for (auto* q : p->getParameters()) if (q->getName (64) == n) return q; return nullptr; }
};

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI init;
    for (int a = 1; a < argc; ++a)
    {
        const String path (argv[a]); const auto name = File (path).getFileNameWithoutExtension(); const int before = fails;
        Daw d (path); d.idle();
        auto* prog = d.param ("Program"); CHECK (prog != nullptr); if (prog == nullptr) continue;
        CHECK (d.preset().isEmpty());                           // loading the plugin loads no preset by itself
        String seen[3];
        for (int pc : { 2, 0, 1 }) { prog->setValueNotifyingHost ((float) pc / 127.0f); d.idle(); seen[pc] = d.preset(); CHECK (seen[pc].isNotEmpty() && prog->getText ((float) pc / 127.0f, 64) == seen[pc]); }
        CHECK (seen[0] != seen[1] && seen[1] != seen[2]);

        // CC 30 = next preset, by the plugin's own MIDI learn
        auto x = d.state(); const bool looper = x->hasAttribute ("midiMap"); const String attr = looper ? "midiMap" : "switchMap";
        auto map = StringArray::fromTokens (x->getStringAttribute (attr), " ", {}); int next = looper ? map.size() - 2 : -1;
        if (! looper) { for (int i = 0; i < map.size(); ++i) { auto y = std::make_unique<XmlElement> (*x); auto m2 = map; m2.set (i, String ((1 << 16) | 30)); y->setAttribute (attr, m2.joinIntoString (" ")); Daw t (path); t.load (*y); const auto was = t.preset(); t.midi.addEvent (MidiMessage::controllerEvent (1, 30, 127), 0); t.run(); t.idle(); if (t.preset() != was) { CHECK (t.preset() == seen[2]); next = i; break; } } CHECK (next >= 0); }
        else { map.set (next, String ((1 << 16) | 30)); x->setAttribute (attr, map.joinIntoString (" ")); d.load (*x); d.midi.addEvent (MidiMessage::controllerEvent (1, 30, 127), 0); d.run(); d.idle(); CHECK (d.preset() == seen[2]); }

        // as a parameter
        prog->setValueNotifyingHost (0.0f); d.idle(); auto* step = d.param ("Next preset"); if (step == nullptr) for (auto* q : d.p->getParameters()) if (q->getName (64).containsIgnoreCase ("next preset")) step = q;
        CHECK (step != nullptr); if (step != nullptr) { step->setValueNotifyingHost (1.0f); d.idle(); d.idle(); CHECK (d.preset() == seen[1]); }

        // a saved project keeps settings changed after the preset was loaded
        auto saved = d.state(); XmlElement* e = nullptr; for (auto* c : saved->getChildIterator()) if ((c->getStringAttribute ("id") == "dry" && name != "StarLooper") || (name == "StarLooper" && c->getStringAttribute ("id") == "loopsLevel") || c->getStringAttribute ("id") == "mix") e = c;
        if (e != nullptr) { e->setAttribute ("value", 0.123); Daw q (path); q.load (*saved); q.idle (150); auto z = q.state(); double v = 0; for (auto* c : z->getChildIterator()) if (c->getStringAttribute ("id") == e->getStringAttribute ("id")) v = c->getDoubleAttribute ("value"); CHECK (std::abs (v - 0.123) < 0.006 && q.preset() == seen[1]); }

        if (name == "Raskol")       // the pads: notes as VST3 events
        {
            Daw r (path); r.param ("Guitar")->setValueNotifyingHost (0.0f); r.param ("Record")->setValueNotifyingHost (1.0f); r.idle(); r.run (400, 0.4f); r.param ("Record")->setValueNotifyingHost (0.0f); r.idle(); r.run (100);
            CHECK (r.peak < 1e-4f); r.midi.addEvent (MidiMessage::noteOn (1, 36, 1.0f), 5); r.run (50); CHECK (r.peak > 0.1f); r.midi.addEvent (MidiMessage::noteOff (1, 36), 5); r.run (30); r.run (30); CHECK (r.peak < 1e-4f);
            r.param ("Play backwards (while held)")->setValueNotifyingHost (1.0f); r.run (50); CHECK (r.peak > 0.1f); r.param ("Play backwards (while held)")->setValueNotifyingHost (0.0f); r.idle(); r.run (30); r.run (30); CHECK (r.peak < 1e-4f);
        }
        // a Program Change just before a project is opened mustn't replace what's in the project
        { auto keep = d.state(); const auto was = d.preset(); Daw q (path); q.param ("Program")->setValueNotifyingHost (2.0f / 127.0f); MemoryBlock none; q.load (*keep); q.idle (150); CHECK (q.preset() == was); }
        std::cout << name << (fails == before ? ": ok" : ": PROBLEMS") << "\n";
    }
    std::cout << (fails == 0 ? "ALL PASSED\n" : "FAILURES\n");
    return fails;
}
