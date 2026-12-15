#include "PluginProcessor.h"
#include "Text.h"
#include "PluginEditor.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace
{
    const juce::Identifier namPathId { "namPath" };
    const juce::Identifier irPathId  { "irPath" };

    juce::String formatDb (float v, int)  { return juce::String (v, 1) + " dB"; }
    juce::String formatMs (float v, int)  { return juce::String (juce::roundToInt (v)) + " ms"; }
    juce::String formatPct (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }
}

TimbrexProcessor::TimbrexProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Entrada", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Saída"_u, juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Timbrex", createLayout())
{
    pInputGain     = apvts.getRawParameterValue (ParamIDs::inputGain);
    pGateThreshold = apvts.getRawParameterValue (ParamIDs::gateThreshold);
    pAmpBypass     = apvts.getRawParameterValue (ParamIDs::ampBypass);
    pCabBypass     = apvts.getRawParameterValue (ParamIDs::cabBypass);
    pDelayTime     = apvts.getRawParameterValue (ParamIDs::delayTime);
    pDelayFeedback = apvts.getRawParameterValue (ParamIDs::delayFeedback);
    pDelayMix      = apvts.getRawParameterValue (ParamIDs::delayMix);
    pReverbSize    = apvts.getRawParameterValue (ParamIDs::reverbSize);
    pReverbDamping = apvts.getRawParameterValue (ParamIDs::reverbDamping);
    pReverbMix     = apvts.getRawParameterValue (ParamIDs::reverbMix);
    pOutputGain    = apvts.getRawParameterValue (ParamIDs::outputGain);

    startTimerHz (10);
}

TimbrexProcessor::~TimbrexProcessor()
{
    stopTimer();
}

juce::AudioProcessorValueTreeState::ParameterLayout TimbrexProcessor::createLayout()
{
    using namespace juce;
    using Float = AudioParameterFloat;
    using Attr  = AudioParameterFloatAttributes;

    auto db  = Attr().withStringFromValueFunction (formatDb);
    auto ms  = Attr().withStringFromValueFunction (formatMs);
    auto pct = Attr().withStringFromValueFunction (formatPct);

    AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<Float> (ParameterID { ParamIDs::inputGain, 1 }, "Ganho de entrada",
                                         NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f, db));
    layout.add (std::make_unique<Float> (ParameterID { ParamIDs::gateThreshold, 1 }, "Noise gate",
                                         NormalisableRange<float> (-100.0f, 0.0f, 0.1f), -80.0f, db));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::ampBypass, 1 }, "Desligar amp", false));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::cabBypass, 1 }, "Desligar gabinete", false));

    layout.add (std::make_unique<Float> (ParameterID { ParamIDs::delayTime, 1 }, "Delay: tempo",
                                         NormalisableRange<float> (10.0f, 1500.0f, 1.0f, 0.5f), 380.0f, ms));
    layout.add (std::make_unique<Float> (ParameterID { ParamIDs::delayFeedback, 1 }, "Delay: repetições"_u,
                                         NormalisableRange<float> (0.0f, 0.9f, 0.01f), 0.35f, pct));
    layout.add (std::make_unique<Float> (ParameterID { ParamIDs::delayMix, 1 }, "Delay: mix",
                                         NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f, pct));

    layout.add (std::make_unique<Float> (ParameterID { ParamIDs::reverbSize, 1 }, "Reverb: tamanho",
                                         NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.5f, pct));
    layout.add (std::make_unique<Float> (ParameterID { ParamIDs::reverbDamping, 1 }, "Reverb: abafamento",
                                         NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.4f, pct));
    layout.add (std::make_unique<Float> (ParameterID { ParamIDs::reverbMix, 1 }, "Reverb: mix",
                                         NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f, pct));

    layout.add (std::make_unique<Float> (ParameterID { ParamIDs::outputGain, 1 }, "Volume de saída"_u,
                                         NormalisableRange<float> (-40.0f, 12.0f, 0.1f), -6.0f, db));
    return layout;
}

bool TimbrexProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in  = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();

    const bool inOk  = in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
    const bool outOk = out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
    return inOk && outOk;
}

void TimbrexProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate.store (sampleRate);

    const auto numOut = (juce::uint32) juce::jmax (1, getTotalNumOutputChannels());
    const juce::dsp::ProcessSpec mono   { sampleRate, (juce::uint32) samplesPerBlock, 1 };
    const juce::dsp::ProcessSpec stereo { sampleRate, (juce::uint32) samplesPerBlock, numOut };

    inGain.prepare (mono);
    inGain.setRampDurationSeconds (0.02);

    gate.prepare (mono);
    gate.setRatio (10.0f);
    gate.setAttack (1.0f);
    gate.setRelease (80.0f);

    amp.prepare (sampleRate, samplesPerBlock);
    cab.prepare (mono);

    delay.prepare (stereo);
    reverb.prepare (stereo);

    outGain.prepare (stereo);
    outGain.setRampDurationSeconds (0.02);
}

void TimbrexProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    const int numOut = getTotalNumOutputChannels();

    // Guitarra entra no canal 1 da interface; tudo é processado em mono até o gabinete.
    for (int ch = getTotalNumInputChannels(); ch < numOut; ++ch)
        buffer.clear (ch, 0, numSamples);

    float* monoData = buffer.getWritePointer (0);
    juce::dsp::AudioBlock<float> monoBlock (&monoData, 1, (size_t) numSamples);
    juce::dsp::ProcessContextReplacing<float> monoCtx (monoBlock);

    inGain.setGainDecibels (pInputGain->load());
    inGain.process (monoCtx);
    inputPeak.store (juce::jmax (inputPeak.load(), buffer.getMagnitude (0, 0, numSamples)));

    gate.setThreshold (pGateThreshold->load());
    gate.process (monoCtx);

    if (pAmpBypass->load() < 0.5f)
        amp.process (monoData, numSamples);

    if (irLoaded.load() && pCabBypass->load() < 0.5f)
        cab.process (monoCtx);

    // Mono -> estéreo
    for (int ch = 1; ch < numOut; ++ch)
        buffer.copyFrom (ch, 0, buffer, 0, 0, numSamples);

    juce::dsp::AudioBlock<float> outBlock (buffer.getArrayOfWritePointers(), (size_t) numOut, (size_t) numSamples);
    juce::dsp::ProcessContextReplacing<float> outCtx (outBlock);

    delay.setParameters (pDelayTime->load(), pDelayFeedback->load(), pDelayMix->load());
    delay.process (buffer);

    const float reverbMix = pReverbMix->load();
    juce::dsp::Reverb::Parameters rp;
    rp.roomSize = pReverbSize->load();
    rp.damping  = pReverbDamping->load();
    rp.wetLevel = reverbMix * 0.6f;
    rp.dryLevel = 1.0f;
    rp.width    = 1.0f;
    reverb.setParameters (rp);
    if (reverbMix > 0.0f)
        reverb.process (outCtx);

    outGain.setGainDecibels (pOutputGain->load());
    outGain.process (outCtx);

    outputPeak.store (juce::jmax (outputPeak.load(), buffer.getMagnitude (0, numSamples)));
}

// ---------------------------------------------------------------------------
// Arquivos
// ---------------------------------------------------------------------------
juce::String TimbrexProcessor::loadNamFile (const juce::File& file)
{
    const auto error = amp.loadModel (file);
    if (error.isEmpty())
    {
        namFile = file;
        apvts.state.setProperty (namPathId, file.getFullPathName(), nullptr);
    }
    return error;
}

juce::String TimbrexProcessor::loadIrFile (const juce::File& file)
{
    if (! file.existsAsFile())
        return "Arquivo não encontrado: "_u + file.getFullPathName();

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    if (std::unique_ptr<juce::AudioFormatReader> reader { fm.createReaderFor (file) }; reader == nullptr)
        return "Formato de IR não reconhecido (use .wav ou .aiff)."_u;

    cab.loadImpulseResponse (file,
                             juce::dsp::Convolution::Stereo::no,
                             juce::dsp::Convolution::Trim::yes,
                             0,
                             juce::dsp::Convolution::Normalise::yes);
    irLoaded.store (true);
    irFile = file;
    apvts.state.setProperty (irPathId, file.getFullPathName(), nullptr);
    return {};
}

void TimbrexProcessor::clearNam()
{
    amp.clearModel();
    namFile = juce::File();
    apvts.state.removeProperty (namPathId, nullptr);
}

void TimbrexProcessor::clearIr()
{
    irLoaded.store (false);
    irFile = juce::File();
    apvts.state.removeProperty (irPathId, nullptr);
}

void TimbrexProcessor::timerCallback()
{
    amp.releaseRetiredModels();
}

// ---------------------------------------------------------------------------
// Presets / estado
// ---------------------------------------------------------------------------
void TimbrexProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void TimbrexProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;

    const auto state = juce::ValueTree::fromXml (*xml);
    apvts.replaceState (state);

    const auto namPath = state.getProperty (namPathId).toString();
    const auto irPath  = state.getProperty (irPathId).toString();

    juce::MessageManager::callAsync ([safeThis = juce::WeakReference<TimbrexProcessor> (this), namPath, irPath]
    {
        auto* self = safeThis.get();
        if (self == nullptr)
            return;

        if (namPath.isNotEmpty()) self->loadNamFile (juce::File (namPath));
        if (irPath.isNotEmpty())  self->loadIrFile (juce::File (irPath));
    });
}

juce::AudioProcessorEditor* TimbrexProcessor::createEditor()
{
    return new TimbrexEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TimbrexProcessor();
}
