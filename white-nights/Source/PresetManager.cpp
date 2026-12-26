#include "PresetManager.h"

namespace frz
{

PresetManager::PresetManager (AudioProcessorValueTreeState& s) : state (s)
{
    if (! folder().isDirectory() || folder().getNumberOfChildFiles (File::findFiles, "*.wnpreset") == 0)
        writeFactoryPresets();
}

File PresetManager::folder()
{
    return File::getSpecialLocation (File::userApplicationDataDirectory)
             .getChildFile ("Myshkin Labs").getChildFile ("White Nights").getChildFile ("Presets");
}

StringArray PresetManager::names() const
{
    StringArray list;

    for (const auto& f : folder().findChildFiles (File::findFiles, false, "*.wnpreset"))
        list.add (f.getFileNameWithoutExtension());

    list.sortNatural();
    return list;
}

bool PresetManager::save (const String& name)
{
    if (name.trim().isEmpty())
        return false;

    XmlElement xml ("WhiteNightsPreset");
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

    if (xml == nullptr || ! xml->hasTagName ("WhiteNightsPreset"))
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
        { "01 Classic sustain", {
            { id::mode, modeLatch }, { id::speed, 0.25f }, { id::gliss, 0.0f }, { id::layers, 1 } } },

        { "02 Glide pad (Auto)", {
            { id::mode, modeAuto }, { id::speed, 0.6f }, { id::gliss, 0.8f }, { id::drift, 0.4f }, { id::width, 0.8f },
            { id::dry, 0.8f } } },

        { "03 Momentary swell", {
            { id::mode, modeMomentary }, { id::speed, 1.5f }, { id::texture, 0.7f } } },

        { "04 Stacked layers", {
            { id::mode, modeLatch }, { id::layers, 4 }, { id::speed, 1.0f }, { id::decay, 30.0f }, { id::width, 0.9f } } },

        { "05 Octave choir", {
            { id::mode, modeLatch }, { id::layers, 2 }, { id::octUp, 0.5f }, { id::octDown, 0.4f }, { id::drift, 0.5f },
            { id::width, 1.0f }, { id::speed, 0.8f } } },

        { "06 Dark drone", {
            { id::mode, modeLatch }, { id::tone, -0.7f }, { id::octDown, 0.7f }, { id::texture, 0.85f }, { id::speed, 3.0f } } },

        { "07 Whammy freeze (map Pitch to a pedal)", {
            { id::mode, modeLatch }, { id::latchTap, tapRelease }, { id::gliss, 0.15f }, { id::speed, 0.05f }, { id::drift, 0.0f } } },
    };

    for (const auto& f : factory)
    {
        XmlElement xml ("WhiteNightsPreset");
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

} // namespace frz
