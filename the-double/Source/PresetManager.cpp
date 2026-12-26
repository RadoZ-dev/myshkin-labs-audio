#include "PresetManager.h"

namespace dbl
{

PresetManager::PresetManager (AudioProcessorValueTreeState& s) : state (s)
{
    if (! folder().isDirectory() || folder().getNumberOfChildFiles (File::findFiles, "*.tdpreset") == 0)
        writeFactoryPresets();
}

File PresetManager::folder()
{
    return File::getSpecialLocation (File::userApplicationDataDirectory)
             .getChildFile ("Myshkin Labs").getChildFile ("The Double").getChildFile ("Presets");
}

StringArray PresetManager::names() const
{
    StringArray list;

    for (const auto& f : folder().findChildFiles (File::findFiles, false, "*.tdpreset"))
        list.add (f.getFileNameWithoutExtension());

    list.sortNatural();
    return list;
}

bool PresetManager::save (const String& name)
{
    if (name.trim().isEmpty())
        return false;

    XmlElement xml ("TheDoublePreset");
    xml.setAttribute ("name", name);

    for (auto* p : state.processor.getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (p))
            if (! isTrigger (rp->getParameterID()))
            {
                auto* e = xml.createNewChildElement ("P");
                e->setAttribute ("id", rp->getParameterID());
                e->setAttribute ("value", (double) rp->convertFrom0to1 (rp->getValue()));
            }

    folder().createDirectory();

    if (! xml.writeTo (fileFor (name)))
        return false;

    currentName = name;
    return true;
}

bool PresetManager::load (const String& name)
{
    auto xml = parseXML (fileFor (name));

    if (xml == nullptr || ! xml->hasTagName ("TheDoublePreset"))
        return false;

    for (auto* e : xml->getChildWithTagNameIterator ("P"))
        if (auto* p = state.getParameter (e->getStringAttribute ("id")))
            if (! isTrigger (p->getParameterID()))
                p->setValueNotifyingHost (p->convertTo0to1 ((float) e->getDoubleAttribute ("value")));

    currentName = name;
    return true;
}

bool PresetManager::remove (const String& name)
{
    const bool ok = fileFor (name).deleteFile();

    if (ok && currentName == name)
        currentName = {};

    return ok;
}

void PresetManager::step (int delta)
{
    const auto list = names();

    if (list.isEmpty())
        return;

    const int i = list.indexOf (currentName);
    const int next = i < 0 ? 0 : (i + delta + list.size()) % list.size();
    load (list[next]);
}

void PresetManager::writeFactoryPresets()
{
    folder().createDirectory();

    struct Factory { const char* name; std::vector<std::pair<String, float>> values; };

    const std::vector<Factory> factory
    {
        { "01 Synth lead (bends)", {} },

        { "02 Keys and bells (no bends)", {
            { id::pitchMode, pitchNotes }, { id::legato, 0 }, { id::velSens, 0.9f } } },

        { "03 Bass, octave down", {
            { id::transpose, -12 }, { id::speed, speedFast }, { id::velSens, 0.5f } } },

        { "04 Pad that swells with you", {
            { id::speed, speedSafe }, { id::dynamics, dynExpression }, { id::velSens, 0.3f }, { id::pick, 0.3f } } },

        { "05 Synth only (guitar muted)", {
            { id::dry, 0.0f } } },

        { "06 Studio accuracy", {
            { id::speed, speedSafe }, { id::pick, 0.4f } } },
    };

    for (const auto& f : factory)
    {
        XmlElement xml ("TheDoublePreset");
        xml.setAttribute ("name", f.name);

        // start from the defaults, then apply the preset's own values
        for (auto* p : state.processor.getParameters())
            if (auto* rp = dynamic_cast<RangedAudioParameter*> (p))
                if (! isTrigger (rp->getParameterID()))
                {
                    float value = rp->convertFrom0to1 (rp->getDefaultValue());

                    for (const auto& [pid, v] : f.values)
                        if (pid == rp->getParameterID())
                            value = v;

                    auto* e = xml.createNewChildElement ("P");
                    e->setAttribute ("id", rp->getParameterID());
                    e->setAttribute ("value", (double) value);
                }

        xml.writeTo (fileFor (f.name));
    }
}

} // namespace dbl
