#pragma once

#include <juce_dsp/juce_dsp.h>

#include <cmath>
#include <vector>

/** Limitador da saída do app: segura os picos em -1 dBFS para o volume subir sem estourar no conversor.
    Ganho ligado entre os canais (um pico em L abaixa L e R igual). Dois modos:
    - lookahead: atrasa o sinal ~1 ms e já chega no pico com o ganho certo; o mais transparente.
      Mínimo deslizante do ganho necessário (1 ms) -> release -> média móvel de 1 ms: a média de valores <= ao ganho do
      pico nunca passa dele, então a saída não passa do teto (pico de amostra, não true peak; o -1 dBFS dá a folga).
    - instant: sem latência; o ganho cai na hora (envoltória de pico com release). Não passa do teto, mas o ataque
      instantâneo distorce um pouco quando trabalha muito.
    Ligar, desligar e trocar o modo faz uma rampa de 20 ms (ao ligar, o seco da rampa ainda pode passar do teto por 20 ms). Os dois caminhos rodam sempre (custo pequeno), para a rampa
    não começar de um atraso velho. prepare() aloca; o resto não. */
class OutputLimiter
{
public:
    enum class Mode { lookahead, instant };
    static constexpr float ceilingDb = -1.0f;
    static constexpr double lookaheadMs = 1.0, releaseMs = 80.0, rampSeconds = 0.02;

    /** Latência de um estado, sem precisar do objeto (o timer do processor lê os parâmetros, não o limitador). */
    static int latencyFor (double rate, bool on, Mode m) noexcept { return on && m == Mode::lookahead ? windowFor (rate) - 1 : 0; }

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate > 0.0 ? spec.sampleRate : 48000.0;
        channels = (int) juce::jmax (1u, spec.numChannels);
        window = windowFor (sampleRate);
        delay.assign ((size_t) (channels * window), 0.0f);
        box.assign ((size_t) window, 1.0f);
        dequeValue.assign ((size_t) window + 1, 1.0f);
        dequeIndex.assign ((size_t) window + 1, 0);
        releaseCoeff = (float) std::exp (-1.0 / (releaseMs * 0.001 * sampleRate));
        lookWeight.reset (sampleRate, rampSeconds);
        instantWeight.reset (sampleRate, rampSeconds);
        applyTargets (true);
        reset();
    }

    void reset() noexcept
    {
        std::fill (delay.begin(), delay.end(), 0.0f);
        std::fill (box.begin(), box.end(), 1.0f);
        boxSum = (double) window;
        writePos = 0;
        head = tail = 0;
        sampleIndex = 0;
        released = 1.0f;
        envelope = 0.0f;
    }

    void setEnabled (bool on) noexcept { if (on != enabled) { enabled = on; applyTargets (false); } }
    void setMode (Mode m) noexcept { if (m != mode) { mode = m; applyTargets (false); } }

    /** Latência do estado pedido (o host recebe pelo timer do processor). */
    int getLatencySamples() const noexcept { return enabled && mode == Mode::lookahead ? window - 1 : 0; }

    void process (juce::dsp::ProcessContextReplacing<float>& context) noexcept
    {
        auto& out = context.getOutputBlock();
        const int numCh = juce::jmin ((int) out.getNumChannels(), channels);
        const int n = (int) out.getNumSamples();
        if (! enabled && ! lookWeight.isSmoothing() && ! instantWeight.isSmoothing())
        {   // desligado e parado: a saída é a entrada. Os caminhos continuam alimentados para a rampa de ligar.
            feed (out, numCh, n);
            return;
        }

        const float ceiling = juce::Decibels::decibelsToGain (ceilingDb);
        const float invWindow = 1.0f / (float) window;
        for (int i = 0; i < n; ++i)
        {
            float peak = 0.0f;
            for (int ch = 0; ch < numCh; ++ch)
                peak = juce::jmax (peak, std::abs (out.getSample (ch, i)));
            if (! std::isfinite (peak)) peak = 0.0f;   // um Inf travaria a envoltória (Inf x release = Inf) e calaria o modo instantâneo
            const float lookGain = nextLookaheadGain (peak > ceiling ? ceiling / peak : 1.0f);
            envelope = juce::jmax (peak, envelope * releaseCoeff);
            const float instantGain = envelope > ceiling ? ceiling / envelope : 1.0f;

            const float wl = lookWeight.getNextValue(), wi = instantWeight.getNextValue(), wd = 1.0f - wl - wi;
            const int oldest = (writePos + 1) % window;   // x[n - (window - 1)], depois de escrever x[n]
            for (int ch = 0; ch < numCh; ++ch)
            {
                float* line = delay.data() + (size_t) ch * (size_t) window;
                const float x = out.getSample (ch, i);
                line[writePos] = x;
                out.setSample (ch, i, wd * x + wl * line[oldest] * lookGain * invWindow + wi * x * instantGain);
            }
            writePos = oldest;
        }
    }

private:
    static int windowFor (double rate) noexcept { return juce::jmax (1, (int) std::lround (lookaheadMs * 0.001 * rate)); }

    // Mínimo deslizante (fila monotônica) do ganho necessário, release e soma da média móvel. Devolve a soma (o chamador divide).
    float nextLookaheadGain (float required) noexcept
    {
        const int cap = window + 1;
        while (head != tail && dequeValue[(size_t) ((tail + cap - 1) % cap)] >= required)
            tail = (tail + cap - 1) % cap;
        dequeValue[(size_t) tail] = required;
        dequeIndex[(size_t) tail] = sampleIndex;
        tail = (tail + 1) % cap;
        while (dequeIndex[(size_t) head] <= sampleIndex - window)
            head = (head + 1) % cap;
        const float held = dequeValue[(size_t) head];

        released = juce::jmin (held, 1.0f - (1.0f - released) * releaseCoeff);   // cai na hora, sobe com o release
        const int slot = (int) (sampleIndex % window);
        boxSum += (double) released - (double) box[(size_t) slot];
        box[(size_t) slot] = released;
        ++sampleIndex;
        return (float) boxSum;
    }

    // Desligado: alimenta atraso, fila e envoltória sem mexer na saída.
    void feed (juce::dsp::AudioBlock<float>& out, int numCh, int n) noexcept
    {
        const float ceiling = juce::Decibels::decibelsToGain (ceilingDb);
        for (int i = 0; i < n; ++i)
        {
            float peak = 0.0f;
            for (int ch = 0; ch < numCh; ++ch)
            {
                const float x = out.getSample (ch, i);
                peak = juce::jmax (peak, std::abs (x));
                delay[(size_t) ch * (size_t) window + (size_t) writePos] = x;
            }
            if (! std::isfinite (peak)) peak = 0.0f;
            nextLookaheadGain (peak > ceiling ? ceiling / peak : 1.0f);
            envelope = juce::jmax (peak, envelope * releaseCoeff);
            writePos = (writePos + 1) % window;
        }
    }

    void applyTargets (bool immediate) noexcept
    {
        const float l = enabled && mode == Mode::lookahead ? 1.0f : 0.0f;
        const float in = enabled && mode == Mode::instant ? 1.0f : 0.0f;
        if (immediate)
        {
            lookWeight.setCurrentAndTargetValue (l);
            instantWeight.setCurrentAndTargetValue (in);
        }
        else
        {
            lookWeight.setTargetValue (l);
            instantWeight.setTargetValue (in);
        }
    }

    double sampleRate = 48000.0;
    int channels = 2, window = 48, writePos = 0, head = 0, tail = 0;
    long long sampleIndex = 0;
    bool enabled = true;
    Mode mode = Mode::lookahead;
    float releaseCoeff = 0.0f, released = 1.0f, envelope = 0.0f;
    double boxSum = 0.0;
    std::vector<float> delay, box, dequeValue;
    std::vector<long long> dequeIndex;
    juce::SmoothedValue<float> lookWeight, instantWeight;
};
