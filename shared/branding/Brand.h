#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "ProductName.h"   // each product's own Source/ProductName.h defines MYSHKIN_PRODUCT_NAME

// Myshkin Labs look, taken from myshkinlabs.dev (src/assets/scss/abstracts/_variables.scss).
namespace brand
{
using namespace juce;

namespace colours
{
    const Colour background { 0xff171717 };     // $color-background
    const Colour panel      { 0xff1e1e1e };
    const Colour panelHi    { 0xff262626 };
    const Colour line       { 0x29ffffff };
    const Colour text       { 0xffffffff };     // $color-foreground
    const Colour dim        { 0xffa6a6a6 };
    const Colour neon       { 0xff04d9ff };     // $color-neon-blue
    const Colour royal      { 0xff4169e1 };     // $color-royal-blue
    const Colour purple     { 0xff961ee1 };     // $color-purple
    const Colour green      { 0xff6ae11e };     // $color-green
    const Colour amber      { 0xffffb020 };
    const Colour red        { 0xffff4d5e };
}

inline const char* productName  = MYSHKIN_PRODUCT_NAME;      // set per product in its Source/ProductName.h
inline const char* labWordmark  = "M\xd0\x98\xd0\xa8KiN LA\xd0\x91S";     // MИШKiN LAБS
inline const char* tagline      = "Sound. Code. Experiments.";

Font display (float height);                    // Myshkin2, the site's heading font
Font ui (float height, bool bold = false);      // body text

Image catImage();
Image starImage (int which);                    // 0..2
Image houseImage();
Image cloudImage (int which);                   // 0..2
Image borderImage();                            // hand-drawn green line

// Draws the site's hand-drawn stars and house faintly in the corners, like the hero section.
void paintBackdrop (Graphics&, Rectangle<int> area, float opacity = 0.08f);

// Text with the soft glow the site uses on headings.
void drawGlowText (Graphics&, const String&, Rectangle<float>, const Font&, Colour, Justification, float glow = 0.35f);

//==============================================================================
class LookAndFeel final : public LookAndFeel_V4
{
public:
    LookAndFeel();

    void drawButtonBackground (Graphics&, Button&, const Colour&, bool highlighted, bool down) override;
    Font getTextButtonFont (TextButton&, int buttonHeight) override;
    void drawButtonText (Graphics&, TextButton&, bool highlighted, bool down) override;
    void drawToggleButton (Graphics&, ToggleButton&, bool highlighted, bool down) override;

    void drawComboBox (Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, ComboBox&) override;
    Font getComboBoxFont (ComboBox&) override;
    void positionComboBoxText (ComboBox&, Label&) override;

    Font getPopupMenuFont() override;
    void drawPopupMenuBackground (Graphics&, int w, int h) override;

    void drawLinearSlider (Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                           Slider::SliderStyle, Slider&) override;

    void drawRotarySlider (Graphics&, int x, int y, int w, int h, float pos, float startAngle, float endAngle, Slider&) override;

    void drawDocumentWindowTitleBar (DocumentWindow&, Graphics&, int w, int h,
                                     int titleSpaceX, int titleSpaceW, const Image* icon, bool drawTitleTextOnLeft) override;
};

} // namespace brand
