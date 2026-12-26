// Our own standalone app around the plugin, so we can open MIDI inputs automatically,
// skip JUCE's "input muted" banner, use the brand look and import the old app's session.
#include <juce_core/system/juce_TargetPlatform.h>

#if JucePlugin_Build_Standalone

#include "PluginProcessor.h"
#include "MainComponent.h"
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

namespace rack
{
using namespace juce;

class GuitaRackApp final : public JUCEApplication
{
public:
    GuitaRackApp()
    {
        PropertiesFile::Options o;
        o.applicationName     = brand::productName;
        o.filenameSuffix      = ".settings";
        o.osxLibrarySubFolder = "Application Support";
       #if JUCE_LINUX || JUCE_BSD
        o.folderName          = "~/.config";
       #endif
        properties.setStorageParameters (o);
    }

    const String getApplicationName() override              { return brand::productName; }
    const String getApplicationVersion() override           { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override              { return false; }

    void initialise (const String&) override
    {
        LookAndFeel::setDefaultLookAndFeel (&lookAndFeel.get());

        auto* settings = properties.getUserSettings();
        const bool firstRun = ! settings->containsKey ("filterState");

        window = std::make_unique<StandaloneFilterWindow> (brand::productName, brand::colours::background,
                                                           settings, false, String(), nullptr,
                                                           Array<StandalonePluginHolder::PluginInOuts>(),
                                                           true);     // open MIDI inputs (MP-100) automatically

        auto& holder = *window->pluginHolder;
        holder.getMuteInputValue().setValue (false);    // it's a guitar rig: we want to hear the input

        showStandaloneAudioSettings = [] {
            if (auto* h = StandalonePluginHolder::getInstance())
                h->showAudioSettingsDialog();
        };

        // First launch of the new app: bring over the old GuitarRack app's session
        if (firstRun)
            if (auto* proc = dynamic_cast<GuitaRackProcessor*> (holder.processor.get()))
                if (Engine::legacySessionFile().existsAsFile())
                    if (auto xml = parseXML (Engine::legacySessionFile()))
                        proc->setStateInformationFromXml (*xml);

        window->setResizable (true, true);
        window->setVisible (true);
    }

    void shutdown() override
    {
        showStandaloneAudioSettings = nullptr;
        window = nullptr;
        properties.saveIfNeeded();
        LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    void systemRequestedQuit() override
    {
        if (window != nullptr)
            window->pluginHolder->savePluginState();

        if (ModalComponentManager::getInstance()->cancelAllModalComponents())
            Timer::callAfterDelay (100, [] { if (auto* app = JUCEApplicationBase::getInstance()) app->systemRequestedQuit(); });
        else
            quit();
    }

private:
    SharedResourcePointer<brand::LookAndFeel> lookAndFeel;
    ApplicationProperties properties;
    std::unique_ptr<StandaloneFilterWindow> window;
};

} // namespace rack

juce::JUCEApplicationBase* juce_CreateApplication();
juce::JUCEApplicationBase* juce_CreateApplication()   { return new rack::GuitaRackApp(); }

#endif
