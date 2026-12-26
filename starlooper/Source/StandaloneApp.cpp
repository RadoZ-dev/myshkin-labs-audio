// Our own standalone app around the plugin: opens MIDI inputs (MP-100) automatically,
// doesn't mute the input, and uses the brand look. For solo gigs without a DAW.
#include <juce_core/system/juce_TargetPlatform.h>

#if JucePlugin_Build_Standalone

#include "PluginProcessor.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

namespace looper
{
using namespace juce;

class StarLooperApp final : public JUCEApplication
{
public:
    StarLooperApp()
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

        window = std::make_unique<StandaloneFilterWindow> (brand::productName, brand::colours::background,
                                                           properties.getUserSettings(), false, String(), nullptr,
                                                           Array<StandalonePluginHolder::PluginInOuts>(),
                                                           true);     // open MIDI inputs automatically

        window->pluginHolder->getMuteInputValue().setValue (false);   // a looper needs to hear you
        window->setResizable (true, true);
        window->setVisible (true);
    }

    void shutdown() override
    {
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

} // namespace looper

juce::JUCEApplicationBase* juce_CreateApplication();
juce::JUCEApplicationBase* juce_CreateApplication()   { return new looper::StarLooperApp(); }

#endif
