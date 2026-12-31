#pragma once
#include <juce_audio_utils/juce_audio_utils.h>

namespace rack
{
using namespace juce;

// One plugin parameter moved by a step sequencer.
struct SeqTarget
{
    int section = 0, slot = 0, param = 0;       // slot: Slot::uid, so moving plugins around is fine
    std::atomic<float> lo { 0.0f }, hi { 1.0f };
    std::atomic<float> rest { -1.0f };          // where the knob was before; it goes back there. -1 = not moving it now
    float sent = -1.0f;                         // audio thread
};

// A row of values in time with the tempo. Belongs to a preset; a preset can have any number of them.
struct StepSequencer
{
    static constexpr int maxSteps = 32;
    enum Direction { forwards = 0, backwards, pingPong, randomStep };
    static const StringArray& rateNames();
    static double rateBeats (int rate);

    StepSequencer()     { for (auto& v : values) v = 0.0f; }

    std::atomic<bool>  on { true };
    std::atomic<int>   steps { 16 }, rate { 6 }, direction { forwards };
    std::atomic<float> glide { 0.0f };          // part of a step spent moving to the new value
    std::array<std::atomic<float>, maxSteps> values;
    std::vector<std::unique_ptr<SeqTarget>> targets;
    std::atomic<int>   shownStep { -1 };        // for the screen
    std::atomic<bool>  toNotes { false };       // screen: drawing lands on notes, when the knob is a frequency
    std::atomic<bool>  restart { false };
    double start = 0.0;                         // audio thread: beat of the first step

    int   indexAt (int64 count) const;          // which step plays, for a running count
    float valueAt (double beat, int* step = nullptr) const;

    std::unique_ptr<XmlElement> toXml() const;
    static std::unique_ptr<StepSequencer> fromXml (const XmlElement&);
};
} // namespace rack
