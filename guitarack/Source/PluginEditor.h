#pragma once
#include "PluginProcessor.h"
#include "MainComponent.h"

namespace rack
{

class GuitaRackEditor final : public AudioProcessorEditor,
                              private Timer
{
public:
    explicit GuitaRackEditor (GuitaRackProcessor&);
    ~GuitaRackEditor() override;

    void resized() override;

private:
    void timerCallback() override;

    GuitaRackProcessor& processor;
    MainComponent main;
    TooltipWindow tooltips { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuitaRackEditor)
};

} // namespace rack
