#include "PresetManager.h"

namespace looper
{

PresetManager::PresetManager (AudioProcessorValueTreeState& s) : state (s)
{
    if (! folder().isDirectory() || folder().getNumberOfChildFiles (File::findFiles, "*.slpreset") == 0)
        writeFactoryPresets();
}

File PresetManager::folder()
{
    return File::getSpecialLocation (File::userApplicationDataDirectory)
             .getChildFile ("Myshkin Labs").getChildFile ("StarLooper").getChildFile ("Presets");
}

StringArray PresetManager::names() const
{
    StringArray list;

    for (const auto& f : folder().findChildFiles (File::findFiles, false, "*.slpreset"))
        list.add (f.getFileNameWithoutExtension());

    list.sortNatural();
    return list;
}

bool PresetManager::save (const String& name)
{
    if (name.trim().isEmpty())
        return false;

    XmlElement xml ("StarLooperPreset");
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

    if (xml == nullptr || ! xml->hasTagName ("StarLooperPreset"))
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

    auto t = [] (int k, const char* n) { return id::track (k, n); };

    const std::vector<Factory> factory
    {
        { "01 Parallel - all loops together", {
            { id::playMode, modeParallel }, { id::sync, 1 } } },

        { "02 Serial - song sections", {
            { id::playMode, modeSerial }, { id::switchMode, switchLoopEnd } } },

        { "03 Chain - verse chorus bridge", {
            { id::playMode, modeChain },
            { t (0, "repeats"), 4 }, { t (1, "repeats"), 4 }, { t (2, "repeats"), 2 } } },

        { "04 Beatbox + guitar", {
            { id::playMode, modeParallel },
            { id::tempoSrc, 1 },
            { t (0, "input"), inSecond }, { t (0, "recAction"), recToDub },
            { t (1, "input"), inFirst },  { t (2, "input"), inFirst }, { t (2, "measure"), measAuto } } },

        { "05 Ambient swells", {
            { id::playMode, modeParallel }, { id::fade, 4.0f }, { id::sync, 0 },
            { t (0, "startMode"), startFadeIn }, { t (0, "stopMode"), stopFadeOut },
            { t (1, "startMode"), startFadeIn }, { t (1, "stopMode"), stopFadeOut }, { t (1, "reverse"), 1 },
            { t (2, "startMode"), startFadeIn }, { t (2, "stopMode"), stopFadeOut }, { t (2, "pan"), -0.6f } } },
    };

    for (const auto& f : factory)
    {
        XmlElement xml ("StarLooperPreset");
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

} // namespace looper
