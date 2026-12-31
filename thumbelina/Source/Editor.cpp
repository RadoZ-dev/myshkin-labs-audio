#include "Plugin.h"
#include "Drawing.h"

namespace thm
{
using namespace brand;

static String clock (double s)
{
    const int t = (int) jmax (0.0, s);
    return String (t / 60) + ":" + String (t % 60).paddedLeft ('0', 2);
}

//==============================================================================
class MachineView final : public Component
{
public:
    explicit MachineView (Thumbelina& p) : proc (p)     { setInterceptsMouseClicks (false, false); }

    void update()
    {
        const float speed = proc.player.uiSpeed.load();
        angle = std::fmod (angle + 0.13f * jlimit (-3.0f, 3.0f, speed), MathConstants<float>::twoPi);
        open += 0.12f * (jmin (1.0f, std::abs (speed) * 1.5f) - open);
        light = jmax (jmin (1.0f, proc.player.uiLevel.exchange (0.0f) * 1.6f), light * 0.86f);
        sway = std::sin ((float) Time::getMillisecondCounter() * 0.0011f) * open;
        repaint();
    }

    void paint (Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (colours::panel.withAlpha (0.88f));
        g.fillRoundedRectangle (r, 12.0f);

        const float size = jmin (r.getHeight() * 0.88f, r.getWidth() * 0.27f), y = r.getHeight() * 0.48f;
        const Point<float> a (r.getX() + r.getWidth() * 0.19f, y), b (r.getRight() - r.getWidth() * 0.19f, y);
        const float ground = r.getBottom() - 18.0f, done = proc.player.uiPosition.load();

        // the tape runs from one shell to the other, behind the flower
        Path tape;
        const float ra = size * 0.5f * (1.0f - 0.26f * done), rb = size * 0.5f * (0.74f + 0.26f * done);
        tape.startNewSubPath (a.x, a.y + ra - 1.0f);
        tape.lineTo (r.getCentreX() - 40.0f, ground - 5.0f);
        tape.lineTo (r.getCentreX() + 40.0f, ground - 5.0f);
        tape.lineTo (b.x, b.y + rb - 1.0f);
        g.setColour (Colour (0xff4a372d));
        g.strokePath (tape, PathStrokeType (3.0f));

        drawWalnut (g, a, size, angle, 1.0f - done);
        drawWalnut (g, b, size, angle + 0.9f, done);
        drawFlower (g, { r.getCentreX(), ground }, r.getHeight() * 0.94f, open, light, sway);

        g.setColour (colours::line);
        g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
    }

private:
    Thumbelina& proc;
    float angle = 0.0f, open = 0.0f, light = 0.0f, sway = 0.0f;
};

//==============================================================================
// The recording. Click: go there. Drag the two markers: the part that's played.
class WaveView final : public Component,
                       public SettableTooltipClient
{
public:
    explicit WaveView (Thumbelina& p) : proc (p)
    {
        setTooltip ("Click: play from there.  Drag the green and amber markers: the part that's played.  Double-click: the whole tape");
    }

    void paint (Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (colours::panel.withAlpha (0.88f));
        g.fillRoundedRectangle (r, 10.0f);
        const auto w = wave();
        const auto tape = proc.loaded();
        const auto all = proc.tapes();
        const int i = proc.chosen();
        const bool there = isPositiveAndBelow (i, (int) all.size());
        const auto name = there ? File::createFileWithoutCheckingPath (all[(size_t) i].path).getFileName() : String();

        if (tape == nullptr || tape->length() == 0)
        {
            const bool bad = tape != nullptr && there;
            drawGlowText (g, bad ? "This tape " + (tape->error == "not found" ? String ("is missing") : tape->error) : there ? String ("Threading the tape...") : String ("Drop recordings here"),
                          w.withTrimmedBottom (w.getHeight() * 0.35f), display (26.0f), bad ? colours::amber : colours::dim, Justification::centred, 0.2f);
            g.setColour (colours::dim);
            g.setFont (ui (13.0f));
            g.drawText (bad ? all[(size_t) i].path : there ? name : all.empty() ? String ("or press Add: WAV, AIFF, FLAC, OGG, MP3") : "There is no tape " + String (i + 1),
                        w.withTrimmedTop (w.getHeight() * 0.6f), Justification::centredTop);
        }
        else
        {
            const float s = jmin (proc.value (id::start), proc.value (id::end)), e = jmax (proc.value (id::start), proc.value (id::end));
            const float mid = w.getCentreY(), played = proc.player.uiPosition.load();
            const int n = (int) w.getWidth();

            for (int x = 0; x < n; ++x)
            {
                const float t = (float) x / (float) n;
                const int c0 = (int) (t * Tape::columns), c1 = jmax (c0 + 1, (int) ((float) (x + 1) / (float) n * Tape::columns));
                float v = 0.0f;
                for (int c = c0; c < jmin (c1, (int) Tape::columns); ++c) v = jmax (v, tape->peaks[(size_t) c]);
                const float h = jmax (1.0f, jmin (1.0f, v) * w.getHeight() * 0.94f);
                const bool in = t >= s && t < e;
                g.setColour (in ? colours::neon.withAlpha (t < played ? 0.95f : 0.6f) : colours::dim.withAlpha (0.25f));
                g.fillRect (w.getX() + (float) x, mid - h * 0.5f, 1.0f, h);
            }

            for (int m = 0; m < 2; ++m)
            {
                const float x = w.getX() + w.getWidth() * (m == 0 ? s : e);
                g.setColour (m == 0 ? colours::green : colours::amber);
                g.fillRect (x - 1.0f, w.getY(), 2.0f, w.getHeight());
                Path flag;
                const float d = m == 0 ? 9.0f : -9.0f;
                flag.addTriangle (x, w.getY(), x + d, w.getY() + 5.0f, x, w.getY() + 10.0f);
                g.fillPath (flag);
            }

            g.setColour (Colours::white);
            g.fillRect (w.getX() + w.getWidth() * played - 0.75f, w.getY(), 1.5f, w.getHeight());

            auto line = r.reduced (12.0f, 5.0f).removeFromBottom (15.0f);
            g.setFont (ui (12.5f));
            g.setColour (colours::text.withAlpha (0.85f));
            g.drawText (name + (tape->cut ? "   (the first " + String (roundToInt (Tape::maxMinutes)) + " minutes)" : String()), line.withTrimmedRight (170.0f), Justification::centredLeft);
            g.setColour (colours::dim);
            g.drawText (clock (played * tape->seconds()) + " / " + clock (tape->seconds()) + "    part: " + String ((e - s) * tape->seconds(), 2) + " s", line, Justification::centredRight);
        }

        g.setColour (dropping ? colours::neon : colours::line);
        g.drawRoundedRectangle (r.reduced (dropping ? 1.5f : 0.5f), 10.0f, dropping ? 3.0f : 1.0f);
    }

    void mouseDown (const MouseEvent& m) override
    {
        dragging = nullptr;

        if (proc.loaded() == nullptr || proc.loaded()->length() == 0)
            return;

        const float ds = std::abs (m.position.x - xOf (proc.value (id::start))), de = std::abs (m.position.x - xOf (proc.value (id::end)));

        if (jmin (ds, de) < 8.0f)
        {
            // both in one place: take the one that has room to move
            dragging = std::abs (ds - de) < 0.5f ? (m.position.x > wave().getCentreX() ? id::start : id::end) : ds < de ? id::start : id::end;
            proc.params.getParameter (dragging)->beginChangeGesture();
        }
        else
        {
            proc.player.seek (at (m.position.x));
        }
    }

    void mouseDrag (const MouseEvent& m) override
    {
        if (dragging == nullptr)
            return;

        const float v = at (m.position.x);
        proc.setParameter (dragging, dragging == id::start ? jmin (v, proc.value (id::end)) : jmax (v, proc.value (id::start)));
    }

    void mouseUp (const MouseEvent&) override
    {
        if (dragging != nullptr)
            proc.params.getParameter (dragging)->endChangeGesture();

        dragging = nullptr;
    }

    void mouseDoubleClick (const MouseEvent&) override
    {
        proc.setParameter (id::start, 0.0f);
        proc.setParameter (id::end, 1.0f);
    }

    void mouseMove (const MouseEvent& m) override
    {
        const bool onMarker = proc.loaded() != nullptr && jmin (std::abs (m.position.x - xOf (proc.value (id::start))), std::abs (m.position.x - xOf (proc.value (id::end)))) < 8.0f;
        setMouseCursor (onMarker ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor);
    }

    bool dropping = false;

private:
    Rectangle<float> wave() const       { return getLocalBounds().toFloat().reduced (12.0f, 7.0f).withTrimmedBottom (17.0f); }
    float xOf (float v) const           { return wave().getX() + wave().getWidth() * v; }
    float at (float x) const            { return jlimit (0.0f, 1.0f, (x - wave().getX()) / wave().getWidth()); }

    Thumbelina& proc;
    const char* dragging = nullptr;
};

//==============================================================================
class ThumbelinaEditor final : public mysh::EditorBase,
                               public FileDragAndDropTarget
{
public:
    explicit ThumbelinaEditor (Thumbelina& p) : EditorBase (p), proc (p), machine (p), wave (p)
    {
        for (auto* c : std::initializer_list<Component*> { &machine, &wave, &list, &addButton, &removeButton })
            addAndMakeVisible (*c);

        on      = &addSwitch (Thumbelina::swOn, "ON", "On / off. The tape keeps running, unheard", colours::neon);
        play    = &addSwitch (Thumbelina::swPlay, "PLAY", "Start and stop. It goes on from where it stopped", colours::green);
        held    = &addSwitch (Thumbelina::swHeld, "WHILE HELD", "Plays from the top for as long as you hold it", colours::green);
        restart = &addSwitch (Thumbelina::swRestart, "FROM THE TOP", "Back to the start marker, and play", colours::green);
        prev    = &addSwitch (Thumbelina::swPrev, "<  TAPE", "The tape before this one", colours::neon);
        next    = &addSwitch (Thumbelina::swNext, "TAPE  >", "The next tape", colours::neon);
        reverse = &addSwitch (Thumbelina::swReverse, "BACKWARDS", "Turn the tape round where it is", colours::purple);
        atEnd   = &addChoices (id::atEnd, { "Loop", "Stop", "Next tape" }, { "At the end, start again", "At the end, stop", "At the end, put the next tape in and go on" }, colours::royal);

        const auto n = colours::neon, v = colours::purple.brighter (0.3f), b = colours::royal, g = colours::green;
        knobs = { &addKnob (id::speed, "SPEED", n, "Tape speed: the pitch goes with it, in semitones", true),
                  &addKnob (id::spin, "SPIN", n, "How long the reels take to start, stop and turn round"),
                  &addKnob (id::start, "START", b, "Where the part that's played begins. Saved for each tape"),
                  &addKnob (id::end, "END", b, "Where it ends. Saved for each tape"),
                  &addKnob (id::wow, "WOW", v, "Uneven tape speed"),
                  &addKnob (id::hiss, "HISS", v, "Tape noise, only while the tape runs"),
                  &addKnob (id::dry, "INPUT", g, "What comes in: in GuitaRack's Mic & tape section, your microphone"),
                  &addKnob (id::wet, "TAPE", g, "The recording") };

        list.setTextWhenNothingSelected ("No tapes yet");
        list.setTooltip ("The tapes in this player. They stay where they are on your disk");
        list.onChange = [this] { if (const int i = list.getSelectedItemIndex(); i >= 0 && i != proc.chosen()) proc.choose (i); };
        addButton.setTooltip ("Add recordings. You can also drop files or folders on this window");
        addButton.onClick = [this] { chooseFiles(); };
        removeButton.setTooltip ("Take this tape out of the list. The file isn't deleted");
        removeButton.onClick = [this] { proc.removeCurrent(); };

        setResizable (true, true);
        setResizeLimits (1060, 600, 2400, 1600);
        setSize (1100, 700);
    }

    void layout (Rectangle<int> row, Rectangle<int> c) override
    {
        const std::pair<Component*, int> all[] = { { on, 46 }, { play, 64 }, { held, 98 }, { restart, 112 }, { prev, 72 }, { next, 72 }, { reverse, 98 } };
        for (auto [b, width] : all)
            b->setBounds (row.removeFromLeft (width).reduced (2, 1));

        auto k = c.removeFromBottom (120);
        panels = { k };
        k.reduce (10, 8);
        spread (k, knobs);
        c.removeFromBottom (8);

        auto line = c.removeFromBottom (30);
        atEnd->setBounds (line.removeFromRight (270));
        line.removeFromRight (12);
        removeButton.setBounds (line.removeFromRight (80).reduced (2, 1));
        addButton.setBounds (line.removeFromRight (80).reduced (2, 1));
        line.removeFromRight (4);
        list.setBounds (line);
        c.removeFromBottom (8);

        wave.setBounds (c.removeFromBottom (jlimit (110, 260, c.getHeight() * 2 / 5)));
        c.removeFromBottom (8);
        machine.setBounds (c);
    }

    void tick (float) override
    {
        machine.update();
        wave.repaint();
        StringArray names;
        int i = 0;

        for (auto& t : proc.tapes())
            names.add (String (++i) + "   " + File::createFileWithoutCheckingPath (t.path).getFileName());

        if (names != shown)
        {
            shown = names;
            list.clear (dontSendNotification);
            list.addItemList (names, 1);
        }

        if (list.getSelectedItemIndex() != proc.chosen())
            list.setSelectedItemIndex (isPositiveAndBelow (proc.chosen(), names.size()) ? proc.chosen() : -1, dontSendNotification);

        removeButton.setEnabled (isPositiveAndBelow (proc.chosen(), names.size()));
    }

    bool isInterestedInFileDrag (const StringArray&) override           { return true; }
    void fileDragEnter (const StringArray&, int, int) override          { wave.dropping = true; }
    void fileDragExit (const StringArray&) override                     { wave.dropping = false; }
    void filesDropped (const StringArray& files, int, int) override     { wave.dropping = false; proc.add (files); }

private:
    void chooseFiles()
    {
        const auto all = proc.tapes();
        const auto from = all.empty() ? File::getSpecialLocation (File::userMusicDirectory) : File::createFileWithoutCheckingPath (all.back().path).getParentDirectory();
        chooser = std::make_unique<FileChooser> ("Add recordings", from, proc.wildcard());
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectMultipleItems,
                              [safe = SafePointer<ThumbelinaEditor> (this)] (const FileChooser& fc)
                              {
                                  if (safe == nullptr)
                                      return;

                                  StringArray files;
                                  for (auto& f : fc.getResults()) files.add (f.getFullPathName());
                                  safe->proc.add (files);
                              });
    }

    Thumbelina& proc;
    MachineView machine;
    WaveView wave;
    ComboBox list;
    TextButton addButton { "Add..." }, removeButton { "Remove" };
    std::unique_ptr<FileChooser> chooser;
    StringArray shown;
    mysh::LearnButton *on, *play, *held, *restart, *prev, *next, *reverse;
    mysh::ChoiceButtons* atEnd;
    std::vector<Component*> knobs;
};

AudioProcessorEditor* Thumbelina::createEditor()     { return new ThumbelinaEditor (*this); }
} // namespace thm
