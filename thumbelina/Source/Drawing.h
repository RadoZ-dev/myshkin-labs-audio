#pragma once
#include "Brand.h"

// Two halves of a walnut shell for reels, and a flower that opens while the tape runs.
namespace thm
{
using namespace juce;

inline Path petal (float length, float width)
{
    Path p;
    p.startNewSubPath (0.0f, 0.0f);
    p.cubicTo (-width, -length * 0.35f, -width * 0.75f, -length * 0.95f, 0.0f, -length);
    p.cubicTo (width * 0.75f, -length * 0.95f, width, -length * 0.35f, 0.0f, 0.0f);
    return p;
}

// `tape`: how much is wound on it, 0 .. 1
inline void drawWalnut (Graphics& g, Point<float> c, float size, float angle, float tape)
{
    const float wound = size * (0.74f + 0.26f * tape);
    g.setColour (Colour (0xff2b201b));
    g.fillEllipse (Rectangle<float> (wound, wound).withCentre (c));
    g.setColour (Colour (0xff4a372d));

    for (float d = wound - 5.0f; d > size * 0.72f; d -= 6.0f)
        g.drawEllipse (Rectangle<float> (d, d).withCentre (c), 0.7f);

    Graphics::ScopedSaveState save (g);
    g.addTransform (AffineTransform::rotation (angle).translated (c));
    const float w = size * 0.60f, h = size * 0.70f;

    // the shell, with a small tip at both ends
    Path shell;
    shell.startNewSubPath (0.0f, -h * 0.54f);
    shell.cubicTo (w * 0.36f, -h * 0.50f, w * 0.52f, -h * 0.24f, w * 0.50f, h * 0.02f);
    shell.cubicTo (w * 0.48f, h * 0.30f, w * 0.28f, h * 0.48f, 0.0f, h * 0.53f);
    shell.cubicTo (-w * 0.28f, h * 0.48f, -w * 0.48f, h * 0.30f, -w * 0.50f, h * 0.02f);
    shell.cubicTo (-w * 0.52f, -h * 0.24f, -w * 0.36f, -h * 0.50f, 0.0f, -h * 0.54f);
    g.setGradientFill (ColourGradient (Colour (0xffc99763), -w * 0.3f, -h * 0.4f, Colour (0xff7c5232), w * 0.4f, h * 0.5f, false));
    g.fillPath (shell);
    g.setColour (Colour (0xffe8c08a));
    g.strokePath (shell, PathStrokeType (1.6f));

    // the inside: two lobes with their folds
    g.setColour (Colour (0xff5d3b24));
    g.fillPath (shell, AffineTransform::scale (0.84f));
    const PathStrokeType fold (jmax (1.4f, size * 0.017f), PathStrokeType::curved, PathStrokeType::rounded);

    for (float side : { -1.0f, 1.0f })
    {
        Path lobe;
        lobe.startNewSubPath (side * w * 0.05f, -h * 0.36f);
        lobe.cubicTo (side * w * 0.30f, -h * 0.40f, side * w * 0.42f, -h * 0.16f, side * w * 0.36f, h * 0.02f);
        lobe.cubicTo (side * w * 0.42f, h * 0.22f, side * w * 0.22f, h * 0.40f, side * w * 0.05f, h * 0.35f);
        lobe.closeSubPath();
        g.setColour (Colour (0xffd9ae78));
        g.fillPath (lobe);
        g.setColour (Colour (0xff936039));

        for (int i = 0; i < 4; ++i)
        {
            const float y = h * (-0.25f + 0.16f * (float) i), bend = i % 2 == 0 ? 0.055f : -0.045f;
            Path f;
            f.startNewSubPath (side * w * 0.07f, y);
            f.cubicTo (side * w * 0.14f, y - h * bend * 1.8f, side * w * 0.20f, y + h * bend * 1.8f, side * w * (i == 0 || i == 3 ? 0.25f : 0.31f), y + h * bend * 0.4f);
            g.strokePath (f, fold);
        }
    }

    g.setColour (Colour (0xffe8c08a));
    g.fillEllipse (Rectangle<float> (size * 0.085f, size * 0.085f).withCentre ({}));
    g.setColour (Colour (0xff171717));
    g.fillEllipse (Rectangle<float> (size * 0.045f, size * 0.045f).withCentre ({}));
}

// `base`: where the stem comes out of the ground. open: 0 = bud, 1 = in full bloom. light: 0 .. 1
inline void drawFlower (Graphics& g, Point<float> base, float height, float open, float light, float sway)
{
    using namespace brand::colours;
    const Point<float> head (base.x + sway * height * 0.05f, base.y - height * 0.62f);
    Path stem;
    stem.startNewSubPath (base);
    stem.quadraticTo (base.x - height * 0.05f, base.y - height * 0.3f, head.x, head.y);
    g.setColour (green.darker (0.25f));
    g.strokePath (stem, PathStrokeType (jmax (2.0f, height * 0.022f), PathStrokeType::curved, PathStrokeType::rounded));

    for (float side : { -1.0f, 1.0f })
        g.fillPath (petal (height * 0.27f, height * 0.075f), AffineTransform::rotation (side * (0.95f + 0.1f * open)).translated (base.x - height * 0.018f, base.y - height * 0.12f));

    const float length = height * (0.27f + 0.05f * open), width = height * (0.055f + 0.045f * open);
    const Colour pink (0xffff7ab8), deep (0xffc93f8c);

    if (light > 0.02f)
    {
        g.setGradientFill (ColourGradient (amber.withAlpha (0.30f * light), head.x, head.y, amber.withAlpha (0.0f), head.x + height * 0.5f, head.y, true));
        g.fillEllipse (Rectangle<float> (height, height).withCentre (head));
    }

    // the back row first, each one leaning out as the flower opens
    for (int row = 0; row < 2; ++row)
    {
        const int n = row == 0 ? 8 : 5;

        for (int k = 0; k < n; ++k)
        {
            const int i = k % 2 == 0 ? k / 2 : n - 1 - k / 2;       // from the outside in
            const float t = (float) i / (float) (n - 1) * 2.0f - 1.0f;
            const float full = row == 0 ? MathConstants<float>::pi * 0.875f : MathConstants<float>::pi * 0.52f;
            const auto place = AffineTransform::rotation (t * (0.24f + (full - 0.24f) * open)).translated (head);
            const auto p = petal (length * (row == 0 ? 1.0f : 0.76f), width * (row == 0 ? 1.0f : 0.85f));
            g.setGradientFill (ColourGradient (row == 0 ? deep : pink, head.x, head.y, row == 0 ? pink : pink.brighter (0.5f), head.x, head.y - length, true));
            g.fillPath (p, place);
            g.setColour (Colours::white.withAlpha (0.35f));
            g.strokePath (p, PathStrokeType (0.8f), place);
        }
    }

    const float r = height * 0.11f * jlimit (0.0f, 1.0f, open * 1.4f);
    g.setColour (amber.interpolatedWith (Colours::white, 0.6f * light));
    g.fillEllipse (Rectangle<float> (r, r * 0.9f).withCentre (head));

    if (open < 0.6f)                    // the green cup that holds a bud together
        g.setColour (green.darker (0.25f).withAlpha (1.0f - open / 0.6f));
    else
        g.setColour (Colours::transparentBlack);

    for (float side : { -1.0f, 0.0f, 1.0f })
        g.fillPath (petal (height * 0.13f, height * 0.045f), AffineTransform::rotation (side * 0.38f).translated (head.x, head.y + height * 0.02f));
}
} // namespace thm
