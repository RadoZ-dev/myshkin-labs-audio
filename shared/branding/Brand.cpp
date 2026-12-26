#include "Brand.h"
#include "BinaryData.h"

namespace brand
{

static Typeface::Ptr myshkinTypeface()
{
    static Typeface::Ptr tf = Typeface::createSystemTypefaceFor (BinaryData::Myshkin2Regular_ttf,
                                                                 (size_t) BinaryData::Myshkin2Regular_ttfSize);
    return tf;
}

Font display (float height)
{
    if (auto tf = myshkinTypeface())
        return Font (FontOptions (tf).withHeight (height));

    return Font (FontOptions (height, Font::bold));
}

Font ui (float height, bool bold)
{
    return Font (FontOptions (height, bold ? Font::bold : Font::plain));
}

static Image load (const void* data, int size)
{
    return ImageCache::getFromMemory (data, size);
}

Image catImage()      { return load (BinaryData::cat_png, BinaryData::cat_pngSize); }
Image houseImage()    { return load (BinaryData::house_png, BinaryData::house_pngSize); }
Image cloudImage (int which)
{
    switch (which)
    {
        case 0:  return load (BinaryData::cloud1_png, BinaryData::cloud1_pngSize);
        case 1:  return load (BinaryData::cloud2_png, BinaryData::cloud2_pngSize);
        default: return load (BinaryData::cloud3_png, BinaryData::cloud3_pngSize);
    }
}

Image borderImage()   { return load (BinaryData::border_png, BinaryData::border_pngSize); }

Image starImage (int which)
{
    switch (which)
    {
        case 0:  return load (BinaryData::star1_png, BinaryData::star1_pngSize);
        case 1:  return load (BinaryData::star2_png, BinaryData::star2_pngSize);
        default: return load (BinaryData::star3_png, BinaryData::star3_pngSize);
    }
}

void paintBackdrop (Graphics& g, Rectangle<int> area, float opacity)
{
    auto r = area.toFloat();
    const float unit = jmin (r.getWidth(), r.getHeight());

    auto place = [&] (const Image& img, float size, float x, float y)
    {
        if (img.isNull())
            return;

        const float w = size, h = size * (float) img.getHeight() / (float) img.getWidth();
        g.setOpacity (opacity);
        g.drawImage (img, Rectangle<float> (x, y, w, h), RectanglePlacement::stretchToFit);
    };

    // same arrangement as the site's hero: stars top-left / top-right / bottom-left, house bottom-right
    place (starImage (1), unit * 0.26f, r.getX() + 8.0f, r.getY() + 70.0f);
    place (starImage (2), unit * 0.20f, r.getRight() - unit * 0.24f, r.getY() + 90.0f);
    place (starImage (0), unit * 0.16f, r.getX() + 24.0f, r.getBottom() - unit * 0.30f);
    place (houseImage(),  unit * 0.24f, r.getRight() - unit * 0.28f, r.getBottom() - unit * 0.33f);
    g.setOpacity (1.0f);
}

void drawGlowText (Graphics& g, const String& text, Rectangle<float> area, const Font& font,
                   Colour colour, Justification just, float glow)
{
    g.setFont (font);

    if (glow > 0.0f)
    {
        // cheap glow: a few offset copies at low alpha (the site uses text-shadow 2-3px)
        g.setColour (colour.withAlpha (glow * 0.35f));

        for (auto d : { Point<float> (2.0f, 2.0f), Point<float> (3.0f, 3.0f), Point<float> (-1.0f, 1.0f) })
            g.drawText (text, area.translated (d.x, d.y), just, false);
    }

    g.setColour (colour);
    g.drawText (text, area, just, false);
}

//==============================================================================
LookAndFeel::LookAndFeel()
{
    using namespace colours;

    setColourScheme ({ background, panel, panel, line, text,
                       neon, background, neon, text });

    setColour (ResizableWindow::backgroundColourId, background);
    setColour (DocumentWindow::backgroundColourId, background);
    setColour (TextButton::buttonColourId, panelHi);
    setColour (TextButton::buttonOnColourId, neon);
    setColour (TextButton::textColourOffId, text);
    setColour (TextButton::textColourOnId, background);
    setColour (ComboBox::backgroundColourId, panelHi);
    setColour (ComboBox::outlineColourId, line);
    setColour (ComboBox::arrowColourId, neon);
    setColour (PopupMenu::backgroundColourId, panel);
    setColour (PopupMenu::highlightedBackgroundColourId, neon.withAlpha (0.85f));
    setColour (PopupMenu::highlightedTextColourId, background);
    setColour (Slider::trackColourId, neon);
    setColour (Slider::backgroundColourId, panelHi);
    setColour (Slider::thumbColourId, text);
    setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    setColour (Slider::textBoxTextColourId, text);
    setColour (Label::textColourId, text);
    setColour (ToggleButton::textColourId, text);
    setColour (ToggleButton::tickColourId, neon);
    setColour (ToggleButton::tickDisabledColourId, dim);
    setColour (ListBox::backgroundColourId, panel);
    setColour (ListBox::outlineColourId, line);
    setColour (TextEditor::backgroundColourId, panelHi);
    setColour (TextEditor::outlineColourId, line);
    setColour (TextEditor::focusedOutlineColourId, neon);
    setColour (TextEditor::highlightColourId, neon.withAlpha (0.35f));
    setColour (CaretComponent::caretColourId, neon);
    setColour (ScrollBar::thumbColourId, dim.withAlpha (0.5f));
    setColour (TooltipWindow::backgroundColourId, panelHi);
    setColour (TooltipWindow::textColourId, text);
    setColour (TooltipWindow::outlineColourId, neon.withAlpha (0.5f));
    setColour (AlertWindow::backgroundColourId, panel);
    setColour (AlertWindow::textColourId, text);
    setColour (AlertWindow::outlineColourId, neon.withAlpha (0.5f));
    setColour (TableHeaderComponent::backgroundColourId, panelHi);
    setColour (TableHeaderComponent::textColourId, text);
    setColour (TableListBox::backgroundColourId, panel);
    setColour (HyperlinkButton::textColourId, neon);
}

void LookAndFeel::drawButtonBackground (Graphics& g, Button& b, const Colour& bg, bool highlighted, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = b.getToggleState();
    auto fill = on ? b.findColour (TextButton::buttonOnColourId) : bg;

    if (down)              fill = fill.brighter (0.15f);
    else if (highlighted)  fill = fill.brighter (0.07f);

    if (! b.isEnabled())
        fill = fill.withMultipliedAlpha (0.4f);

    g.setColour (fill);
    g.fillRoundedRectangle (r, 6.0f);

    // neon outline on hover, like the site's link glow
    g.setColour (highlighted && b.isEnabled() ? colours::neon.withAlpha (0.75f) : colours::line);
    g.drawRoundedRectangle (r, 6.0f, 1.0f);
}

Font LookAndFeel::getTextButtonFont (TextButton&, int h)
{
    return ui (jmin (15.0f, (float) h * 0.55f), true);
}

void LookAndFeel::drawButtonText (Graphics& g, TextButton& b, bool, bool)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));
    auto c = b.findColour (b.getToggleState() ? TextButton::textColourOnId : TextButton::textColourOffId);
    g.setColour (c.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.45f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (6, 2), Justification::centred, 1);
}

void LookAndFeel::drawToggleButton (Graphics& g, ToggleButton& b, bool highlighted, bool)
{
    const auto accent = b.findColour (ToggleButton::tickColourId);
    const bool on = b.getToggleState();
    auto r = b.getLocalBounds().toFloat();

    // Text-less toggles are the "LED" on/off switches of plugin slots
    if (b.getButtonText().isEmpty())
    {
        auto led = r.withSizeKeepingCentre (14.0f, 14.0f);

        if (on)
        {
            g.setColour (accent.withAlpha (0.25f));
            g.fillEllipse (led.expanded (4.0f));
            g.setColour (accent);
            g.fillEllipse (led);
        }
        else
        {
            g.setColour (colours::panelHi);
            g.fillEllipse (led);
        }

        g.setColour (highlighted ? colours::neon : colours::line.withAlpha (0.4f));
        g.drawEllipse (led, 1.2f);
        return;
    }

    // Labelled toggles: small pill switch + text
    auto pill = r.removeFromLeft (30.0f).withSizeKeepingCentre (28.0f, 14.0f);
    g.setColour (on ? accent.withAlpha (0.9f) : colours::panelHi);
    g.fillRoundedRectangle (pill, 7.0f);
    g.setColour (highlighted ? colours::neon : colours::line);
    g.drawRoundedRectangle (pill, 7.0f, 1.0f);

    auto knob = Rectangle<float> (10.0f, 10.0f).withCentre ({ on ? pill.getRight() - 7.0f : pill.getX() + 7.0f, pill.getCentreY() });
    g.setColour (on ? colours::background : colours::dim);
    g.fillEllipse (knob);

    g.setColour (b.findColour (ToggleButton::textColourId).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.45f));
    g.setFont (ui (14.0f));
    g.drawFittedText (b.getButtonText(), r.toNearestInt().withTrimmedLeft (6), Justification::centredLeft, 1);
}

void LookAndFeel::drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box)
{
    auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (box.findColour (ComboBox::backgroundColourId));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (box.isMouseOver (true) ? colours::neon.withAlpha (0.75f) : colours::line);
    g.drawRoundedRectangle (r, 6.0f, 1.0f);

    Path arrow;
    const float cx = (float) w - 14.0f, cy = (float) h * 0.5f;
    arrow.startNewSubPath (cx - 4.5f, cy - 2.0f);
    arrow.lineTo (cx, cy + 3.0f);
    arrow.lineTo (cx + 4.5f, cy - 2.0f);
    g.setColour (box.findColour (ComboBox::arrowColourId).withMultipliedAlpha (box.isEnabled() ? 1.0f : 0.4f));
    g.strokePath (arrow, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
}

Font LookAndFeel::getComboBoxFont (ComboBox& box)
{
    return ui (jmin (15.0f, (float) box.getHeight() * 0.55f));
}

void LookAndFeel::positionComboBoxText (ComboBox& box, Label& label)
{
    label.setBounds (8, 1, box.getWidth() - 30, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

Font LookAndFeel::getPopupMenuFont()    { return ui (15.0f); }

void LookAndFeel::drawPopupMenuBackground (Graphics& g, int w, int h)
{
    g.fillAll (colours::panel);
    g.setColour (colours::neon.withAlpha (0.35f));
    g.drawRect (0, 0, w, h);
}

// Knob: dark disc, thin ring, glowing value arc (from the centre for bipolar knobs), white pointer.
void LookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s)
{
    const auto bounds = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (4.0f);
    const float r = jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto c = bounds.getCentre();
    const float angle = a0 + pos * (a1 - a0);
    const bool bipolar = s.getProperties()["bipolar"];
    const float from = bipolar ? (a0 + a1) * 0.5f : a0;
    const auto accent = s.findColour (Slider::rotarySliderFillColourId).withMultipliedAlpha (s.isEnabled() ? 1.0f : 0.3f);

    Path track;
    track.addCentredArc (c.x, c.y, r - 3.0f, r - 3.0f, 0.0f, a0, a1, true);
    g.setColour (colours::panelHi.brighter (0.15f));
    g.strokePath (track, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));

    if (std::abs (angle - from) > 0.01f)
    {
        Path arc;
        arc.addCentredArc (c.x, c.y, r - 3.0f, r - 3.0f, 0.0f, jmin (from, angle), jmax (from, angle), true);
        g.setColour (accent.withAlpha (0.25f));
        g.strokePath (arc, PathStrokeType (9.0f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (accent);
        g.strokePath (arc, PathStrokeType (3.5f, PathStrokeType::curved, PathStrokeType::rounded));
    }

    const float inner = r - 10.0f;
    g.setColour (colours::panel.brighter (0.06f));
    g.fillEllipse (Rectangle<float> (inner * 2.0f, inner * 2.0f).withCentre (c));
    g.setColour (s.isMouseOverOrDragging() ? colours::neon.withAlpha (0.7f) : colours::line);
    g.drawEllipse (Rectangle<float> (inner * 2.0f, inner * 2.0f).withCentre (c), 1.0f);

    const Point<float> tip (c.x + std::sin (angle) * (inner - 3.0f), c.y - std::cos (angle) * (inner - 3.0f));
    const Point<float> base (c.x + std::sin (angle) * inner * 0.35f, c.y - std::cos (angle) * inner * 0.35f);
    g.setColour (colours::text);
    g.drawLine ({ base, tip }, 2.2f);
}

void LookAndFeel::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                                    Slider::SliderStyle style, Slider& s)
{
    if (style == Slider::LinearBar || style == Slider::LinearBarVertical)
    {
        auto r = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (0.5f);
        g.setColour (colours::panelHi);
        g.fillRoundedRectangle (r, 5.0f);

        auto fill = r.withRight (jlimit (r.getX(), r.getRight(), pos));
        g.setColour (s.findColour (Slider::trackColourId).withAlpha (s.isEnabled() ? 0.45f : 0.15f));
        g.fillRoundedRectangle (fill, 5.0f);

        g.setColour (s.isMouseOverOrDragging() ? colours::neon.withAlpha (0.75f) : colours::line);
        g.drawRoundedRectangle (r, 5.0f, 1.0f);
        return;
    }

    if (style == Slider::LinearHorizontal)
    {
        auto track = Rectangle<float> ((float) x, (float) y + (float) h * 0.5f - 2.0f, (float) w, 4.0f);
        g.setColour (colours::panelHi);
        g.fillRoundedRectangle (track, 2.0f);

        // A/B mix: royal (A) on the left, purple (B) on the right
        g.setGradientFill (ColourGradient (colours::royal, track.getX(), 0, colours::purple, track.getRight(), 0, false));
        g.fillRoundedRectangle (track.withRight (pos), 2.0f);

        g.setColour (colours::text);
        g.fillEllipse (Rectangle<float> (14.0f, 14.0f).withCentre ({ pos, track.getCentreY() }));
        g.setColour (colours::neon);
        g.drawEllipse (Rectangle<float> (14.0f, 14.0f).withCentre ({ pos, track.getCentreY() }), 1.5f);
        return;
    }

    LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, minPos, maxPos, style, s);
}

void LookAndFeel::drawDocumentWindowTitleBar (DocumentWindow& win, Graphics& g, int w, int h,
                                              int titleSpaceX, int titleSpaceW, const Image*, bool)
{
    g.fillAll (colours::background);
    g.setColour (colours::neon.withAlpha (0.35f));
    g.fillRect (0, h - 1, w, 1);

    ignoreUnused (titleSpaceX, titleSpaceW);
    g.setColour (colours::dim);
    g.setFont (display ((float) h * 0.6f));
    g.drawText (win.getName(), 0, 0, w, h, Justification::centred, true);   // centred: clear of the Options button
}

} // namespace brand
