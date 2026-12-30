#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <pluginterfaces/base/funknown.h>
#include <pluginterfaces/vst/ivstcomponent.h>
#include <atomic>
#include <cstring>

// GuitaRack's FX loop: the effects in it are for a plugin's own sound, and the guitar goes around them.
// So the plugin has to leave the guitar out, whatever its GUITAR knob, a preset or its on/off switch say.
// Like TempoLink, this is a small extra VST3 interface that other hosts never notice, and it must never change.
namespace fxloop
{
struct IFxLoop : public Steinberg::FUnknown
{
    // audio thread, before a block: 1 = only your own sound, please
    virtual void PLUGIN_API setWetOnly (Steinberg::int32 wetOnly) = 0;
};

inline constexpr unsigned char interfaceId[16] = { 0x4d, 0x79, 0x73, 0x68, 0x51, 0xc7, 0x4e, 0x0a,
                                                   0x9d, 0x18, 0x46, 0x78, 0x4c, 0x6f, 0x6f, 0x01 };

// The plugin's side: a member of the processor, which hands queries on to it.
class Link final : public IFxLoop
{
public:
    Steinberg::tresult PLUGIN_API queryInterface (const Steinberg::TUID id, void** obj) override
    {
        const bool ours = std::memcmp (id, interfaceId, 16) == 0;
        *obj = ours ? static_cast<IFxLoop*> (this) : nullptr;
        return ours ? Steinberg::kResultOk : Steinberg::kNoInterface;
    }

    Steinberg::uint32 PLUGIN_API addRef() override              { return 1; }       // lives as long as the plugin
    Steinberg::uint32 PLUGIN_API release() override             { return 1; }
    void PLUGIN_API setWetOnly (Steinberg::int32 w) override    { on = w != 0; }

    bool wetOnly() const                                        { return on.load (std::memory_order_relaxed); }

private:
    std::atomic<bool> on { false };
};

// GuitaRack's side: the hosted plugin's link, or nullptr. Valid for as long as the plugin itself.
inline IFxLoop* find (juce::AudioPluginInstance& plugin)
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

    auto* link = static_cast<IFxLoop*> (found);
    link->release();
    return link;
}
} // namespace fxloop
