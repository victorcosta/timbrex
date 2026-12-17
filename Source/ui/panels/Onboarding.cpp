#include "Onboarding.h"

using namespace Theme;

namespace ui
{

namespace
{
    constexpr int boxWidth = 640, boxHeight = 380, buttonHeight = 36, barHeight = 14;
    constexpr float floorDb = -48.0f;   // mesma escala do Meter

    float toProportion (float db) { return juce::jlimit (0.0f, 1.0f, (db - floorDb) / -floorDb); }

    juce::String dbText (float db) { return (db < 0.0f ? "−"_u : juce::String()) + juce::String (std::abs (db), 1).replace (".", ",") + " dBFS"; }
}

OnboardingOverlay::OnboardingOverlay (juce::AudioProcessorValueTreeState& s, const juce::String& inputGainId)
    : state (s), gainId (inputGainId)
{
    setTitle ("Primeira abertura");
    setWantsKeyboardFocus (true);
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);   // Tab não sai para o editor por baixo

    next.setColour (juce::TextButton::buttonColourId, Colours::accent);   // botão primário
    skip.setTooltip ("Fechar sem terminar (Esc). Dá para refazer em Configurações."_u);
    skip.onClick = [this] { if (onFinished) onFinished(); };
    back.onClick = [this] { goTo (step - 1); };
    next.onClick = [this] { if (step == numSteps - 1) { if (onFinished) onFinished(); } else goTo (step + 1); };
    measure.onClick = [this] { startMeasuring(); };

    addAndMakeVisible (skip);
    addAndMakeVisible (next);
    addChildComponent (back);       // só a partir do passo 2
    addChildComponent (measure);    // só no passo 2
    updateDescription();
}

void OnboardingOverlay::setPresets (const juce::StringArray& names)
{
    presetButtons.clear();
    for (int i = 0; i < names.size(); ++i)
    {
        auto* b = presetButtons.add (new juce::TextButton (names[i]));
        b->setRadioGroupId (7);
        b->setClickingTogglesState (true);
        b->setColour (juce::TextButton::buttonOnColourId, Colours::accent);
        b->setColour (juce::TextButton::textColourOnId, Colours::textOnAccent);
        b->onClick = [this, i]
        {
            picked = i;
            if (onPickPreset) onPickPreset (i);
            repaint();
        };
        addChildComponent (b);
    }
    layoutButtons();
}

void OnboardingOverlay::start()
{
    picked = -1;
    for (auto* b : presetButtons)
        b->setToggleState (false, juce::dontSendNotification);
    session.stop();
    goTo (0);
    setVisible (true);
    toFront (false);
    next.grabKeyboardFocus();
}

void OnboardingOverlay::goTo (int s)
{
    step = juce::jlimit (0, numSteps - 1, s);
    session.stop();
    layoutButtons();
    updateDescription();
    repaint();
}

void OnboardingOverlay::startMeasuring()
{
    session.start();
    result.reset();
    measured = false;
    resultText = {};
    layoutButtons();
    updateDescription();
    repaint();
}

void OnboardingOverlay::feedInput (float peak, double dt)
{
    shownDb = juce::jmax (juce::Decibels::gainToDecibels (peak, -100.0f), shownDb - 40.0f * (float) dt);   // queda de 40 dB/s, como o medidor
    session.feed (peak, dt);
    if (session.isDone())
        finishMeasuring();
    repaint();
}

void OnboardingOverlay::finishMeasuring()
{
    session.stop();
    measured = true;

    auto* param = state.getParameter (gainId);
    const auto range = state.getParameterRange (gainId);
    const float current = param != nullptr ? param->convertFrom0to1 (param->getValue()) : 0.0f;
    result = calibration::compute (session.getPeak(), current, range.start, range.end);

    if (! result)
        resultText = "Não chegou sinal. Confira a interface e o canal de entrada no passo 1 e meça de novo."_u;
    else
    {
        if (param != nullptr)
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->convertTo0to1 (result->gainDb));
            param->endChangeGesture();
        }
        resultText = "Pico medido: " + dbText (result->peakDb) + ". Input Gain ajustado para "
                     + (result->gainDb < 0.0f ? "−"_u : juce::String ("+")) + juce::String (std::abs (result->gainDb), 1).replace (".", ",") + " dB."
                     + (result->limited ? " O ganho chegou ao limite: aumente o volume na interface de áudio e meça de novo."_u : juce::String());
    }
    layoutButtons();
    updateDescription();
}

void OnboardingOverlay::updateDescription()
{
    static const char* steps[] = { "Passo 1 de 3: interface de áudio e canal de entrada",
                                   "Passo 2 de 3: calibrar a entrada",
                                   "Passo 3 de 3: preset inicial" };
    setDescription (juce::String::fromUTF8 (steps[step]) + (resultText.isNotEmpty() && step == 1 ? ". " + resultText : juce::String()));
}

void OnboardingOverlay::layoutButtons()
{
    back.setVisible (step > 0);
    next.setButtonText (step == numSteps - 1 ? "Concluir" : "Continuar");
    measure.setVisible (step == 1);
    canPick = ! canPickPreset || canPickPreset();
    for (auto* b : presetButtons)
    {
        b->setVisible (step == numSteps - 1);
        b->setEnabled (canPick);
    }
    measure.setEnabled (! session.isRunning());
    measure.setButtonText (measured ? "Medir de novo" : "Começar a medir"_u);
    measure.setColour (juce::TextButton::buttonColourId, measured ? Colours::bgPanel : Colours::accent);
    next.setColour (juce::TextButton::buttonColourId, step == 1 && ! measured ? Colours::bgPanel : Colours::accent);
    resized();
}

void OnboardingOverlay::resized()
{
    box = juce::Rectangle<int> (boxWidth, boxHeight).withCentre (getLocalBounds().getCentre());
    auto inner = box.reduced (Space::xl);

    auto footer = inner.removeFromBottom (buttonHeight);
    skip.setBounds (footer.removeFromLeft (88));
    next.setBounds (footer.removeFromRight (next.getButtonText().length() > 9 ? 120 : 112));
    footer.removeFromRight (Space::s);
    back.setBounds (footer.removeFromRight (88));

    inner.removeFromTop (Space::xl + 36 + Space::m);   // rótulo do passo e título
    body = inner.withTrimmedBottom (Space::m);
    barArea = juce::Rectangle<int> (body.getWidth(), barHeight + 18).withPosition (body.getX(), body.getY() + (step == 0 ? 104 : 112));
    measure.setBounds (body.getX(), body.getY() + 172, 168, buttonHeight);

    const int cols = 3, gap = Space::s, w = (body.getWidth() - gap * (cols - 1)) / cols;
    for (int i = 0; i < presetButtons.size(); ++i)
        presetButtons[i]->setBounds (body.getX() + (i % cols) * (w + gap), body.getY() + 34 + (i / cols) * (buttonHeight + gap), w, buttonHeight);
}

bool OnboardingOverlay::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey)
    {
        if (onFinished) onFinished();
        return true;
    }
    return false;
}

void OnboardingOverlay::drawBar (juce::Graphics& g, juce::Rectangle<float> r, bool withTarget) const
{
    using namespace Theme::Colours;

    const auto track = r.removeFromTop ((float) barHeight);
    g.setColour (bgSunken);
    g.fillRoundedRectangle (track, 4.0f);

    // mesmas cores do medidor da cadeia (DESIGN.md §4): verde-âmbar até -6 dBFS, âmbar até -1, danger acima
    const float w = track.getWidth() * toProportion (shownDb);
    juce::ColourGradient levels (success, track.getX(), 0.0f, danger, track.getRight(), 0.0f, false);
    levels.addColour (toProportion (-6.0f), accent);
    levels.addColour (toProportion (-1.0f), accent);
    levels.addColour (toProportion (-0.5f), danger);
    g.setGradientFill (levels);
    g.fillRoundedRectangle (track.withWidth (juce::jmax (0.0f, w)), 4.0f);

    // marcas 0, -6, -12, -24, -48 dB (as do medidor)
    g.setFont (font (Type::small));
    for (float db : { -48.0f, -24.0f, -12.0f, -6.0f, 0.0f })
    {
        const float x = track.getX() + track.getWidth() * toProportion (db);
        const bool target = withTarget && juce::approximatelyEqual (db, calibration::targetPeakDb);
        g.setColour (target ? success : lineStrong);
        g.fillRect (juce::Rectangle<float> (target ? 2.0f : 1.0f, track.getHeight() + (target ? 6.0f : 3.0f)).withCentre ({ x, track.getCentreY() }));
        g.setColour (target ? success : textSecondary);
        g.drawText (juce::approximatelyEqual (db, 0.0f) ? "0" : "−"_u + juce::String ((int) -db), juce::Rectangle<float> (40.0f, 14.0f).withCentre ({ x, r.getY() + 10.0f }),
                    juce::Justification::centred, false);
    }
}

void OnboardingOverlay::paint (juce::Graphics& g)
{
    using namespace Theme::Colours;

    g.fillAll (bgSunken.withAlpha (0.9f));

    drawShadow (g, box.toFloat(), Radius::panel, 0.6f);
    g.setColour (bgRaised);
    g.fillRoundedRectangle (box.toFloat(), Radius::panel);
    g.setColour (line);
    g.drawRoundedRectangle (box.toFloat().reduced (0.5f), Radius::panel, 1.0f);

    static const char* titles[] = { "Interface de áudio e entrada", "Calibrar a entrada", "Preset inicial" };
    auto top = box.reduced (Space::xl).withHeight (Space::xl + 36);
    g.setFont (font (Type::label));
    g.setColour (accent);
    g.drawText (labelText ("Primeira abertura · passo "_u + juce::String (step + 1) + " de " + juce::String (numSteps)), top.removeFromTop (16),
                juce::Justification::centredLeft, false);
    g.setFont (font (Type::display));
    g.setColour (textPrimary);
    g.drawText (juce::String::fromUTF8 (titles[step]), top.withTrimmedTop (Space::xs), juce::Justification::centredLeft, false);

    // indicador de passos, ao centro do rodapé
    {
        const float cy = (float) box.getBottom() - Space::xl - buttonHeight * 0.5f;
        for (int i = 0; i < numSteps; ++i)
        {
            g.setColour (i == step ? accent : lineStrong);
            g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ (float) box.getCentreX() + (float) (i - 1) * 20.0f, cy }));
        }
    }

    g.setFont (font (Type::body));
    g.setColour (textSecondary);
    auto text = body.withHeight (100);
    const auto paragraph = [&] (const juce::String& s, int lines)
    {
        g.drawFittedText (s, text.removeFromTop (22 * lines), juce::Justification::topLeft, lines);
        text.removeFromTop (Space::s);
    };

    if (step == 0)
    {
        paragraph ("Escolha a interface de áudio e o canal onde a guitarra está ligada."_u, 1);
        paragraph ("No app, abra Options > Audio/MIDI Settings na barra da janela. Como plugin, o programa host define a entrada."_u, 2);
        g.setFont (font (Type::label));
        g.setColour (textSecondary);
        g.drawText (labelText ("Nível de entrada"_u), barArea.withHeight (16).translated (0, -22), juce::Justification::centredLeft, false);
        drawBar (g, barArea.toFloat(), false);

        const bool signal = shownDb > calibration::silenceDb;
        g.setFont (font (Type::value));
        g.setColour (signal ? success : textSecondary);
        g.drawText (signal ? "Sinal detectado: " + dbText (shownDb) : "Toque uma corda: a barra deve se mexer."_u,
                    body.withTop (barArea.getBottom() + Space::xs).withHeight (20), juce::Justification::centredLeft, false);
    }
    else if (step == 1)
    {
        paragraph ("Toque o mais forte que puder por 5 segundos. O ganho de entrada é ajustado para o pico ficar perto de −12 dBFS."_u, 2);
        const bool running = session.isRunning();
        g.setFont (font (Type::value));
        g.setColour (measured && ! result ? danger : measured ? success : textPrimary);
        const auto status = running ? "Medindo… "_u + juce::String (juce::jmax (0, (int) std::ceil (calibration::durationSeconds - session.getElapsed()))) + " s"
                                      + (session.getPeak() > 0.0f ? ". Pico até agora: "_u + dbText (juce::Decibels::gainToDecibels (session.getPeak(), -100.0f)) : juce::String())
                                    : resultText;
        g.drawFittedText (status, text.removeFromTop (44), juce::Justification::topLeft, 2);

        drawBar (g, barArea.translated (0, -6).toFloat(), true);
        g.setFont (font (Type::small));
        g.setColour (success);
        g.drawText ("alvo −12 dBFS"_u, barArea.translated (0, 20), juce::Justification::centredRight, false);
    }
    else
    {
        paragraph ("Escolha um preset para começar."_u, 1);
        g.setFont (font (Type::value));
        g.setColour (canPick ? textSecondary : danger);
        g.drawFittedText (canPick ? "Os presets de fábrica usam só os blocos do Timbrex e não trazem captura de amp: carregue um arquivo .nam no bloco Amp (capturas grátis em tone3000.com). Dá para trocar de preset depois, na barra superior."_u
                                  : "O preset atual tem mudanças não salvas. Salve (Cmd/Ctrl+S) antes de escolher outro por aqui; ou conclua e use o seletor de preset."_u,
                          body.withTrimmedTop (34 + 2 * (buttonHeight + Space::s) + Space::xs), juce::Justification::topLeft, 4);
    }
}

} // namespace ui
