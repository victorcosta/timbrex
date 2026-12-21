#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/**
    Tokens do docs/DESIGN.md §3. Nenhum componente usa cor, fonte ou medida fora daqui.
    Token novo: adicione aqui e no DESIGN.md.
*/
namespace Theme
{
    // ---- Cores de base ------------------------------------------------------
    namespace Colours
    {
        inline const juce::Colour bgSunken      { 0xff0D0E10 };  // trilhos de knob, fundo dos medidores, campos
        inline const juce::Colour bgBase        { 0xff121316 };  // fundo da janela
        inline const juce::Colour bgRaised      { 0xff1B1D22 };  // barra superior, status, cartões
        inline const juce::Colour bgPanel       { 0xff23262D };  // painel do bloco, botões
        inline const juce::Colour bgHover       { 0xff2A2E36 };  // hover de lista/menu, toast
        inline const juce::Colour line          { 0xff2E323A };  // bordas e divisórias (1 px)
        inline const juce::Colour lineStrong    { 0xff3D424C };  // borda em hover, cabo, corpo do knob
        inline const juce::Colour textPrimary   { 0xffECEDEF };
        inline const juce::Colour textSecondary { 0xffA3A8B3 };
        inline const juce::Colour textMuted     { 0xff878D99 };  // 4,5:1 sobre bgRaised e bgPanel (TBX-311); em bgHover e linha destacada, texto vai em textSecondary
        inline const juce::Colour textOnAccent  { 0xff1A1206 };  // texto sobre fundo âmbar
        inline const juce::Colour accent        { 0xffF2A93B };  // âmbar de válvula
        inline const juce::Colour accentHover   { 0xffFFBE5C };
        inline const juce::Colour danger        { 0xffEA716A };  // 4,5:1 como texto até sobre bgHover (TBX-311)
        inline const juce::Colour success       { 0xff3FB950 };
        inline const juce::Colour focus         { 0xff8AB4FF };  // anel de foco do teclado (2 px)
    }

    // ---- Cores por categoria de bloco --------------------------------------
    enum class Category { dynamics, drive, amp, cabinet, eq, modulation, delay, reverb, pitch };

    inline juce::Colour categoryColour (Category c)
    {
        switch (c)
        {
            case Category::dynamics:   return juce::Colour (0xff8B95A7);
            case Category::drive:      return juce::Colour (0xffE8743B);
            case Category::amp:        return juce::Colour (0xffF2A93B);
            case Category::cabinet:    return juce::Colour (0xffC4956A);
            case Category::eq:         return juce::Colour (0xff4FB7C9);
            case Category::modulation: return juce::Colour (0xff3FB6A8);
            case Category::delay:      return juce::Colour (0xff5B8DEF);
            case Category::reverb:     return juce::Colour (0xff9D7CF2);
            case Category::pitch:      return juce::Colour (0xffE05D9C);
        }
        return Colours::accent;
    }

    // ---- Tipografia ----------------------------------------------------------
    enum class Type { display, title, body, bodyStrong, label, value, small, tunerNote };

    /** Fonte Inter embutida. `label` não converte para caixa alta: use labelText(). */
    juce::Font font (Type type);

    /** Typeface Inter nos pesos usados pelo tema (400, 500, 600). */
    juce::Typeface::Ptr typeface (int weight);

    /** type.label é em caixa alta. String::toUpperCase do JUCE não converte letras acentuadas
        (ç, ã, õ...), então o bloco Latin-1 é tratado aqui. */
    inline juce::String labelText (const juce::String& s)
    {
        juce::String out;
        for (auto c : s)
        {
            auto u = juce::CharacterFunctions::toUpperCase (c);
            if (u == c && c >= 0xE0 && c <= 0xFE && c != 0xF7)
                u = c - 0x20;
            out += juce::String::charToString (u);
        }
        return out;
    }

    // ---- Espaçamento (grade de 4 px), raios, medidas -----------------------
    namespace Space { inline constexpr int xs = 4, s = 8, m = 12, l = 16, xl = 24, xxl = 32, xxxl = 48; }
    namespace Radius { inline constexpr float control = 6.0f, card = 10.0f, panel = 14.0f; }

    namespace Size
    {
        inline constexpr int knobLarge = 72, knobSmall = 36;
        inline constexpr int cardWidth = 132, cardHeight = 176, cardStripe = 4, cardIcon = 24;
        inline constexpr int cardHeightCompact = 64;   // cadeia compacta, janela baixa (TBX-724)
        inline constexpr int footswitch = 30, led = 8;
        inline constexpr int meterWidth = 10;
        inline constexpr int iconButton = 32, iconGlyph = 16;
    }

    // ---- Movimento (§8) ------------------------------------------------------
    namespace Motion
    {
        inline constexpr int standardMs = 150;   // 120 a 180 ms, ease-out
        inline constexpr int ledOnMs = 80, ledOffMs = 200;
    }

    /** "Reduzir movimento" (§7): componentes saltam direto ao estado final. */
    inline std::atomic<bool>& reducedMotion() { static std::atomic<bool> flag { false }; return flag; }

    // ---- Relevo e foco -------------------------------------------------------
    /** Anel de foco do teclado: 2 px em `focus`, 2 px de folga do componente. */
    inline void drawFocusRing (juce::Graphics& g, juce::Rectangle<float> bounds, float radius)
    {
        g.setColour (Colours::focus);
        g.drawRoundedRectangle (bounds.reduced (1.0f), radius, 2.0f);
    }

    /** Sombra `0 2 8 #000 40%`. */
    inline void drawShadow (juce::Graphics& g, juce::Rectangle<float> bounds, float radius, float opacity = 0.4f)
    {
        juce::Path p;
        p.addRoundedRectangle (bounds, radius);
        juce::DropShadow (juce::Colours::black.withAlpha (opacity), 8, { 0, 2 }).drawForPath (g, p);
    }
}
