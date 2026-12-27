#include "PluginEditor.h"

namespace rack
{

GuitaRackEditor::GuitaRackEditor (GuitaRackProcessor& p)
    : AudioProcessorEditor (p), processor (p), main (p.engine)
{
    setLookAndFeel (&p.lookAndFeel.get());      // children (and our dialogs) inherit it
    addAndMakeVisible (main);
    setResizable (true, true);
    setResizeLimits (1140, 600, 3200, 2000);
    setSize (1240, 760);
    startTimer (300);
}

GuitaRackEditor::~GuitaRackEditor()
{
    setLookAndFeel (nullptr);
}

void GuitaRackEditor::resized()
{
    main.setBounds (getLocalBounds());
}

void GuitaRackEditor::timerCallback()
{
    // show what couldn't be restored (missing plugins etc.), once
    const auto warnings = processor.takeRestoreWarnings();

    if (! warnings.isEmpty())
        main.showWarnings (warnings);
}

} // namespace rack
