#pragma once

#include "Theme.h"

/** Ícones de linha. Os de bloco usam viewBox 28 (DESIGN.md §4, mockup); os de interface, viewBox 16. */
namespace Icons
{
    enum class Id
    {
        // blocos (por categoria)
        dynamics, drive, amp, cabinet, eq, modulation, delay, reverb, pitch,
        // interface
        chevronLeft, chevronRight, undo, redo, save, tuner, settings, plus, chevronDown, search, trash, close, newDocument, tuningFork, brokenLink
    };

    inline Id forCategory (Theme::Category c)
    {
        switch (c)
        {
            case Theme::Category::dynamics:   return Id::dynamics;
            case Theme::Category::drive:      return Id::drive;
            case Theme::Category::amp:        return Id::amp;
            case Theme::Category::cabinet:    return Id::cabinet;
            case Theme::Category::eq:         return Id::eq;
            case Theme::Category::modulation: return Id::modulation;
            case Theme::Category::delay:      return Id::delay;
            case Theme::Category::reverb:     return Id::reverb;
            case Theme::Category::pitch:      return Id::pitch;
        }
        return Id::amp;
    }

    inline bool isBlockIcon (Id id) { return id <= Id::pitch; }

    inline const char* svgBody (Id id)
    {
        switch (id)
        {
            case Id::dynamics:     return "<path d='M4 20V10M10 20V4M16 20v-8M22 20v-5'/>";
            case Id::drive:        return "<path d='M3 14c3 0 3-8 6-8s3 12 6 12 3-8 6-8'/>";
            case Id::amp:          return "<rect x='3' y='5' width='22' height='16' rx='3'/><circle cx='9' cy='15' r='2'/><circle cx='15' cy='15' r='2'/><circle cx='21' cy='15' r='2'/><path d='M6 9h16'/>";
            case Id::cabinet:      return "<rect x='4' y='3' width='20' height='22' rx='2'/><circle cx='10' cy='10' r='3'/><circle cx='18' cy='10' r='3'/><circle cx='10' cy='18' r='3'/><circle cx='18' cy='18' r='3'/>";
            case Id::eq:           return "<path d='M6 4v20M14 4v20M22 4v20'/><circle cx='6' cy='17' r='2.2'/><circle cx='14' cy='9' r='2.2'/><circle cx='22' cy='15' r='2.2'/>";
            case Id::modulation:   return "<path d='M3 14c2-6 4-6 6 0s4 6 6 0 4-6 6 0 2 3 4 3'/>";
            case Id::delay:        return "<circle cx='7' cy='14' r='3'/><circle cx='15' cy='14' r='2.2' opacity='.7'/><circle cx='21' cy='14' r='1.5' opacity='.45'/>";
            case Id::reverb:       return "<path d='M4 14a10 10 0 0 1 20 0M8 14a6 6 0 0 1 12 0M12 14a2 2 0 0 1 4 0'/>";
            case Id::pitch:        return "<path d='M14 22V6M8 12l6-6 6 6M6 22h16'/>";
            case Id::chevronLeft:  return "<path d='m10 3-5 5 5 5'/>";
            case Id::chevronRight: return "<path d='m6 3 5 5-5 5'/>";
            case Id::undo:         return "<path d='M5 4 2 7l3 3'/><path d='M2 7h8a4 4 0 0 1 0 8H7'/>";
            case Id::redo:         return "<path d='m11 4 3 3-3 3'/><path d='M14 7H6a4 4 0 0 0 0 8h3'/>";
            case Id::save:         return "<path d='M2 2h8l2 2v8H2z'/><path d='M4 2v3h5V2M4 12V8h6v4'/>";
            case Id::tuner:        return "<path d='M2 11a6 6 0 0 1 12 0'/><path d='m8 11 3-5'/>";
            case Id::settings:     return "<circle cx='8' cy='8' r='2.2'/><path d='M8 1v2M8 13v2M1 8h2M13 8h2M3 3l1.4 1.4M11.6 11.6 13 13M3 13l1.4-1.4M11.6 4.4 13 3'/>";
            case Id::plus:         return "<path d='M8 2v12M2 8h12'/>";
            case Id::chevronDown:  return "<path d='m3 6 5 5 5-5'/>";
            case Id::search:       return "<circle cx='7' cy='7' r='5'/><path d='m11 11 3 3'/>";
            case Id::trash:        return "<path d='M2 4h12M6 4V2h4v2'/><path d='M3.5 4l1 10h7l1-10'/>";
            case Id::close:        return "<path d='m4 4 8 8M12 4l-8 8'/>";
            case Id::newDocument:  return "<path d='M9 2H3v12h10V6z'/><path d='M9 2v4h4M8 7.8v4M6 9.8h4'/>";
            case Id::tuningFork:   return "<path d='M5 2v5a3 3 0 0 0 6 0V2M8 10v4'/>";
            case Id::brokenLink:   return "<path d='M6.5 4.5 8 3a3 3 0 0 1 4.2 4.2L10.7 8.7M9.5 11.5 8 13a3 3 0 0 1-4.2-4.2L5.3 7.3M3 3l1.5 1.5M13 13l-1.5-1.5'/>";
        }
        return {};
    }

    /** Cria o desenho do ícone na cor dada (viewBox próprio; use drawWithin para encaixar).
        Guarde o resultado em vez de recriar a cada paint(). */
    inline std::unique_ptr<juce::Drawable> create (Id id, juce::Colour colour)
    {
        const int box = isBlockIcon (id) ? 28 : 16;
        const float stroke = isBlockIcon (id) ? 1.8f : 2.0f;

        const juce::String svg = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 " + juce::String (box) + " " + juce::String (box)
                               + "' width='" + juce::String (box) + "' height='" + juce::String (box)
                               + "' fill='none' stroke='#" + colour.toDisplayString (false)
                               + "' stroke-opacity='" + juce::String (colour.getFloatAlpha())
                               + "' stroke-width='" + juce::String (stroke)
                               + "' stroke-linecap='round' stroke-linejoin='round'>" + svgBody (id) + "</svg>";

        if (auto xml = juce::XmlDocument::parse (svg))
            return juce::Drawable::createFromSVG (*xml);

        jassertfalse;
        return {};
    }

    /** Ícone com cache: reconstrói o desenho só quando a cor ou o ícone mudam. */
    class Cached
    {
    public:
        void draw (juce::Graphics& g, Id id, juce::Colour colour, juce::Rectangle<float> area)
        {
            if (! drawable || cachedId != id || cachedColour != colour)
            {
                drawable = create (id, colour);
                cachedId = id;
                cachedColour = colour;
            }
            if (drawable)
                drawable->drawWithin (g, area, juce::RectanglePlacement::centred, 1.0f);
        }

    private:
        std::unique_ptr<juce::Drawable> drawable;
        Id cachedId = Id::amp;
        juce::Colour cachedColour;
    };
}
