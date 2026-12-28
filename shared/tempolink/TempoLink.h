#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <pluginterfaces/base/funknown.h>
#include <pluginterfaces/vst/ivstcomponent.h>
#include <cstring>

// How GuitaRack and StarLooper agree on the tempo.
//
// A VST3 host tells its plugins the tempo; there's no standard way for a plugin to tell the host. So
// StarLooper offers this small extra interface, and GuitaRack asks for it. Any other host never notices.
// Everything except find() is called on the audio thread, around processBlock.
//
// The two are separate downloads: never change this interface, add a new one with a new id instead.
namespace tempolink
{
enum RigClock : Steinberg::int32
{
    notInARig = -1,
    ownClock = 0,       // GuitaRack on its own: nobody else to follow, the loop may set the tempo
    dawStopped = 1,     // a DAW gives the tempo, but its transport stands still
    dawPlaying = 2      // follow the DAW's tempo and bars
};

struct ITempoLink : public Steinberg::FUnknown
{
    // before a block: where the tempo the plugin sees comes from
    virtual void PLUGIN_API setRigClock (Steinberg::int32 rigClock) = 0;

    // after a block: the loop's tempo, and its position in quarter notes at the end of that block.
    // Returns 0 while there's no loop.
    virtual Steinberg::int32 PLUGIN_API getLoopClock (double* bpm, double* beat) = 0;
};

inline constexpr unsigned char interfaceId[16] = { 0x4d, 0x79, 0x73, 0x68, 0x9b, 0x2e, 0x47, 0x11,
                                                   0xa6, 0x3c, 0x54, 0x65, 0x6d, 0x70, 0x6f, 0x01 };

inline bool isInterfaceId (const Steinberg::TUID id)    { return std::memcmp (id, interfaceId, 16) == 0; }

// The hosted plugin's link, or nullptr. Valid for as long as the plugin itself.
inline ITempoLink* find (juce::AudioPluginInstance& plugin)
{
    auto* client = plugin.getVST3Client();
    auto* component = client != nullptr ? client->getIComponentPtr() : nullptr;

    if (component == nullptr)
        return nullptr;

    Steinberg::TUID id;
    std::memcpy (id, interfaceId, 16);
    void* found = nullptr;

    if (component->queryInterface (id, &found) != Steinberg::kResultOk || found == nullptr)
        return nullptr;

    auto* link = static_cast<ITempoLink*> (found);
    link->release();                // it lives inside the plugin, and so does our use of it
    return link;
}
} // namespace tempolink
