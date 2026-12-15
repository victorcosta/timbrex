#pragma once

#include "Theme.h"

/** Ícone do app (DESIGN.md §9): o "x" âmbar da marca sobre um quadrado grafite.
    Desenhado em código para gerar o PNG do `ICON_BIG` (TimbrexUiGallery --icon) e servir em qualquer tamanho. */
namespace ui
{
    inline void drawAppIcon (juce::Graphics& g, juce::Rectangle<float> area)
    {
        // Grade de ícones do macOS: a forma ocupa 824 de 1024, com raio de ~22% do lado.
        const float side = juce::jmin (area.getWidth(), area.getHeight());
        const auto shape = area.withSizeKeepingCentre (side * 824.0f / 1024.0f, side * 824.0f / 1024.0f);
        const float radius = shape.getWidth() * 0.2237f;

        juce::Path body;
        body.addRoundedRectangle (shape, radius);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2C2F37), shape.getX(), shape.getY(),
                                                 Theme::Colours::bgBase, shape.getX(), shape.getBottom(), false));
        g.fillPath (body);
        g.setColour (juce::Colours::white.withAlpha (0.07f));   // borda clara sutil: a forma não some em fundo escuro
        g.strokePath (body, juce::PathStrokeType (juce::jmax (1.0f, shape.getWidth() * 0.006f)));

        // O "x" da marca, centrado pela caixa do próprio glifo.
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText (Theme::font (Theme::Type::title).withHeight (shape.getHeight() * 1.05f), "x", 0.0f, 0.0f);
        juce::Path x;
        glyphs.createPath (x);
        const auto box = shape.reduced (shape.getWidth() * 0.22f);
        x.applyTransform (x.getTransformToScaleToFit (box, true, juce::Justification::centred));
        g.setGradientFill (juce::ColourGradient (Theme::Colours::accent.brighter (0.15f), box.getX(), box.getY(),
                                                 Theme::Colours::accent.darker (0.25f), box.getX(), box.getBottom(), false));
        g.fillPath (x);
    }
}
