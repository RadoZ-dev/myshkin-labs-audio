#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

// Presets as MIDI programs, for every Myshkin Labs plugin: Program Change n loads preset n + 1.
//
// VST3 has no Program Change message. A DAW can only deliver one through the plugin's program list,
// whose length has to stay the same, so there are always 128 programs whatever the number of presets.
// Loading happens on the message thread (poll), because presets are files.
namespace mysh
{
class ProgramList
{
public:
    static constexpr int size = 128, none = size - 1;       // "none": settings that aren't a preset

    int current() const
    {
        const int w = wanted.load();
        return w >= 0 ? w : now.load();
    }

    // message thread: a project was loaded. A program asked for before that no longer counts
    void restored (const juce::StringArray& names, const juce::String& currentName)
    {
        wanted = -1;
        refresh (names, currentName);
    }

    // any thread. Numbers without a preset are ignored
    void select (int program)
    {
        if (juce::isPositiveAndBelow (program, count.load()) && program != none)
            wanted = program;
    }

    juce::String name (int program) const
    {
        const juce::ScopedLock sl (lock);
        return program < list.size() && program != none ? list[program] : juce::String (program == none ? "(no preset)" : "-");
    }

    // message thread: after loading a project, and whenever the presets may have changed
    void refresh (const juce::StringArray& names, const juce::String& currentName)
    {
        const juce::ScopedLock sl (lock);
        list = names;
        shown = currentName;
        count = juce::jmin (none, names.size());
        const int i = currentName.isEmpty() ? -1 : names.indexOf (currentName);
        now = juce::isPositiveAndBelow (i, none) ? i : none;
    }

    // message thread, from a timer. PresetSource: names(), current(), load (name).
    // Returns true if a preset was loaded; keeps the DAW's program display up to date.
    template <class PresetSource>
    bool poll (PresetSource& presets, juce::AudioProcessor& owner)
    {
        bool loaded = false;

        if (const int w = wanted.exchange (-1); w >= 0)
        {
            const auto names = presets.names();
            loaded = w < names.size() && presets.load (names[w]);
            refresh (names, presets.current());
        }
        else if (presets.current() != shown)
        {
            refresh (presets.names(), presets.current());
        }

        if (const int n = now.load(); n != reported)
        {
            reported = n;
            owner.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withProgramChanged (true));
        }

        return loaded;
    }

private:
    std::atomic<int> wanted { -1 }, now { none }, count { 0 };
    int reported = none;
    juce::CriticalSection lock;
    juce::StringArray list;
    juce::String shown;
};
} // namespace mysh
