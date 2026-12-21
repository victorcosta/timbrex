#include "Reverb.h"

#include "MixLaw.h"
#include "ReverbEngines.h"

#include <cmath>

namespace
{
    using ReverbEngines::DecayPoint;

    // Grade da tabela de nível: Decay x High Damp x (Low Damp, ou Spin na mola).
    constexpr float sizeGrid[] { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
    constexpr float dampGrid[] { 0.0f, 0.4f, 1.0f };
    constexpr float axisGrid[] { 0.0f, 0.5f, 1.0f };
    constexpr float diffusionGrid[] { 0.0f, 0.25f, 0.5f, 0.8f, 1.0f };   // difusão do Cloud (0,8 = padrão)
    constexpr int numSize = 5, numDamp = 3, numAxis = 3;

    struct TypeInfo
    {
        float rtMin, rtMax;           // RT60 dos médios (s) no Decay 0 e 1
        const DecayPoint* decay; int numDecay;
        const float* trimDb;          // [Decay][High Damp][eixo 3], ganho do wet em dB
    };

    // ---- Tabelas medidas: geradas pelo TimbrexReverbCalibration (Tests/ReverbCalibration.cpp) -------------------------
    // RT60: impulso, banda de 0,7 a 2 kHz, Schroeder T20 x 3, Low e High Damp 0, Mod Normal, 48 kHz.
    // Nível: ruído de 100 Hz a 3 kHz (sinal de guitarra), RMS do wet (L e R) igual ao da entrada, Mod Normal, 48 kHz.
    constexpr DecayPoint roomDecay[] { { 0.0800f, 0.352f }, { 0.1200f, 0.406f }, { 0.1800f, 0.534f }, { 0.2700f, 0.702f }, { 0.4000f, 0.927f }, { 0.6000f, 1.213f }, { 0.9000f, 1.397f }, { 1.3500f, 1.505f }, { 2.0000f, 1.888f } };
    constexpr float roomTrim[] { 16.44f, 16.54f, 17.35f, 16.44f, 16.54f, 17.35f, 16.46f, 16.56f, 17.37f,
                                 16.37f, 16.46f, 17.28f, 16.37f, 16.47f, 17.28f, 16.42f, 16.51f, 17.34f,
                                 16.15f, 16.25f, 17.07f, 16.16f, 16.25f, 17.07f, 16.29f, 16.38f, 17.23f,
                                 15.72f, 15.82f, 16.64f, 15.73f, 15.83f, 16.65f, 16.03f, 16.13f, 17.00f,
                                 14.54f, 14.64f, 15.47f, 14.56f, 14.66f, 15.50f, 15.28f, 15.39f, 16.34f };
    constexpr DecayPoint hallDecay[] { { 0.6000f, 0.624f }, { 0.9000f, 0.857f }, { 1.3000f, 1.306f }, { 2.0000f, 1.985f }, { 3.0000f, 2.991f }, { 4.5000f, 4.523f }, { 6.5000f, 6.492f }, { 9.5000f, 9.396f } };
    constexpr float hallTrim[] { 9.16f, 9.50f, 9.81f, 9.24f, 9.58f, 9.90f, 9.51f, 9.87f, 10.20f,
                                 8.20f, 8.53f, 8.83f, 8.27f, 8.60f, 8.91f, 8.51f, 8.85f, 9.17f,
                                 7.00f, 7.33f, 7.64f, 7.08f, 7.41f, 7.72f, 7.30f, 7.63f, 7.95f,
                                 5.64f, 5.97f, 6.28f, 5.71f, 6.04f, 6.36f, 5.92f, 6.25f, 6.58f,
                                 4.14f, 4.47f, 4.78f, 4.20f, 4.53f, 4.86f, 4.39f, 4.73f, 5.06f };
    constexpr DecayPoint plateDecay[] { { 0.0000f, 0.491f }, { 0.1000f, 0.801f }, { 0.2000f, 1.220f }, { 0.3000f, 1.504f }, { 0.4500f, 2.001f }, { 0.5500f, 2.388f }, { 0.6500f, 3.123f }, { 0.7200f, 3.952f }, { 0.7800f, 5.025f }, { 0.8300f, 6.570f }, { 0.8700f, 8.622f } };
    constexpr float plateTrim[] { -5.67f, -5.67f, -5.67f, -5.67f, -5.67f, -5.67f, -5.67f, -5.67f, -5.66f,
                                 -5.80f, -5.78f, -5.73f, -5.79f, -5.77f, -5.72f, -5.74f, -5.73f, -5.69f,
                                 -6.30f, -6.24f, -5.98f, -6.25f, -6.19f, -5.94f, -6.05f, -5.99f, -5.80f,
                                 -7.77f, -7.58f, -6.77f, -7.64f, -7.44f, -6.65f, -7.01f, -6.81f, -6.17f,
                                 -9.43f, -9.09f, -7.68f, -9.19f, -8.84f, -7.45f, -8.11f, -7.74f, -6.58f };
    constexpr DecayPoint springDecay[] { { 0.0000f, 0.297f }, { 0.2000f, 0.586f }, { 0.4000f, 0.889f }, { 0.6000f, 1.313f }, { 0.8000f, 1.982f }, { 1.0000f, 2.961f }, { 1.2000f, 4.694f }, { 1.4000f, 7.087f }, { 1.6000f, 10.977f } };
    constexpr float springTrim[] { -0.01f, -0.00f, 0.01f, 0.03f, 0.04f, 0.05f, 0.47f, 0.48f, 0.49f,
                                 -0.19f, -0.17f, -0.14f, -0.15f, -0.13f, -0.10f, 0.31f, 0.33f, 0.35f,
                                 -0.71f, -0.68f, -0.62f, -0.66f, -0.62f, -0.57f, -0.17f, -0.13f, -0.09f,
                                 -1.63f, -1.58f, -1.51f, -1.56f, -1.51f, -1.44f, -1.00f, -0.93f, -0.89f,
                                 -2.81f, -2.74f, -2.67f, -2.72f, -2.65f, -2.57f, -2.08f, -1.96f, -1.93f };
    constexpr DecayPoint cloudDecay[] { { 0.3500f, 1.394f }, { 0.4200f, 2.061f }, { 0.5000f, 3.624f }, { 0.5700f, 5.051f }, { 0.6400f, 7.842f }, { 0.7000f, 11.727f }, { 0.7600f, 16.563f }, { 0.8200f, 23.885f }, { 0.8800f, 33.883f } };
    constexpr float cloudTrim[] { 5.70f, 5.95f, 6.42f, 6.12f, 6.37f, 6.97f, 7.07f, 7.28f, 8.02f,
                                 4.46f, 4.74f, 5.36f, 4.97f, 5.28f, 6.04f, 6.10f, 6.35f, 7.29f,
                                 2.38f, 2.77f, 3.58f, 3.12f, 3.58f, 4.54f, 4.33f, 4.89f, 6.11f,
                                 0.49f, 0.91f, 2.04f, 1.35f, 2.01f, 3.26f, 2.74f, 3.53f, 5.26f,
                                 -1.69f, -1.01f, 0.42f, -0.58f, 0.33f, 2.10f, 0.73f, 2.15f, 4.32f };
    // Cloud: os difusores ficam dentro do laço e alongam a volta; RT60 com a difusão 0; 0,25; 0,5; 0,8; 1, relativo ao da
    // difusão padrão (0,8), no Decay 0,5. O Decay é dividido por isto para continuar sendo o RT60.
    constexpr float cloudDiffusionRt[] { 0.922f, 0.940f, 0.954f, 0.972f, 1.028f };
    // -------------------------------------------------------------------------------------------------------------------

    template <size_t N> constexpr int count (const DecayPoint (&)[N]) { return (int) N; }

    // Faixas de RT60: Room, Hall, Plate e Spring são as do TBX-413 (os presets não mudam de tamanho), menos o mínimo da Room
    // (0,3 -> 0,4 s: as reflexões e a difusão do Dragonfly não deixam a cauda dos médios abaixo de ~0,36 s); Cloud é longa.
    const TypeInfo& info (Reverb::Type t) noexcept
    {
        static const TypeInfo table[] {
            { 0.40f,  1.6f, roomDecay,   count (roomDecay),   roomTrim },
            { 1.20f,  6.0f, hallDecay,   count (hallDecay),   hallTrim },
            { 0.60f,  4.0f, plateDecay,  count (plateDecay),  plateTrim },
            { 0.60f,  4.0f, springDecay, count (springDecay), springTrim },
            { 2.00f, 20.0f, cloudDecay,  count (cloudDecay),  cloudTrim },
        };
        return table[(int) t];
    }

    ReverbEngines::Kind kindOf (Reverb::Type t) noexcept { return (ReverbEngines::Kind) (int) t; }

    // Posição de v na grade: índice da célula e fração dentro dela (limitada às pontas).
    void locate (const float* grid, int n, float v, int& i, float& f) noexcept
    {
        i = 0;
        while (i < n - 2 && v > grid[i + 1])
            ++i;
        f = juce::jlimit (0.0f, 1.0f, (v - grid[i]) / (grid[i + 1] - grid[i]));
    }

    // Interpolação trilinear da tabela de nível.
    float trimDb (const float* t, float size, float damp, float axis) noexcept
    {
        int si, di, ai;
        float sf, df, af;
        locate (sizeGrid, numSize, size, si, sf);
        locate (dampGrid, numDamp, damp, di, df);
        locate (axisGrid, numAxis, axis, ai, af);
        auto at = [t] (int s, int d, int a) { return t[(s * numDamp + d) * numAxis + a]; };
        float acc = 0.0f;
        for (int s = 0; s < 2; ++s)
            for (int d = 0; d < 2; ++d)
                for (int a = 0; a < 2; ++a)
                    acc += (s ? sf : 1.0f - sf) * (d ? df : 1.0f - df) * (a ? af : 1.0f - af) * at (si + s, di + d, ai + a);
        return acc;
    }

    constexpr int clearInterval = 128;   // amostras entre duas partes limpas (a 192 kHz, até ~2,5 MB por parte, no Cloud)

    int nextPow2 (int v) { int p = 1; while (p < v) p <<= 1; return p; }
}

static_assert (Reverb::chunkSize == ReverbEngines::Engine::maxBlock, "o Reverb entrega ao motor no máximo maxBlock amostras");

Reverb::Reverb (Type t) : type (t), engine (ReverbEngines::make (kindOf (t))) {}
Reverb::~Reverb() = default;

float Reverb::rt60Seconds (Type t, float size) noexcept
{
    const auto& p = info (t);
    return p.rtMin * std::pow (p.rtMax / p.rtMin, juce::jlimit (0.0f, 1.0f, size));
}

void Reverb::prepare (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate > 0.0 ? spec.sampleRate : 48000.0;
    engine->prepare (sampleRate);

    preMask = nextPow2 ((int) std::ceil (maxPreDelayMs * 0.001 * sampleRate) + 4) - 1;
    preBuf.assign ((size_t) (2 * (preMask + 1)), 0.0f);
    preWrite = 0;

    sizeSm.reset (sampleRate, 0.4);
    dampSm.reset (sampleRate, 0.1);
    lowDampSm.reset (sampleRate, 0.1);
    modSm.reset (sampleRate, 0.3);
    spinSm.reset (sampleRate, 0.1);
    diffSm.reset (sampleRate, 0.1);
    preSm.reset (sampleRate, 0.25);
    mixSm.reset (sampleRate, 0.03);
    trimSm.reset (sampleRate, 0.05);
    inGainSm.reset (sampleRate, 0.015);
    for (auto* s : { &sizeSm, &dampSm, &lowDampSm, &modSm, &spinSm, &diffSm, &preSm, &mixSm })
        s->setCurrentAndTargetValue (s->getTargetValue());
    inGainSm.setCurrentAndTargetValue (1.0f);

    engineDirty = true;
    updateEngine (0);
    trimSm.setCurrentAndTargetValue (trimSm.getTargetValue());
    clearPart = -1;
    idle = true;
}

void Reverb::reset() noexcept
{
    for (auto* s : { &sizeSm, &dampSm, &lowDampSm, &modSm, &spinSm, &diffSm, &preSm, &mixSm })
        s->setCurrentAndTargetValue (s->getTargetValue());
    engineDirty = true;
    startClear();
}

void Reverb::startClear() noexcept
{
    clearPart = 0;
    clearCredit = clearInterval;   // a primeira parte sai já
    inputDropped = false;
}

void Reverb::clearSome (int numSamples) noexcept
{
    if (clearPart < 0)
        return;
    clearCredit += numSamples;
    const int parts = engine->clearParts() + 1;   // as do motor e, por último, a linha de pré-delay (512 KB a 192 kHz)
    while (clearCredit >= clearInterval && clearPart < parts)
    {
        if (clearPart < parts - 1)
            engine->clearPart (clearPart);
        else
            std::fill (preBuf.begin(), preBuf.end(), 0.0f);
        ++clearPart;
        clearCredit -= clearInterval;
    }
    if (clearPart >= parts)
    {   // limpo. Se a entrada foi descartada enquanto isso (o motor não processa durante a limpeza), ela volta em 15 ms,
        // senão uma nota tocando entraria de degrau (o difusor do Cloud devolve parte da entrada na hora).
        clearPart = -1;
        if (inputDropped)
        {
            inGainSm.setCurrentAndTargetValue (0.0f);
            inGainSm.setTargetValue (1.0f);
            inputDropped = false;
        }
    }
}

void Reverb::updateEngine (int n) noexcept
{
    bool moving = engineDirty;
    for (auto* s : { &sizeSm, &dampSm, &lowDampSm, &modSm, &spinSm, &diffSm })
        moving = s->isSmoothing() || moving;
    if (! moving)
        return;

    ReverbEngines::Settings s;
    const float size = sizeSm.skip (n);
    s.damping = dampSm.skip (n);
    s.lowDamp = lowDampSm.skip (n);
    s.mod = modSm.skip (n);
    s.spin = spinSm.skip (n);
    s.diffusion = diffSm.skip (n);

    const auto& p = info (type);
    float rt = rt60Seconds (type, size);
    if (type == Type::cloud)
    {
        int i;
        float f;
        locate (diffusionGrid, 5, s.diffusion, i, f);
        rt /= cloudDiffusionRt[i] + f * (cloudDiffusionRt[i + 1] - cloudDiffusionRt[i]);
    }
    s.decay = ReverbEngines::nativeDecay (p.decay, p.numDecay, rt);
    engine->set (s);

    const float axis = type == Type::spring ? s.spin : s.lowDamp;
    trimSm.setTargetValue (juce::Decibels::decibelsToGain (trimDb (p.trimDb, size, s.damping, axis)));
    engineDirty = false;
}

void Reverb::process (juce::dsp::ProcessContextReplacing<float>& context) noexcept
{
    juce::ScopedNoDenormals noDenormals;
    auto out = context.getOutputBlock();
    const int numCh = (int) out.getNumChannels(), total = (int) out.getNumSamples();
    if (numCh == 0 || preBuf.empty())
        return;

    float* left = out.getChannelPointer (0);
    float* right = numCh > 1 ? out.getChannelPointer (1) : nullptr;
    const size_t preSize = (size_t) preMask + 1;
    const float msToSamples = type == Type::spring ? 0.0f : (float) sampleRate * 0.001f;   // a mola não tem pré-delay

    for (int pos = 0; pos < total;)
    {
        const int n = std::min (chunk, total - pos);

        if (mixSm.getTargetValue() <= 0.0f && ! mixSm.isSmoothing())
        {   // mix 0: a saída é a entrada, intacta; o motor pára e é limpo em partes, para a cauda velha não voltar
            if (! idle)
            {
                idle = true;
                startClear();
            }
            clearSome (n);
            for (auto* s : { &sizeSm, &dampSm, &lowDampSm, &modSm, &spinSm, &diffSm, &preSm })
                s->skip (n);
            engineDirty = true;
            pos += n;
            continue;
        }
        idle = false;

        clearSome (n);
        const bool clearing = clearPart >= 0;
        updateEngine (n);

        // pré-delay (linha estéreo com interpolação linear) e rampa de entrada depois de uma limpeza em partes
        for (int k = 0; k < n; ++k)
        {
            const float x = left[pos + k], y = right != nullptr ? right[pos + k] : x;
            preBuf[2 * (size_t) preWrite] = x;
            preBuf[2 * (size_t) preWrite + 1] = y;
            const float d = preSm.getNextValue() * msToSamples;
            const int di = (int) d;
            const float frac = d - (float) di;
            const size_t a = (size_t) (preWrite - di) & (preSize - 1), b = (size_t) (preWrite - di - 1) & (preSize - 1);
            const float g = inGainSm.getNextValue();
            inL[k] = g * (preBuf[2 * a] + frac * (preBuf[2 * b] - preBuf[2 * a]));
            inR[k] = g * (preBuf[2 * a + 1] + frac * (preBuf[2 * b + 1] - preBuf[2 * a + 1]));
            preWrite = (preWrite + 1) & preMask;
        }

        if (clearing)
        {
            inputDropped = true;
            std::fill (wetL, wetL + n, 0.0f);
            std::fill (wetR, wetR + n, 0.0f);
        }
        else
            engine->process (inL, inR, wetL, wetR, n);

        for (int k = 0; k < n; ++k)
        {
            const float mix = mixSm.getNextValue();
            const float w = MixLaw::wet (mix) * trimSm.getNextValue(), d = MixLaw::dry (mix);
            left[pos + k] = d * left[pos + k] + w * wetL[k];
            if (right != nullptr)
                right[pos + k] = d * right[pos + k] + w * wetR[k];
        }
        pos += n;
    }
}

void Reverb::setSize (float v) noexcept       { sizeSm.setTargetValue (juce::jlimit (0.0f, 1.0f, v)); }
void Reverb::setDamping (float v) noexcept    { dampSm.setTargetValue (juce::jlimit (0.0f, 1.0f, v)); }
void Reverb::setLowDamp (float v) noexcept    { lowDampSm.setTargetValue (juce::jlimit (0.0f, 1.0f, v)); }
void Reverb::setMod (bool deep) noexcept      { modSm.setTargetValue (deep ? 1.0f : 0.0f); }
void Reverb::setPreDelay (float ms) noexcept  { preSm.setTargetValue (juce::jlimit (0.0f, maxPreDelayMs, ms)); }
void Reverb::setMix (float v) noexcept        { mixSm.setTargetValue (juce::jlimit (0.0f, 1.0f, v)); }
void Reverb::setSpin (float v) noexcept       { spinSm.setTargetValue (juce::jlimit (0.0f, 1.0f, v)); }
void Reverb::setDiffusion (float v) noexcept  { diffSm.setTargetValue (juce::jlimit (0.0f, 1.0f, v)); }
