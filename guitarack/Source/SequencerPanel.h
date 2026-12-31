#pragma once
#include "Engine.h"
#include "KnobText.h"
#include "Brand.h"

namespace rack
{

// The step sequencers of the preset on screen: pick one, draw its steps, choose what it moves.
class SequencerPanel final : public Component
{
public:
    SequencerPanel (Engine&, std::function<void (const String&)> status);
    ~SequencerPanel() override;

    void refresh();             // from the main window's timer
    void paint (Graphics&) override;
    void resized() override;

    // What a fader shows: the plugin's own text for the value and, for a frequency, the nearest note.
    struct Reading { String value, note; };
    static Reading reading (const String& pluginText, const String& unit);
    Reading readingAt (int step);           // empty when the sequencer has no knob

    // Exact values, next to drawing. type: a value the way the plugin writes it, or a note.
    bool type (int step, const String&);
    void nudge (int step, int clicks, bool fine = false);       // a semitone, a choice or 1 %
    void snapToNotes();

private:
    struct Bars;
    struct TargetRow;
    StepSequencer* current();
    SeqTarget* readTarget();    // the knob whose values are on the faders
    void rebuild();
    void showWhichIsRead();
    void showAssignMenu();
    void showShapeMenu();
    void beginTouch();
    void checkTouch();
    void assign (int section, int uid, int param);

    Engine& engine;
    std::function<void (const String&)> setStatus;
    int chosen = 0, readIndex = 0, shownPreset = -1, shownCount = -1;
    size_t shownTargets = 0;
    uint32 lastChange = 0xffffffff;

    OwnedArray<TextButton> tabs;
    TextButton addBtn { "+ Sequencer" }, onBtn { "On" }, removeBtn { "Remove" }, shapeBtn { "Shape..." }, assignBtn { "+ Assign to a knob..." }, notesBtn { "Notes" };
    Slider steps, glide;
    ComboBox rate, direction;
    std::unique_ptr<Bars> bars;
    OwnedArray<TargetRow> rows;
    Viewport view;
    Component rowHolder;
    Rectangle<int> tabArea;

    // "move a knob": every parameter's value when we started watching
    struct Watched { int section, uid; std::vector<float> values; };
    std::vector<Watched> watched;
    bool touching = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SequencerPanel)
};

} // namespace rack
