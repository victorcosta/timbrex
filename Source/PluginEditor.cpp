#include "PluginEditor.h"
#include "Text.h"

namespace Colours
{
    const juce::Colour background { 0xff17181c };
    const juce::Colour panel      { 0xff22242a };
    const juce::Colour accent     { 0xffe8a33d };
    const juce::Colour text       { 0xffe6e6e6 };
    const juce::Colour dimText    { 0xff8c8f99 };
    const juce::Colour error      { 0xffe5534b };
}

// ---------------------------------------------------------------------------
Knob::Knob (juce::AudioProcessorValueTreeState& state, const juce::String& paramId, const juce::String& labelText)
    : attachment (state, paramId, slider)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 72, 18);
    slider.setColour (juce::Slider::rotarySliderFillColourId, Colours::accent);
    slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (slider);

    label.setText (labelText, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setColour (juce::Label::textColourId, Colours::dimText);
    addAndMakeVisible (label);
}

void Knob::resized()
{
    auto r = getLocalBounds();
    label.setBounds (r.removeFromBottom (18));
    slider.setBounds (r);
}

// ---------------------------------------------------------------------------
void PeakMeter::setLevel (float newPeak)
{
    // Sobe na hora, desce devagar.
    level = juce::jmax (newPeak, level * 0.85f);
    repaint();
}

void PeakMeter::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (Colours::panel.darker (0.4f));
    g.fillRoundedRectangle (r, 3.0f);

    const float db = juce::Decibels::gainToDecibels (level, -60.0f);
    const float proportion = juce::jmap (db, -60.0f, 0.0f, 0.0f, 1.0f);
    auto filled = r.withTop (r.getBottom() - r.getHeight() * juce::jlimit (0.0f, 1.0f, proportion));

    g.setColour (level >= 0.99f ? Colours::error : Colours::accent);
    g.fillRoundedRectangle (filled, 3.0f);
}

// ---------------------------------------------------------------------------
TimbrexEditor::TimbrexEditor (TimbrexProcessor& p)
    : AudioProcessorEditor (&p),
      processor (p),
      ampBypassAtt (p.apvts, ParamIDs::ampBypass, ampBypass),
      cabBypassAtt (p.apvts, ParamIDs::cabBypass, cabBypass),
      inputGain     (p.apvts, ParamIDs::inputGain,     "Ganho"),
      gate          (p.apvts, ParamIDs::gateThreshold, "Gate"),
      delayTime     (p.apvts, ParamIDs::delayTime,     "Tempo"),
      delayFeedback (p.apvts, ParamIDs::delayFeedback, "Repetições"_u),
      delayMix      (p.apvts, ParamIDs::delayMix,      "Mix"),
      reverbSize    (p.apvts, ParamIDs::reverbSize,    "Tamanho"),
      reverbDamping (p.apvts, ParamIDs::reverbDamping, "Abafamento"),
      reverbMix     (p.apvts, ParamIDs::reverbMix,     "Mix"),
      outputGain    (p.apvts, ParamIDs::outputGain,    "Volume")
{
    setOpaque (true);

    for (auto* b : { &loadNamButton, &loadIrButton, &clearNamButton, &clearIrButton })
    {
        b->setColour (juce::TextButton::buttonColourId, Colours::panel.brighter (0.15f));
        addAndMakeVisible (b);
    }
    loadNamButton.onClick  = [this] { chooseNam(); };
    loadIrButton.onClick   = [this] { chooseIr(); };
    clearNamButton.onClick = [this] { processor.clearNam(); refreshFileLabels(); };
    clearIrButton.onClick  = [this] { processor.clearIr();  refreshFileLabels(); };

    for (auto* l : { &namLabel, &irLabel, &statusLabel })
    {
        l->setColour (juce::Label::textColourId, Colours::text);
        addAndMakeVisible (l);
    }
    statusLabel.setJustificationType (juce::Justification::centredLeft);

    for (auto* t : { &ampBypass, &cabBypass })
    {
        t->setColour (juce::ToggleButton::textColourId, Colours::dimText);
        addAndMakeVisible (t);
    }

    for (auto* k : { &inputGain, &gate, &delayTime, &delayFeedback, &delayMix,
                     &reverbSize, &reverbDamping, &reverbMix, &outputGain })
        addAndMakeVisible (k);

    addAndMakeVisible (inMeter);
    addAndMakeVisible (outMeter);

    refreshFileLabels();
    setSize (860, 420);
    startTimerHz (30);
}

TimbrexEditor::~TimbrexEditor()
{
    stopTimer();
}

void TimbrexEditor::chooseNam()
{
    chooser = std::make_unique<juce::FileChooser> ("Escolha uma captura NAM",
                                                   processor.getNamFile().getParentDirectory(),
                                                   "*.nam");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();
                              if (file == juce::File())
                                  return;

                              const auto error = processor.loadNamFile (file);
                              refreshFileLabels();
                              if (error.isNotEmpty())
                                  showStatus (error, true);
                          });
}

void TimbrexEditor::chooseIr()
{
    chooser = std::make_unique<juce::FileChooser> ("Escolha uma IR de gabinete",
                                                   processor.getIrFile().getParentDirectory(),
                                                   "*.wav;*.aif;*.aiff");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();
                              if (file == juce::File())
                                  return;

                              const auto error = processor.loadIrFile (file);
                              refreshFileLabels();
                              if (error.isNotEmpty())
                                  showStatus (error, true);
                          });
}

void TimbrexEditor::refreshFileLabels()
{
    const auto nam = processor.getNamFile();
    const auto ir  = processor.getIrFile();

    namLabel.setText (nam == juce::File() ? "Nenhuma captura (sinal limpo)" : nam.getFileNameWithoutExtension(),
                      juce::dontSendNotification);
    irLabel.setText (ir == juce::File() ? "Nenhuma IR" : ir.getFileNameWithoutExtension(),
                     juce::dontSendNotification);
    clearNamButton.setEnabled (nam != juce::File());
    clearIrButton.setEnabled (ir != juce::File());

    // Aviso de taxa de amostragem: capturas NAM normalmente são treinadas em 48 kHz.
    const double modelRate = processor.getNamModelSampleRate();
    const double hostRate  = processor.getCurrentSampleRate();
    if (nam != juce::File() && modelRate > 0.0 && hostRate > 0.0 && std::abs (modelRate - hostRate) > 1.0)
        showStatus ("Atenção: a captura foi feita em "_u + juce::String (modelRate / 1000.0, 1)
                        + " kHz e o áudio está em "_u + juce::String (hostRate / 1000.0, 1)
                        + " kHz. Ajuste a taxa da interface para o timbre ficar fiel.",
                    true);
    else
        showStatus ({}, false);
}

void TimbrexEditor::showStatus (const juce::String& text, bool isError)
{
    statusLabel.setText (text, juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId, isError ? Colours::error : Colours::dimText);
}

void TimbrexEditor::timerCallback()
{
    inMeter.setLevel (processor.getInputPeak());
    outMeter.setLevel (processor.getOutputPeak());
}

void TimbrexEditor::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);

    auto drawPanel = [&g] (juce::Rectangle<int> r, const juce::String& title)
    {
        g.setColour (Colours::panel);
        g.fillRoundedRectangle (r.toFloat(), 8.0f);
        g.setColour (Colours::accent);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (title.toUpperCase(), r.reduced (12, 8).removeFromTop (16), juce::Justification::topLeft);
    };

    auto area = getLocalBounds().reduced (12);
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText ("Timbrex", area.removeFromTop (32), juce::Justification::centredLeft);

    area.removeFromTop (6);
    auto top = area.removeFromTop (124);
    drawPanel (top.removeFromLeft (top.getWidth() / 2 - 6), "Amp (NAM)");
    top.removeFromLeft (12);
    drawPanel (top, "Gabinete (IR)");

    area.removeFromTop (12);
    auto bottom = area.removeFromTop (220);
    const int w = (bottom.getWidth() - 36) / 4;
    drawPanel (bottom.removeFromLeft (w), "Entrada");      bottom.removeFromLeft (12);
    drawPanel (bottom.removeFromLeft (w + 40), "Delay");   bottom.removeFromLeft (12);
    drawPanel (bottom.removeFromLeft (w + 20), "Reverb");  bottom.removeFromLeft (12);
    drawPanel (bottom, "Saída"_u);
}

void TimbrexEditor::resized()
{
    auto area = getLocalBounds().reduced (12);
    area.removeFromTop (32);

    statusLabel.setBounds (getLocalBounds().removeFromBottom (28).reduced (16, 4));

    area.removeFromTop (6);
    auto top = area.removeFromTop (124);

    auto layoutFilePanel = [] (juce::Rectangle<int> r, juce::TextButton& load, juce::TextButton& clear,
                               juce::Label& name, juce::ToggleButton& bypass)
    {
        r = r.reduced (12);
        r.removeFromTop (22);
        auto row = r.removeFromTop (30);
        clear.setBounds (row.removeFromRight (30));
        row.removeFromRight (6);
        load.setBounds (row);
        r.removeFromTop (6);
        name.setBounds (r.removeFromTop (22));
        bypass.setBounds (r.removeFromTop (24));
    };

    layoutFilePanel (top.removeFromLeft (top.getWidth() / 2 - 6), loadNamButton, clearNamButton, namLabel, ampBypass);
    top.removeFromLeft (12);
    layoutFilePanel (top, loadIrButton, clearIrButton, irLabel, cabBypass);

    area.removeFromTop (12);
    auto bottom = area.removeFromTop (220);
    const int w = (bottom.getWidth() - 36) / 4;

    auto knobRow = [] (juce::Rectangle<int> r, std::initializer_list<Knob*> knobs, PeakMeter* meter)
    {
        r = r.reduced (10);
        r.removeFromTop (26);
        if (meter != nullptr)
        {
            meter->setBounds (r.removeFromRight (10).reduced (0, 10));
            r.removeFromRight (6);
        }
        const int kw = r.getWidth() / (int) knobs.size();
        for (auto* k : knobs)
            k->setBounds (r.removeFromLeft (kw).withSizeKeepingCentre (kw, juce::jmin (r.getHeight(), 130)));
    };

    knobRow (bottom.removeFromLeft (w), { &inputGain, &gate }, &inMeter);             bottom.removeFromLeft (12);
    knobRow (bottom.removeFromLeft (w + 40), { &delayTime, &delayFeedback, &delayMix }, nullptr); bottom.removeFromLeft (12);
    knobRow (bottom.removeFromLeft (w + 20), { &reverbSize, &reverbDamping, &reverbMix }, nullptr); bottom.removeFromLeft (12);
    knobRow (bottom, { &outputGain }, &outMeter);
}
