#pragma once
#include "Params.h"

namespace looper
{

// Presets hold settings only (modes, inputs, lengths, levels...), never recorded audio,
// so you can switch the way loops behave without losing what you've played.
class PresetManager
{
public:
    explicit PresetManager (AudioProcessorValueTreeState&);

    static File folder();
    StringArray names() const;
    String current() const              { return currentName; }

    bool save (const String& name);
    bool load (const String& name);
    bool remove (const String& name);
    void step (int delta);              // next / previous, wraps around

    void setCurrentNameOnly (const String& n)   { currentName = n; }

private:
    void writeFactoryPresets();
    File fileFor (const String& name) const     { return folder().getChildFile (File::createLegalFileName (name) + ".slpreset"); }

    AudioProcessorValueTreeState& state;
    String currentName;
};

} // namespace looper
