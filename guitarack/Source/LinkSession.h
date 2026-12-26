#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>

// Thin wrapper around Ableton Link. It lives in its own .cpp so that Link's
// networking headers (asio, windows.h) never meet JUCE's headers.
class LinkSession
{
public:
    explicit LinkSession (double initialBpm);
    ~LinkSession();

    // any thread
    void setEnabled (bool);
    bool isEnabled() const;
    std::size_t numPeers() const;

    // ---- audio thread only ----
    struct Beat { double bpm, beat; };

    // latencyMicros: how long until the first sample of this callback reaches the speakers
    void beginAudio (std::int64_t latencyMicros);
    Beat beatAt (double secondsIntoCallback) const;     // 4-beat bars
    void requestTempo (double bpm);                     // applied in endAudio()
    void endAudio();

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
