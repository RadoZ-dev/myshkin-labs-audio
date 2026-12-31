#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <map>
#include <memory>
#include <vector>

// The recordings: read from disk on a thread of their own, kept in memory while they may be needed.
namespace thm
{
using namespace juce;

struct Tape
{
    static constexpr int columns = 1000;            // of the picture
    static constexpr double maxMinutes = 20.0;

    String path, error;                             // error: couldn't be read
    AudioBuffer<float> audio;                       // always two channels
    double rate = 48000.0;
    bool cut = false;                               // longer than maxMinutes: only its beginning is here
    std::array<float, columns> peaks {};

    int length() const          { return error.isEmpty() ? audio.getNumSamples() : 0; }
    double seconds() const      { return length() / rate; }

    static std::shared_ptr<const Tape> read (AudioFormatManager&, const String& path, const std::function<bool()>& shouldStop);
};

class Library final : private Thread
{
public:
    Library();
    ~Library() override;

    // Message thread: the ones worth having, most urgent first. Everything else is forgotten.
    void want (const StringArray& paths);
    std::shared_ptr<const Tape> get (const String& path) const;         // null: not read yet
    String wildcard() const     { return formats.getWildcardForAllFormats(); }

private:
    void run() override;

    AudioFormatManager formats;
    CriticalSection lock;
    StringArray wanted;
    std::map<String, std::shared_ptr<const Tape>> tapes;
};
} // namespace thm
