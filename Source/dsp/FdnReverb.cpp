#include "FdnReverb.h"

#include "MixLaw.h"

#include <cmath>

namespace
{
    constexpr float twoPi = juce::MathConstants<float>::twoPi;

    // Razões entre as linhas: sem múltiplos simples, para os modos não se alinharem.
    constexpr std::array<float, FdnReverb::lines> lineRatio { 1.00f, 1.13f, 1.29f, 1.47f, 1.68f, 1.91f, 2.18f, 2.47f };
    constexpr std::array<float, 4> diffuserMs { 4.7f, 7.3f, 11.1f, 16.7f };
    constexpr float lfoBaseHz = 0.11f, lfoStepHz = 0.043f;   // um LFO lento por linha, todos diferentes
    constexpr float sizeScaleMin = 0.5f, ln10x3 = 6.9077553f;
    constexpr float wetMakeup = 1.2f;   // +1,6 dB: o que o modelo de energia deixa de fora, medido (ruído branco, todos os tipos, tamanhos e abafamentos: -1,3 a -2,3 dB sem isto)

    // Injeção sem ser uma linha de Hadamard (senão a matriz a concentraria numa linha só): L nas linhas pares, R nas
    // ímpares (suportes disjuntos = ortogonais). Cada uma tem norma 1/sqrt(2), então com L = R a injeção total tem norma 1.
    std::array<float, FdnReverb::lines> makeInjection (size_t parity)
    {
        constexpr std::array<float, FdnReverb::lines> w { 1.0f, 0.7f, -0.9f, 0.5f, -0.6f, 1.0f, 0.8f, -0.4f };
        std::array<float, FdnReverb::lines> v {};
        float n = 0.0f;
        for (size_t i = parity; i < w.size(); i += 2) { v[i] = w[i]; n += w[i] * w[i]; }
        for (auto& x : v) x /= std::sqrt (2.0f * n);
        return v;
    }
    const std::array<float, FdnReverb::lines> injectionL = makeInjection (0), injectionR = makeInjection (1);

    // Saída: L soma as linhas pares e R as ímpares (4 linhas cada, por isso sqrt(2) para manter a energia de 8).
    constexpr float s2 = 1.41421356f;
    constexpr std::array<float, FdnReverb::lines> tapL { s2, 0, s2, 0, -s2, 0, -s2, 0 };
    constexpr std::array<float, FdnReverb::lines> tapR { 0, s2, 0, -s2, 0, s2, 0, -s2 };

    int nextPow2 (int v) { int p = 1; while (p < v) p <<= 1; return p; }
}

struct FdnReverb::Preset
{
    float baseMs;         // linha mais curta no tamanho nominal
    float modMs;          // excursão da modulação
    float rtMin, rtMax;   // RT60 (s) nos graves, tamanho 0 e 1
    float diffGain, diffScale;
    float fcOpen, fcClosed;   // corte do passa-baixas do laço com abafamento 0 e 1
};

const FdnReverb::Preset& FdnReverb::preset (Type t) noexcept
{
    static constexpr Preset table[] {
        { 22.0f, 0.25f, 0.30f, 1.6f, 0.60f, 0.8f, 14000.0f, 1500.0f },   // Sala: curta, fecha logo
        { 48.0f, 0.50f, 1.20f, 6.0f, 0.65f, 1.0f, 12000.0f, 1200.0f },   // Salão: longa, mais escura
        { 31.0f, 0.35f, 0.60f, 4.0f, 0.72f, 0.7f, 18000.0f, 3000.0f }    // Placa: densa e brilhante
    };
    return table[(int) t];
}

float FdnReverb::rt60Seconds (Type type, float size) noexcept
{
    const auto& p = preset (type);
    return p.rtMin * std::pow (p.rtMax / p.rtMin, juce::jlimit (0.0f, 1.0f, size));
}

void FdnReverb::prepare (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate > 0.0 ? spec.sampleRate : 48000.0;
    const float msToSamples = (float) sampleRate * 0.001f;

    float longest = 0.0f;
    for (auto t : { Type::room, Type::hall, Type::plate })
        longest = std::max (longest, (preset (t).baseMs * lineRatio.back() * (sizeScaleMin + 1.0f) + preset (t).modMs) * msToSamples);
    lineMask = nextPow2 ((int) std::ceil (longest) + 4) - 1;
    lineBuf.assign ((size_t) (lines * (lineMask + 1)), 0.0f);

    preMask = nextPow2 ((int) std::ceil (maxPreDelayMs * msToSamples) + 4) - 1;
    preBuf.assign ((size_t) (2 * (preMask + 1)), 0.0f);

    diffCap = (int) std::ceil (diffuserMs.back() * msToSamples) + 2;
    diffBuf.assign ((size_t) (2 * numDiffusers * diffCap), 0.0f);

    for (int i = 0; i < lines; ++i)
        lfoPhase[(size_t) i] = 0.8f * (float) i;

    sizeSm.reset (sampleRate, 0.4);
    dampSm.reset (sampleRate, 0.1);
    preSm.reset (sampleRate, 0.25);
    mixSm.reset (sampleRate, 0.03);
    typeGainSm.reset (sampleRate, 0.015);
    reset();
}

void FdnReverb::clearState() noexcept
{
    std::fill (lineBuf.begin(), lineBuf.end(), 0.0f);
    std::fill (preBuf.begin(), preBuf.end(), 0.0f);
    std::fill (diffBuf.begin(), diffBuf.end(), 0.0f);
    lpState.fill (0.0f);
    diffPos.fill (0);
    writePos = preWrite = 0;
}

void FdnReverb::applyType (Type t) noexcept
{
    currentType = t;
    const auto& p = preset (t);
    const float scale = sizeScaleMin + sizeSm.getCurrentValue();
    for (size_t i = 0; i < (size_t) lines; ++i)
    {
        nominal[i] = p.baseMs * lineRatio[i] * (float) sampleRate * 0.001f;
        delayNow[i] = nominal[i] * scale;
    }
    for (size_t j = 0; j < (size_t) numDiffusers; ++j)
        diffLen[j] = juce::jlimit (2, diffCap, (int) std::lround (diffuserMs[j] * p.diffScale * (float) sampleRate * 0.001f));
    diffGain = p.diffGain;
    preNow = preSm.getCurrentValue() * (float) sampleRate * 0.001f;
}

void FdnReverb::reset() noexcept
{
    if (lineBuf.empty())
        return;
    clearState();
    sizeSm.setCurrentAndTargetValue (sizeSm.getTargetValue());
    dampSm.setCurrentAndTargetValue (dampSm.getTargetValue());
    preSm.setCurrentAndTargetValue (preSm.getTargetValue());
    mixSm.setCurrentAndTargetValue (mixSm.getTargetValue());
    typeGainSm.setCurrentAndTargetValue (1.0f);
    applyType (targetType);
    idle = true;
}

void FdnReverb::setType (Type t) noexcept       { targetType = (Type) juce::jlimit (0, 2, (int) t); }
void FdnReverb::setSize (float v) noexcept      { sizeSm.setTargetValue (std::isfinite (v) ? juce::jlimit (0.0f, 1.0f, v) : 0.5f); }
void FdnReverb::setDamping (float v) noexcept   { dampSm.setTargetValue (std::isfinite (v) ? juce::jlimit (0.0f, 1.0f, v) : 0.4f); }
void FdnReverb::setPreDelay (float v) noexcept  { preSm.setTargetValue (std::isfinite (v) ? juce::jlimit (0.0f, maxPreDelayMs, v) : 0.0f); }
void FdnReverb::setMix (float v) noexcept       { mixSm.setTargetValue (std::isfinite (v) ? juce::jlimit (0.0f, 1.0f, v) : 0.0f); }

// Avança os parâmetros suavizados n amostras e recalcula o que vale para a fatia: comprimentos (rampa),
// ganhos de absorção, corte do abafamento, normalização da cauda e pré-delay.
void FdnReverb::updateChunk (int n) noexcept
{
    const auto& p = preset (currentType);
    const float size = sizeSm.skip (n), damp = dampSm.skip (n), pre = preSm.skip (n);
    const float sr = (float) sampleRate;
    const float scale = sizeScaleMin + size;
    const float rt = p.rtMin * std::pow (p.rtMax / p.rtMin, size);
    const float fc = p.fcOpen * std::pow (p.fcClosed / p.fcOpen, damp);
    lpCoef = std::exp (-twoPi * fc / sr);

    const float mod = p.modMs * 0.001f * sr;
    float meanLen = 0.0f;
    for (size_t i = 0; i < (size_t) lines; ++i)
    {
        const float len = nominal[i] * scale;
        meanLen += len;
        gain[i] = std::exp (-ln10x3 * len / (rt * sr));   // -60 dB em rt segundos
        lfoPhase[i] += twoPi * (lfoBaseHz + lfoStepHz * (float) i) * (float) n / sr;
        if (lfoPhase[i] > twoPi) lfoPhase[i] -= twoPi;
        delayEnd[i] = len + mod * std::sin (lfoPhase[i]);
        delayStep[i] = (delayEnd[i] - delayNow[i]) / (float) n;
    }
    meanLen /= (float) lines;
    // Normaliza a cauda para ter, em ruído branco contínuo, a energia da entrada (no mix 50% o wet fica no nível do
    // seco). Energia da resposta = média em frequência de 1 / (1 - g² |H|²), com g o ganho de absorção médio e H o
    // passa-baixas de um polo do laço (coeficiente a); a média tem forma fechada. Sem o passa-baixas dá 1 / (1 - g²).
    const float g2 = std::exp (-2.0f * ln10x3 * meanLen / (rt * sr));
    const float a = lpCoef, omg = std::max (1.0f - g2, 1.0e-3f);
    const float energy = 1.0f + g2 * (1.0f - a) / std::sqrt (omg * (1.0f + a * a - g2 * (1.0f - a) * (1.0f - a) + 2.0f * a));
    trim = wetMakeup / std::sqrt (energy);

    preEnd = pre * sr * 0.001f;
    preStep = (preEnd - preNow) / (float) n;
}

void FdnReverb::process (juce::dsp::ProcessContextReplacing<float>& context) noexcept
{
    juce::ScopedNoDenormals noDenormals;
    auto out = context.getOutputBlock();
    const int numCh = (int) out.getNumChannels(), total = (int) out.getNumSamples();
    if (numCh == 0 || lineBuf.empty())
        return;

    float* left = out.getChannelPointer (0);
    float* right = numCh > 1 ? out.getChannelPointer (1) : nullptr;
    const size_t lineSize = (size_t) lineMask + 1, preSize = (size_t) preMask + 1;

    for (int pos = 0; pos < total;)
    {
        const int n = std::min (chunk, total - pos);

        if (mixSm.getTargetValue() <= 0.0f && ! mixSm.isSmoothing())
        {   // mix 0: nada a fazer; limpa uma vez para a cauda antiga não voltar quando o mix subir
            if (! idle)
            {
                clearState();
                idle = true;
            }
            sizeSm.skip (n); dampSm.skip (n); preSm.skip (n);
            if (currentType != targetType)
            {
                applyType (targetType);
                typeGainSm.setCurrentAndTargetValue (1.0f);
            }
            pos += n;
            continue;
        }
        idle = false;

        if (currentType != targetType)
        {   // troca de tipo: wet a zero em 15 ms, limpa no silêncio, volta em 15 ms
            if (typeGainSm.getTargetValue() != 0.0f)
                typeGainSm.setTargetValue (0.0f);
            else if (! typeGainSm.isSmoothing())
            {
                clearState();
                applyType (targetType);
                typeGainSm.setTargetValue (1.0f);
            }
        }
        else if (typeGainSm.getTargetValue() != 1.0f)
            typeGainSm.setTargetValue (1.0f);

        updateChunk (n);

        std::array<float, lines> d = delayNow;
        float pn = preNow;

        for (int k = 0; k < n; ++k)
        {
            const float inL = left[pos + k], inR = right != nullptr ? right[pos + k] : inL;

            // pré-delay (interpolação linear), um por canal
            preBuf[(size_t) preWrite] = inL;
            preBuf[preSize + (size_t) preWrite] = inR;
            const int pi = (int) pn;
            const float pf = pn - (float) pi;
            float xs[2];
            for (size_t c = 0; c < 2; ++c)
            {
                const float* pb0 = preBuf.data() + c * preSize;
                const float pa = pb0[(size_t) ((preWrite - pi) & preMask)], pb = pb0[(size_t) ((preWrite - pi - 1) & preMask)];
                xs[c] = pa + pf * (pb - pa);
            }
            preWrite = (preWrite + 1) & preMask;
            pn += preStep;

            // difusão: Schroeder all-pass em série, por canal
            for (size_t j = 0; j < (size_t) numDiffusers; ++j)
            {
                const int dp = diffPos[j];
                for (size_t c = 0; c < 2; ++c)
                {
                    float* b = diffBuf.data() + (c * (size_t) numDiffusers + j) * (size_t) diffCap;
                    const float delayed = b[dp];
                    const float w = xs[c] + diffGain * delayed;
                    b[dp] = w;
                    xs[c] = delayed - diffGain * w;
                }
                diffPos[j] = dp + 1 >= diffLen[j] ? 0 : dp + 1;
            }

            // saída das linhas (interpolação linear, comprimento modulado)
            std::array<float, lines> v;
            float outL = 0.0f, outR = 0.0f;
            for (size_t i = 0; i < (size_t) lines; ++i)
            {
                const float* b = lineBuf.data() + i * lineSize;
                const int di = (int) d[i];
                const float fr = d[i] - (float) di;
                const float a0 = b[(size_t) ((writePos - di) & lineMask)], a1 = b[(size_t) ((writePos - di - 1) & lineMask)];
                const float y = a0 + fr * (a1 - a0);
                d[i] += delayStep[i];
                outL += tapL[i] * y;
                outR += tapR[i] * y;
                lpState[i] = y + lpCoef * (lpState[i] - y);   // passa-baixas de um polo, ganho 1 em DC
                v[i] = gain[i] * lpState[i];
            }

            // Hadamard 8x8 (ortonormal)
            for (size_t h = 1; h < (size_t) lines; h <<= 1)
                for (size_t i = 0; i < (size_t) lines; i += h << 1)
                    for (size_t j = i; j < i + h; ++j)
                    {
                        const float a = v[j], c = v[j + h];
                        v[j] = a + c;
                        v[j + h] = a - c;
                    }
            constexpr float norm = 0.35355339f;   // 1 / sqrt (8)
            for (size_t i = 0; i < (size_t) lines; ++i)
                lineBuf[i * lineSize + (size_t) writePos] = v[i] * norm + injectionL[i] * xs[0] + injectionR[i] * xs[1];
            writePos = (writePos + 1) & lineMask;

            const float mix = mixSm.getNextValue();
            const float dryGain = MixLaw::dry (mix), wetGain = MixLaw::wet (mix) * typeGainSm.getNextValue() * trim;
            left[pos + k] = left[pos + k] * dryGain + (right != nullptr ? outL : 0.5f * (outL + outR)) * wetGain;
            if (right != nullptr)
                right[pos + k] = right[pos + k] * dryGain + outR * wetGain;
        }

        delayNow = delayEnd;
        preNow = preEnd;
        pos += n;
    }
}
