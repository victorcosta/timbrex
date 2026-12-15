#include "Theme.h"
#include <BinaryData.h>

namespace Theme
{
    juce::Typeface::Ptr typeface (int weight)
    {
        static const auto regular  = juce::Typeface::createSystemTypefaceFor (BinaryData::InterRegular_ttf,  BinaryData::InterRegular_ttfSize);
        static const auto medium   = juce::Typeface::createSystemTypefaceFor (BinaryData::InterMedium_ttf,   BinaryData::InterMedium_ttfSize);
        static const auto semiBold = juce::Typeface::createSystemTypefaceFor (BinaryData::InterSemiBold_ttf, BinaryData::InterSemiBold_ttfSize);

        return weight >= 600 ? semiBold : weight >= 500 ? medium : regular;
    }

    juce::Font font (Type type)
    {
        const auto make = [] (int weight, float size)
        {
            return juce::Font (juce::FontOptions (typeface (weight)).withPointHeight (size));
        };

        switch (type)
        {
            case Type::display: return make (600, 28.0f);
            case Type::title:   return make (600, 18.0f);
            case Type::body:    return make (400, 14.0f);
            case Type::bodyStrong: return make (600, 14.0f);
            case Type::label:   return make (500, 12.0f).withExtraKerningFactor (0.06f);
            case Type::value:   return juce::Font (juce::FontOptions (typeface (500)).withPointHeight (13.0f)
                                                       .withFeatureEnabled ("tnum"));   // algarismos tabulares
            case Type::small:   return make (400, 11.0f);
            case Type::tunerNote: return make (600, 120.0f);
        }
        return make (400, 14.0f);
    }
}
