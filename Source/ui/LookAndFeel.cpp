#include "LookAndFeel.h"

namespace
{
    using namespace Theme;
    using Theme::Colours::accent;

    constexpr float menuItemHeight = 28.0f;

    juce::Path chevron (juce::Rectangle<float> r, bool down)
    {
        juce::Path p;
        const auto c = r.getCentre();
        const float w = r.getWidth() * 0.5f, h = r.getHeight() * 0.25f;
        p.startNewSubPath (c.x - w * 0.5f, c.y - (down ? h : -h) * 0.5f);
        p.lineTo (c.x, c.y + (down ? h : -h) * 0.5f);
        p.lineTo (c.x + w * 0.5f, c.y - (down ? h : -h) * 0.5f);
        return p;
    }

    bool isPrimary (const juce::Colour& c) { return c.withAlpha (1.0f) == accent; }
}

TimbrexLookAndFeel::TimbrexLookAndFeel()
{
    // texto que não cabe é cortado com "…", nunca espremido na horizontal (o JUCE aperta até 70% por padrão; TBX-311)
    juce::Font::setDefaultMinimumHorizontalScaleFactor (1.0f);
    using namespace Theme::Colours;

    setDefaultSansSerifTypeface (typeface (400));

    setColour (juce::ResizableWindow::backgroundColourId, bgBase);
    setColour (juce::DocumentWindow::textColourId, textPrimary);
    setColour (juce::Label::textColourId, textPrimary);
    setColour (juce::Label::textWhenEditingColourId, textPrimary);
    setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);

    setColour (juce::TextButton::buttonColourId, bgPanel);
    setColour (juce::TextButton::buttonOnColourId, bgHover);
    setColour (juce::TextButton::textColourOffId, textPrimary);
    setColour (juce::TextButton::textColourOnId, accent);
    setColour (juce::ToggleButton::textColourId, textSecondary);
    setColour (juce::ToggleButton::tickColourId, accent);
    setColour (juce::ToggleButton::tickDisabledColourId, textMuted);

    setColour (juce::TextEditor::backgroundColourId, bgSunken);
    setColour (juce::TextEditor::textColourId, textPrimary);
    setColour (juce::TextEditor::highlightColourId, accent.withAlpha (0.35f));
    setColour (juce::TextEditor::highlightedTextColourId, textPrimary);
    setColour (juce::TextEditor::outlineColourId, line);
    setColour (juce::TextEditor::focusedOutlineColourId, focus);
    setColour (juce::TextEditor::shadowColourId, juce::Colours::transparentBlack);
    setColour (juce::CaretComponent::caretColourId, accent);

    setColour (juce::ComboBox::backgroundColourId, bgPanel);
    setColour (juce::ComboBox::textColourId, textPrimary);
    setColour (juce::ComboBox::outlineColourId, line);
    setColour (juce::ComboBox::arrowColourId, textSecondary);
    setColour (juce::ComboBox::focusedOutlineColourId, focus);

    setColour (juce::PopupMenu::backgroundColourId, bgPanel);
    setColour (juce::PopupMenu::textColourId, textPrimary);
    setColour (juce::PopupMenu::headerTextColourId, textSecondary);   // cabeçalho é rótulo, como os títulos de seção
    setColour (juce::PopupMenu::highlightedBackgroundColourId, bgHover);
    setColour (juce::PopupMenu::highlightedTextColourId, textPrimary);

    setColour (juce::ScrollBar::thumbColourId, textSecondary);
    setColour (juce::ScrollBar::trackColourId, juce::Colours::transparentBlack);

    setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ListBox::textColourId, textPrimary);
    setColour (juce::TreeView::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::TreeView::linesColourId, line);
    setColour (juce::TreeView::selectedItemBackgroundColourId, accent.withAlpha (0.12f));
    setColour (juce::DirectoryContentsDisplayComponent::highlightColourId, accent.withAlpha (0.12f));
    setColour (juce::DirectoryContentsDisplayComponent::textColourId, textPrimary);
    setColour (juce::DirectoryContentsDisplayComponent::highlightedTextColourId, textPrimary);

    setColour (juce::Slider::trackColourId, bgSunken);
    setColour (juce::Slider::backgroundColourId, bgSunken);
    setColour (juce::Slider::thumbColourId, accent);
    setColour (juce::Slider::rotarySliderFillColourId, accent);
    setColour (juce::Slider::rotarySliderOutlineColourId, bgSunken);
    setColour (juce::Slider::textBoxTextColourId, textPrimary);
    setColour (juce::Slider::textBoxBackgroundColourId, bgSunken);
    setColour (juce::Slider::textBoxOutlineColourId, line);

    setColour (juce::AlertWindow::backgroundColourId, bgPanel);
    setColour (juce::AlertWindow::textColourId, textPrimary);
    setColour (juce::AlertWindow::outlineColourId, line);
    setColour (juce::TooltipWindow::backgroundColourId, bgHover);
    setColour (juce::TooltipWindow::textColourId, textPrimary);
    setColour (juce::TooltipWindow::outlineColourId, line);
}

juce::Typeface::Ptr TimbrexLookAndFeel::getTypefaceForFont (const juce::Font& f)
{
    if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName())
        return typeface (f.isBold() ? 600 : 400);

    return LookAndFeel_V4::getTypefaceForFont (f);
}

// ---------------------------------------------------------------------------
// Botões
// ---------------------------------------------------------------------------
void TimbrexLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& background,
                                               bool highlighted, bool down)
{
    using namespace Theme::Colours;

    const auto r = b.getLocalBounds().toFloat();
    const auto body = r.reduced (0.5f);
    const bool primary = isPrimary (background);
    const float alpha = b.isEnabled() ? 1.0f : 0.45f;

    auto fill = b.getToggleState() ? b.findColour (juce::TextButton::buttonOnColourId) : background;
    if (down)             fill = fill.darker (0.2f);
    else if (highlighted) fill = primary ? accentHover : fill.brighter (0.06f);

    g.setColour (fill.withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (body, Radius::control);

    g.setColour ((primary ? fill : (highlighted || down ? lineStrong : line)).withMultipliedAlpha (alpha));
    g.drawRoundedRectangle (body, Radius::control, 1.0f);

    if (b.hasKeyboardFocus (true))
        drawFocusRing (g, r, Radius::control);
}

juce::Font TimbrexLookAndFeel::getTextButtonFont (juce::TextButton&, int) { return font (Type::value); }

void TimbrexLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    using namespace Theme::Colours;

    const bool primary = isPrimary (b.findColour (juce::TextButton::buttonColourId));
    auto colour = ! b.isEnabled() ? textMuted
                : primary         ? textOnAccent
                : b.getToggleState() ? b.findColour (juce::TextButton::textColourOnId)
                                     : b.findColour (juce::TextButton::textColourOffId);

    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.setColour (colour);
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (Space::m, 0), juce::Justification::centred, 1);
}

void TimbrexLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool down)
{
    using namespace Theme::Colours;

    // Interruptor de 34x20, como o mockup (.sw)
    const auto area = b.getLocalBounds().toFloat();
    const float w = 34.0f, h = 20.0f;
    const auto track = juce::Rectangle<float> (area.getX() + 3.0f, area.getCentreY() - h * 0.5f, w, h);
    const bool on = b.getToggleState();
    const float alpha = b.isEnabled() ? 1.0f : 0.45f;

    auto trackColour = on ? accent : lineStrong;
    if (highlighted || down) trackColour = on ? accentHover : trackColour.brighter (0.1f);

    g.setColour (trackColour.withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (track, h * 0.5f);

    const float knobD = 16.0f;
    const float knobX = track.getX() + 2.0f + (on ? w - knobD - 4.0f : 0.0f);
    g.setColour (textPrimary.withMultipliedAlpha (alpha));
    g.fillEllipse (knobX, track.getCentreY() - knobD * 0.5f, knobD, knobD);

    g.setFont (font (Type::value));
    g.setColour (b.findColour (juce::ToggleButton::textColourId).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.6f));
    g.drawFittedText (b.getButtonText(), area.toNearestInt().withTrimmedLeft ((int) w + Space::s + 4),
                      juce::Justification::centredLeft, 1);

    if (b.hasKeyboardFocus (true))
        drawFocusRing (g, track.expanded (2.0f), h * 0.5f + 2.0f);
}

// ---------------------------------------------------------------------------
// Campos e combo
// ---------------------------------------------------------------------------
void TimbrexLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor& te)
{
    g.setColour (te.findColour (juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle (juce::Rectangle<int> (w, h).toFloat(), Radius::control);
}

void TimbrexLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& te)
{
    if (! te.isEnabled())
        return;

    const auto r = juce::Rectangle<int> (w, h).toFloat();
    if (te.hasKeyboardFocus (true) && ! te.isReadOnly())
    {
        g.setColour (te.findColour (juce::TextEditor::focusedOutlineColourId));
        g.drawRoundedRectangle (r.reduced (1.0f), Radius::control, 2.0f);
    }
    else
    {
        g.setColour (te.findColour (juce::TextEditor::outlineColourId));
        g.drawRoundedRectangle (r.reduced (0.5f), Radius::control, 1.0f);
    }
}

void TimbrexLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool isDown, int, int, int, int, juce::ComboBox& box)
{
    using namespace Theme::Colours;

    const auto r = juce::Rectangle<int> (w, h).toFloat();
    const float alpha = box.isEnabled() ? 1.0f : 0.45f;

    g.setColour (box.findColour (juce::ComboBox::backgroundColourId).brighter (isDown ? 0.0f : box.isMouseOver() ? 0.06f : 0.0f).withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (r.reduced (0.5f), Radius::control);
    g.setColour ((box.isMouseOver() || isDown ? lineStrong : line).withMultipliedAlpha (alpha));
    g.drawRoundedRectangle (r.reduced (0.5f), Radius::control, 1.0f);

    g.setColour (box.findColour (juce::ComboBox::arrowColourId).withMultipliedAlpha (alpha));
    g.strokePath (chevron ({ (float) w - 28.0f, 0.0f, 20.0f, (float) h }, true),
                  juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    if (box.hasKeyboardFocus (true))
        drawFocusRing (g, r, Radius::control);
}

juce::Font TimbrexLookAndFeel::getComboBoxFont (juce::ComboBox&) { return font (Type::body); }

// ---------------------------------------------------------------------------
// Menus
// ---------------------------------------------------------------------------
juce::Font TimbrexLookAndFeel::getPopupMenuFont() { return font (Type::body); }
int TimbrexLookAndFeel::getPopupMenuBorderSize() { return Space::xs; }

void TimbrexLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int w, int h)
{
    g.fillAll (findColour (juce::PopupMenu::backgroundColourId));
    g.setColour (Theme::Colours::lineStrong);
    g.drawRect (0, 0, w, h, 1);
}

void TimbrexLookAndFeel::getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardHeight,
                                                    int& idealWidth, int& idealHeight)
{
    if (isSeparator)
    {
        idealWidth = 50;
        idealHeight = 9;
        return;
    }

    idealHeight = standardHeight > 0 ? standardHeight : (int) menuItemHeight;
    idealWidth = juce::GlyphArrangement::getStringWidthInt (getPopupMenuFont(), text) + 28 + Space::xl + Space::l;
}

void TimbrexLookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator,
                                            bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                                            const juce::String& text, const juce::String& shortcut,
                                            const juce::Drawable* icon, const juce::Colour* textColour)
{
    using namespace Theme::Colours;

    if (isSeparator)
    {
        g.setColour (line);
        g.fillRect (area.reduced (Space::s, 0).withSizeKeepingCentre (area.getWidth() - 2 * Space::s, 1));
        return;
    }

    const auto row = area.reduced (2, 1).toFloat();
    if (isHighlighted && isActive)
    {
        g.setColour (findColour (juce::PopupMenu::highlightedBackgroundColourId));
        g.fillRoundedRectangle (row, Radius::control - 2.0f);
    }

    const auto colour = ! isActive ? textMuted : textColour != nullptr ? *textColour : textPrimary;
    auto inner = area.reduced (Space::s, 0);

    auto tickArea = inner.removeFromLeft (20);
    if (isTicked)
    {
        juce::Path tick;
        const auto c = tickArea.toFloat().getCentre();
        tick.startNewSubPath (c.x - 4.0f, c.y);
        tick.lineTo (c.x - 1.0f, c.y + 3.0f);
        tick.lineTo (c.x + 4.5f, c.y - 3.5f);
        g.setColour (accent);
        g.strokePath (tick, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    else if (icon != nullptr)
    {
        icon->drawWithin (g, tickArea.reduced (2).toFloat(), juce::RectanglePlacement::centred, 1.0f);
    }

    inner.removeFromLeft (Space::xs);
    g.setColour (colour);
    g.setFont (getPopupMenuFont());

    if (hasSubMenu)
    {
        auto arrow = inner.removeFromRight (12).toFloat();
        juce::Path p;
        const auto c = arrow.getCentre();
        p.startNewSubPath (c.x - 2.0f, c.y - 4.0f);
        p.lineTo (c.x + 2.0f, c.y);
        p.lineTo (c.x - 2.0f, c.y + 4.0f);
        g.strokePath (p, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    if (shortcut.isNotEmpty())
    {
        g.setFont (font (Type::small));
        g.setColour (textSecondary);
        g.drawText (shortcut, inner, juce::Justification::centredRight);
        g.setFont (getPopupMenuFont());
        g.setColour (colour);
    }

    g.drawFittedText (text, inner, juce::Justification::centredLeft, 1);
}

void TimbrexLookAndFeel::drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& name)
{
    g.setFont (font (Type::label));
    g.setColour (findColour (juce::PopupMenu::headerTextColourId));
    g.drawFittedText (labelText (name), area.reduced (Space::m, 0).withTrimmedTop (Space::xs), juce::Justification::centredLeft, 1);
}

// ---------------------------------------------------------------------------
// Barras de rolagem
// ---------------------------------------------------------------------------
int TimbrexLookAndFeel::getDefaultScrollbarWidth() { return 10; }

void TimbrexLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar& bar, int x, int y, int w, int h, bool vertical,
                                        int thumbStart, int thumbSize, bool over, bool down)
{
    if (thumbSize <= 0)
        return;

    const auto thumb = (vertical ? juce::Rectangle<int> (x, y + thumbStart, w, thumbSize)
                                 : juce::Rectangle<int> (x + thumbStart, y, thumbSize, h)).toFloat().reduced (2.0f);

    g.setColour (bar.findColour (juce::ScrollBar::thumbColourId).withAlpha (down ? 0.8f : over ? 0.6f : 0.35f));
    g.fillRoundedRectangle (thumb, juce::jmin (thumb.getWidth(), thumb.getHeight()) * 0.5f);
}

// ---------------------------------------------------------------------------
std::unique_ptr<juce::FocusOutline> TimbrexLookAndFeel::createFocusOutlineForComponent (juce::Component&)
{
    struct Props final : public juce::FocusOutline::OutlineWindowProperties
    {
        juce::Rectangle<int> getOutlineBounds (juce::Component& c) override { return c.getScreenBounds().expanded (2); }

        void drawOutline (juce::Graphics& g, int w, int h) override
        {
            g.setColour (Theme::Colours::focus);
            g.drawRoundedRectangle (juce::Rectangle<int> (w, h).toFloat().reduced (1.0f), Radius::control + 2.0f, 2.0f);
        }
    };

    return std::make_unique<juce::FocusOutline> (std::make_unique<Props>());
}

void TimbrexLookAndFeel::drawListRow (juce::Graphics& g, int w, int h, bool selected)
{
    if (selected)
    {
        g.setColour (Theme::Colours::accent.withAlpha (0.12f));
        g.fillRoundedRectangle (juce::Rectangle<int> (w, h).toFloat().reduced (2.0f, 1.0f), 8.0f);
    }
}

// Dicas: o padrão do JUCE é em negrito, centralizado e quase sem margem.
static juce::TextLayout tooltipLayout (const juce::String& text)
{
    juce::AttributedString s;
    s.append (text, Theme::font (Theme::Type::small), Theme::Colours::textPrimary);
    juce::TextLayout layout;
    layout.createLayout (s, 320.0f);
    return layout;
}

juce::Rectangle<int> TimbrexLookAndFeel::getTooltipBounds (const juce::String& text, juce::Point<int> mouse, juce::Rectangle<int> parentArea)
{
    const auto layout = tooltipLayout (text);
    const int w = juce::roundToInt (std::ceil (layout.getWidth())) + 2 * Theme::Space::m, h = juce::roundToInt (std::ceil (layout.getHeight())) + 2 * Theme::Space::s;
    // do lado do mouse que tem mais espaço, para não o cobrir
    return juce::Rectangle<int> (mouse.x > parentArea.getCentreX() ? mouse.x - w - Theme::Space::m : mouse.x + Theme::Space::xl,
                                 mouse.y > parentArea.getCentreY() ? mouse.y - h - Theme::Space::s : mouse.y + Theme::Space::s, w, h)
        .constrainedWithin (parentArea);
}

void TimbrexLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
{
    const auto r = juce::Rectangle<int> (width, height).toFloat();
    g.setColour (findColour (juce::TooltipWindow::backgroundColourId));
    g.fillRoundedRectangle (r, Theme::Radius::control);
    g.setColour (findColour (juce::TooltipWindow::outlineColourId));
    g.drawRoundedRectangle (r.reduced (0.5f), Theme::Radius::control, 1.0f);
    tooltipLayout (text).draw (g, r.reduced ((float) Theme::Space::m, (float) Theme::Space::s));
}
