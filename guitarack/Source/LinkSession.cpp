#include "LinkSession.h"
#include <ableton/Link.hpp>
#include <optional>

struct LinkSession::Impl
{
    explicit Impl (double bpm) : link (bpm) {}

    ableton::Link link;
    std::optional<ableton::Link::SessionState> state;
    std::chrono::microseconds start { 0 };
    double pendingBpm = -1.0;
};

LinkSession::LinkSession (double bpm) : impl (std::make_unique<Impl> (bpm)) {}
LinkSession::~LinkSession()   { impl->link.enable (false); }

void LinkSession::setEnabled (bool e)        { impl->link.enable (e); }
bool LinkSession::isEnabled() const          { return impl->link.isEnabled(); }
std::size_t LinkSession::numPeers() const    { return impl->link.numPeers(); }

void LinkSession::beginAudio (std::int64_t latencyMicros)
{
    impl->state = impl->link.captureAudioSessionState();
    impl->start = impl->link.clock().micros() + std::chrono::microseconds (latencyMicros);
    impl->pendingBpm = -1.0;
}

LinkSession::Beat LinkSession::beatAt (double seconds) const
{
    const auto t = impl->start + std::chrono::microseconds ((std::int64_t) (seconds * 1.0e6));
    return { impl->state->tempo(), impl->state->beatAtTime (t, 4.0) };
}

void LinkSession::requestTempo (double bpm)  { impl->pendingBpm = bpm; }

void LinkSession::endAudio()
{
    if (impl->pendingBpm > 0.0 && impl->state.has_value())
    {
        impl->state->setTempo (impl->pendingBpm, impl->start);
        impl->link.commitAudioSessionState (*impl->state);
    }

    impl->state.reset();
}
