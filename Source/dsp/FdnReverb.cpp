#include "FdnReverb.h"

#include "MixLaw.h"

#include <cmath>

namespace
{
    constexpr float twoPi = juce::MathConstants<float>::twoPi;

    // Razões entre as linhas: sem múltiplos simples, para os modos não se alinharem. A mola usa as quatro primeiras
    // linhas (duas molas por lado, L nas pares e R nas ímpares), com as suas razões.
    constexpr std::array<float, FdnReverb::lines> lineRatio { 1.00f, 1.13f, 1.29f, 1.47f, 1.68f, 1.91f, 2.18f, 2.47f };
    constexpr std::array<float, 4> springRatio { 1.00f, 1.27f, 1.13f, 1.42f };
    constexpr int springLines = 4;
    constexpr float lfoBaseHz = 0.11f, lfoStepHz = 0.043f;   // um LFO lento por linha, todos diferentes
    constexpr float modDepthMul = 2.4f, modRateMul = 1.25f;  // Mod: excursão 2,4x e velocidade 1,25x (desvio < 10 cents)
    constexpr float sizeScaleMin = 0.5f, ln10x3 = 6.9077553f;
    constexpr float lowDampMinRatio = 0.2f;                   // Low Damp 1: RT60 dos graves = 1/5 do dos médios
    constexpr float lowCrossoverHz = 250.0f;                  // prateleira de graves do Low Damp
    // Coeficiente dos all-pass esticados da mola. Negativo: atraso de grupo grande nos graves e pequeno perto da transição,
    // como numa mola (onda de flexão: os agudos andam mais rápido e chegam antes, o "boing" que desce).
    constexpr float springAllpass = -0.5f;
    constexpr float springTransitionHz = 3000.0f;             // a dispersão vale até aqui (esticamento K = sr / (2 x isto))
    constexpr float guitarLowHz = 100.0f, guitarHighHz = 3000.0f;   // banda em que o nível do wet é calibrado

    // Injeção sem ser uma linha de Hadamard (senão a matriz a concentraria numa linha só): L nas linhas pares, R nas
    // ímpares (suportes disjuntos = ortogonais). Cada uma tem norma 1/sqrt(2), então com L = R a injeção total tem norma 1.
    // A mola usa as mesmas regras nas suas 4 linhas.
    std::array<float, FdnReverb::lines> makeInjection (size_t parity, size_t numLines)
    {
        constexpr std::array<float, FdnReverb::lines> w { 1.0f, 0.7f, -0.9f, 0.5f, -0.6f, 1.0f, 0.8f, -0.4f };
        std::array<float, FdnReverb::lines> v {};
        float n = 0.0f;
        for (size_t i = parity; i < numLines; i += 2) { v[i] = w[i]; n += w[i] * w[i]; }
        for (auto& x : v) x /= std::sqrt (2.0f * n);
        return v;
    }
    const std::array<float, FdnReverb::lines> injectionL = makeInjection (0, FdnReverb::lines), injectionR = makeInjection (1, FdnReverb::lines),
                                              springInjL = makeInjection (0, springLines), springInjR = makeInjection (1, springLines);

    // Saída: L soma as linhas pares e R as ímpares (4 linhas cada, por isso sqrt(2) para manter a energia de 8).
    constexpr float s2 = 1.41421356f;
    constexpr std::array<float, FdnReverb::lines> tapL { s2, 0, s2, 0, -s2, 0, -s2, 0 };
    constexpr std::array<float, FdnReverb::lines> tapR { 0, s2, 0, -s2, 0, s2, 0, -s2 };

    // Difusão de entrada (ms). Room e Hall: 4 all-pass longos (escalados pelo tipo). Plate: 8 curtos, densa desde o início.
    constexpr float standardDiffMs[] { 4.7f, 7.3f, 11.1f, 16.7f };
    constexpr float plateDiffMs[] { 0.37f, 0.61f, 0.97f, 1.53f, 2.39f, 3.71f, 5.53f, 8.11f };

    // Reflexões iniciais (ms no Decay 0,5, ganho relativo). R usa os tempos x 1,07 + 0,37 ms (não coincidem com os de L).
    struct Tap { float ms, gain; };
    constexpr Tap roomTaps[] { { 1.9f, 1.0f }, { 3.4f, -0.85f }, { 4.7f, 0.8f }, { 6.6f, -0.7f }, { 8.1f, 0.62f }, { 9.9f, -0.55f },
                               { 11.6f, 0.5f }, { 13.8f, -0.42f }, { 15.7f, 0.36f }, { 18.2f, -0.3f }, { 21.4f, 0.25f }, { 24.9f, -0.2f } };
    constexpr Tap hallTaps[] { { 8.3f, 0.35f }, { 13.9f, -0.45f }, { 19.4f, 0.55f }, { 26.7f, -0.65f }, { 33.2f, 0.7f }, { 40.6f, -0.75f },
                               { 47.9f, 0.72f }, { 55.3f, -0.65f }, { 63.8f, 0.55f }, { 72.1f, -0.45f }, { 81.7f, 0.35f }, { 90.2f, -0.25f } };
    constexpr float tapStretchR = 1.07f, tapOffsetRMs = 0.37f;

    int nextPow2 (int v) { int p = 1; while (p < v) p <<= 1; return p; }
}

struct FdnReverb::Preset
{
    float baseMs;         // linha mais curta no tamanho nominal
    float modMs;          // excursão da modulação (Normal)
    float rtMin, rtMax;   // RT60 (s) dos médios, Decay 0 e 1
    float diffGain, diffScale;
    const float* diffMs; int numDiff;
    float fcOpen, fcClosed;   // corte do passa-baixas do laço com High Damp 0 e 1
    const Tap* taps; int numTaps;
    float earlyEnergy;    // energia do começo (taps ou, na placa, a difusão direta) relativa à da cauda
    float lfoMul;         // velocidade dos LFOs (a mola, com poucas linhas, precisa de mais para a modulação aparecer)
    bool spring;
};

const FdnReverb::Preset& FdnReverb::preset (Type t) noexcept
{
    static constexpr Preset table[] {
        { 22.0f, 0.25f, 0.30f, 1.6f, 0.60f, 0.8f, standardDiffMs, 4,  9000.0f, 1500.0f, roomTaps, 12, 0.5f,  1.0f, false },   // Room
        { 48.0f, 0.50f, 1.20f, 6.0f, 0.65f, 1.0f, standardDiffMs, 4, 10000.0f,  900.0f, hallTaps, 12, 0.35f, 1.0f, false },   // Hall
        { 17.0f, 0.35f, 0.60f, 4.0f, 0.75f, 1.0f, plateDiffMs,    8, 40000.0f, 6000.0f, nullptr,   0, 0.6f,  1.0f, false },   // Plate
        { 29.0f, 0.12f, 0.60f, 4.0f, 0.00f, 1.0f, nullptr,        0,  5000.0f, 1200.0f, nullptr,   0, 0.0f,  4.0f, true  }    // Spring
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

    float longest = 0.0f, longestTapMs = 0.0f, longestDiffMs = 0.0f;
    for (auto t : { Type::room, Type::hall, Type::plate, Type::spring })
    {
        const auto& p = preset (t);
        longest = std::max (longest, (p.baseMs * lineRatio.back() * (sizeScaleMin + 1.0f) + p.modMs * modDepthMul) * msToSamples);
        for (int j = 0; j < p.numTaps; ++j)
            longestTapMs = std::max (longestTapMs, p.taps[j].ms * tapStretchR + tapOffsetRMs);
        for (int j = 0; j < p.numDiff; ++j)
            longestDiffMs = std::max (longestDiffMs, p.diffMs[j] * p.diffScale);
    }
    lineMask = nextPow2 ((int) std::ceil (longest) + 4) - 1;
    lineBuf.assign ((size_t) (lines * (lineMask + 1)), 0.0f);

    preMask = nextPow2 ((int) std::ceil ((maxPreDelayMs + longestTapMs * (sizeScaleMin + 1.0f)) * msToSamples) + 4) - 1;
    preBuf.assign ((size_t) (2 * (preMask + 1)), 0.0f);

    diffCap = (int) std::ceil (longestDiffMs * msToSamples) + 2;
    diffBuf.assign ((size_t) (2 * maxDiffusers * diffCap), 0.0f);

    springK = std::max (1, (int) std::lround (sampleRate / (2.0 * springTransitionHz)));
    springBuf.assign ((size_t) (springLines * springStages * springK), 0.0f);
    {   // atraso de grupo da cascata a 1 kHz (o Decay é o RT60 dos médios): K (1 - a²) / (1 + a² + 2a cos (K w)) por estágio
        const float a = springAllpass, cosKw = std::cos (twoPi * 1000.0f * (float) springK / (float) sampleRate);
        springDelay = (float) (springStages * springK) * (1.0f - a * a) / (1.0f + a * a + 2.0f * a * cosKw);
        springDelayLow = (float) (springStages * springK) * (1.0f - a) / (1.0f + a);   // em DC: os graves dão a volta mais devagar
    }

    lowCoef = std::exp (-twoPi * lowCrossoverHz / (float) sampleRate);

    // Grade do modelo de energia: a banda da guitarra (100 Hz a 3 kHz, a saída de um gabinete), em escala log (o laço
    // só tem filtros de 1ª ordem, a função é suave em log); pesos do trapézio em frequência linear, somando 1 (média na
    // banda). Calibrar em ruído branco até Nyquist deixava a guitarra 3 a 8 dB mais alta (teste do usuário, TBX-413).
    const float wLo = twoPi * guitarLowHz / (float) sampleRate, wHi = twoPi * guitarHighHz / (float) sampleRate;
    std::array<float, energyPoints> w {};
    for (int k = 0; k < energyPoints; ++k)
        w[(size_t) k] = wLo * std::pow (wHi / wLo, (float) k / (float) (energyPoints - 1));
    for (int k = 0; k < energyPoints; ++k)
    {
        const float lo = k > 0 ? w[(size_t) k - 1] : wLo, hi = k + 1 < energyPoints ? w[(size_t) k + 1] : wHi;
        energyCos[(size_t) k] = std::cos (w[(size_t) k]);
        energyWeight[(size_t) k] = 0.5f * (hi - lo) / (wHi - wLo);
    }

    for (int i = 0; i < lines; ++i)
        lfoPhase[(size_t) i] = 0.8f * (float) i;

    sizeSm.reset (sampleRate, 0.4);
    dampSm.reset (sampleRate, 0.1);
    lowDampSm.reset (sampleRate, 0.1);
    modSm.reset (sampleRate, 0.3);
    preSm.reset (sampleRate, 0.25);
    mixSm.reset (sampleRate, 0.03);
    typeGainSm.reset (sampleRate, 0.015);
    inGainSm.reset (sampleRate, 0.015);
    reset();
}

void FdnReverb::clearState() noexcept
{
    std::fill (lineBuf.begin(), lineBuf.end(), 0.0f);
    std::fill (preBuf.begin(), preBuf.end(), 0.0f);
    std::fill (diffBuf.begin(), diffBuf.end(), 0.0f);
    std::fill (springBuf.begin(), springBuf.end(), 0.0f);
    lpState.fill (0.0f);
    lowState.fill (0.0f);
    diffPos.fill (0);
    writePos = preWrite = springPos = 0;
}

void FdnReverb::applyType (Type t) noexcept
{
    currentType = t;
    const auto& p = preset (t);
    const float msToSamples = (float) sampleRate * 0.001f;
    scaleNow = sizeScaleMin + sizeSm.getCurrentValue();
    scaleStep = 0.0f;
    for (size_t i = 0; i < (size_t) lines; ++i)
    {
        const float ratio = p.spring ? springRatio[std::min (i, springRatio.size() - 1)] : lineRatio[i];
        nominal[i] = p.baseMs * ratio * msToSamples;
        delayNow[i] = nominal[i] * scaleNow;
    }
    numDiff = p.numDiff;
    for (size_t j = 0; j < (size_t) numDiff; ++j)
        diffLen[j] = juce::jlimit (2, diffCap, (int) std::lround (p.diffMs[j] * p.diffScale * msToSamples));
    diffGain = p.diffGain;
    float tapEnergy = 0.0f;   // os taps somam energia 1 por canal antes do earlyGain (a difusão da placa já tem)
    for (int j = 0; j < p.numTaps; ++j)
        tapEnergy += p.taps[j].gain * p.taps[j].gain;
    earlyGain = std::sqrt (p.earlyEnergy / (1.0f + p.earlyEnergy) / (p.numTaps > 0 ? tapEnergy : 1.0f));
    preNow = preSm.getCurrentValue() * msToSamples;
}

// Depois de limpar no meio do som (troca de tipo, mix 0), a entrada volta em rampa de 15 ms: o começo do som nos
// buffers vazios chega à saída atrasado (taps, linhas, mola: até ~100 ms), depois da rampa do wet, e seria um degrau.
void FdnReverb::rampInput() noexcept
{
    inGainSm.setCurrentAndTargetValue (0.0f);
    inGainSm.setTargetValue (1.0f);
}

void FdnReverb::reset() noexcept
{
    if (lineBuf.empty())
        return;
    clearState();
    for (auto* s : { &sizeSm, &dampSm, &lowDampSm, &modSm, &preSm, &mixSm })
        s->setCurrentAndTargetValue (s->getTargetValue());
    typeGainSm.setCurrentAndTargetValue (1.0f);
    inGainSm.setCurrentAndTargetValue (1.0f);
    applyType (targetType);
    idle = true;
}

void FdnReverb::setType (Type t) noexcept       { targetType = (Type) juce::jlimit (0, 3, (int) t); }
void FdnReverb::setSize (float v) noexcept      { sizeSm.setTargetValue (std::isfinite (v) ? juce::jlimit (0.0f, 1.0f, v) : 0.5f); }
void FdnReverb::setDamping (float v) noexcept   { dampSm.setTargetValue (std::isfinite (v) ? juce::jlimit (0.0f, 1.0f, v) : defaultDamping); }
void FdnReverb::setLowDamp (float v) noexcept   { lowDampSm.setTargetValue (std::isfinite (v) ? juce::jlimit (0.0f, 1.0f, v) : defaultLowDamp); }
void FdnReverb::setMod (bool deep) noexcept     { modSm.setTargetValue (deep ? 1.0f : 0.0f); }
void FdnReverb::setPreDelay (float v) noexcept  { preSm.setTargetValue (std::isfinite (v) ? juce::jlimit (0.0f, maxPreDelayMs, v) : 0.0f); }
void FdnReverb::setMix (float v) noexcept       { mixSm.setTargetValue (std::isfinite (v) ? juce::jlimit (0.0f, 1.0f, v) : 0.0f); }

// Avança os parâmetros suavizados n amostras e recalcula o que vale para a fatia: comprimentos (rampa), ganhos de
// absorção, prateleira de graves, corte do High Damp, normalização da cauda e pré-delay.
void FdnReverb::updateChunk (int n) noexcept
{
    const auto& p = preset (currentType);
    const float size = sizeSm.skip (n), damp = dampSm.skip (n), lowDamp = lowDampSm.skip (n), mod = modSm.skip (n), pre = preSm.skip (n);
    const float sr = (float) sampleRate;
    const float scale = sizeScaleMin + size;
    const float rt = p.rtMin * std::pow (p.rtMax / p.rtMin, size);
    const float rtLow = rt * std::pow (lowDampMinRatio, lowDamp);
    const float fc = p.fcOpen * std::pow (p.fcClosed / p.fcOpen, damp);
    lpCoef = std::exp (-twoPi * fc / sr);

    // A mola percorre também a cascata de all-pass: o atraso de grupo dela a 1 kHz entra no comprimento do laço (os
    // médios decaem no RT60 do Decay; os graves, mais lentos na mola, dão a volta depois e duram mais, e o Low Damp os corta).
    const int active = p.spring ? springLines : lines;
    const float extra = p.spring ? springDelay : 0.0f, extraLow = p.spring ? springDelayLow : 0.0f;
    // prateleira: ganho por volta nos graves / nos médios, com o comprimento de cada um (na mola os graves são mais lentos)
    auto shelfRatio = [&] (float len) { return std::exp (-ln10x3 / sr * ((len + extraLow) / rtLow - (len + extra) / rt)); };
    const float modAmt = p.modMs * 0.001f * sr * (1.0f + (modDepthMul - 1.0f) * mod);
    const float rateMul = 1.0f + (modRateMul - 1.0f) * mod;
    float meanLen = 0.0f;
    for (size_t i = 0; i < (size_t) active; ++i)
    {
        const float len = nominal[i] * scale, loop = len + extra;
        meanLen += loop;
        gain[i] = std::exp (-ln10x3 * loop / (rt * sr));   // -60 dB em rt segundos
        shelfK[i] = shelfRatio (len) - 1.0f;
        lfoPhase[i] += twoPi * (lfoBaseHz + lfoStepHz * (float) i) * p.lfoMul * rateMul * (float) n / sr;
        if (lfoPhase[i] > twoPi) lfoPhase[i] -= twoPi;
        delayEnd[i] = len + modAmt * std::sin (lfoPhase[i]);
        delayStep[i] = (delayEnd[i] - delayNow[i]) / (float) n;
    }
    meanLen /= (float) active;

    // Normaliza a cauda para ter, com guitarra contínua (banda de 100 Hz a 3 kHz), a energia da entrada (no mix 50% o wet
    // fica no nível do seco). Energia da resposta (saída depois dos filtros) = média na banda de |H|² / (1 - g² |H|²), com g o ganho de
    // absorção médio e H o passa-baixas do High Damp vezes a prateleira do Low Damp vezes a interpolação linear da
    // leitura modulada (média sobre a fração: 1 - (1 - cos w) / 3; pesa no laço quase sem filtro, placa com High Damp 0).
    const float g2 = std::exp (-2.0f * ln10x3 * meanLen / (rt * sr));
    const float a = lpCoef, c = lowCoef, A = 1.0f + (shelfRatio (meanLen - extra) - 1.0f) * (1.0f - c);
    float energy = 0.0f;
    for (size_t k = 0; k < (size_t) energyPoints; ++k)
    {
        const float cw = energyCos[k];
        const float h2 = (1.0f - a) * (1.0f - a) / (1.0f + a * a - 2.0f * a * cw) * (A * A + c * c - 2.0f * A * c * cw) / (1.0f + c * c - 2.0f * c * cw)
                         * (1.0f - (1.0f - cw) / 3.0f);
        energy += energyWeight[k] * h2 / std::max (1.0f - g2 * h2, 1.0e-4f);
    }
    trim = 1.0f / std::sqrt (energy * (1.0f + p.earlyEnergy));

    scaleStep = (scale - scaleNow) / (float) n;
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
    const float msToSamples = (float) sampleRate * 0.001f;

    for (int pos = 0; pos < total;)
    {
        const int n = std::min (chunk, total - pos);

        if (mixSm.getTargetValue() <= 0.0f && ! mixSm.isSmoothing())
        {   // mix 0: nada a fazer; limpa uma vez para a cauda antiga não voltar quando o mix subir
            if (! idle)
            {
                clearState();
                rampInput();
                idle = true;
            }
            sizeSm.skip (n); dampSm.skip (n); lowDampSm.skip (n); modSm.skip (n); preSm.skip (n);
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
                rampInput();
                applyType (targetType);
                typeGainSm.setTargetValue (1.0f);
            }
        }
        else if (typeGainSm.getTargetValue() != 1.0f)
            typeGainSm.setTargetValue (1.0f);

        updateChunk (n);

        const auto& p = preset (currentType);
        std::array<float, lines> d = delayNow;
        float pn = preNow, sc = scaleNow;

        for (int k = 0; k < n; ++k)
        {
            const float inL = left[pos + k], inR = right != nullptr ? right[pos + k] : inL;

            // pré-delay (interpolação linear), um por canal; as reflexões iniciais são taps depois dele
            const float inGain = inGainSm.getNextValue();
            preBuf[(size_t) preWrite] = inL * inGain;
            preBuf[preSize + (size_t) preWrite] = inR * inGain;
            auto readPre = [&] (size_t c, float delay)
            {
                const float* pb0 = preBuf.data() + c * preSize;
                const int pi = (int) delay;
                const float pf = delay - (float) pi;
                const float pa = pb0[(size_t) ((preWrite - pi) & preMask)], pb = pb0[(size_t) ((preWrite - pi - 1) & preMask)];
                return pa + pf * (pb - pa);
            };
            float xs[2] { readPre (0, pn), readPre (1, pn) };
            float early[2] { 0.0f, 0.0f };
            for (int j = 0; j < p.numTaps; ++j)
            {
                const float ms = p.taps[j].ms * msToSamples * sc;
                early[0] += p.taps[j].gain * readPre (0, pn + ms);
                early[1] += p.taps[j].gain * readPre (1, pn + ms * tapStretchR + tapOffsetRMs * msToSamples * sc);
            }
            preWrite = (preWrite + 1) & preMask;
            pn += preStep;
            sc += scaleStep;

            // difusão: Schroeder all-pass em série, por canal
            for (size_t j = 0; j < (size_t) numDiff; ++j)
            {
                const int dp = diffPos[j];
                for (size_t c = 0; c < 2; ++c)
                {
                    float* b = diffBuf.data() + (c * (size_t) maxDiffusers + j) * (size_t) diffCap;
                    const float delayed = b[dp];
                    const float w = xs[c] + diffGain * delayed;
                    b[dp] = w;
                    xs[c] = delayed - diffGain * w;
                }
                diffPos[j] = dp + 1 >= diffLen[j] ? 0 : dp + 1;
            }
            if (p.numTaps == 0 && p.earlyEnergy > 0.0f)   // placa: a difusão já sai no wet
            {
                early[0] = xs[0];
                early[1] = xs[1];
            }

            // saída de uma linha (interpolação linear, comprimento modulado) e os filtros do laço
            auto readLine = [&] (size_t i)
            {
                const float* b = lineBuf.data() + i * lineSize;
                const int di = (int) d[i];
                const float fr = d[i] - (float) di;
                const float a0 = b[(size_t) ((writePos - di) & lineMask)], a1 = b[(size_t) ((writePos - di - 1) & lineMask)];
                d[i] += delayStep[i];
                return a0 + fr * (a1 - a0);
            };
            auto loopFilter = [&] (size_t i, float y)
            {
                lpState[i] = y + lpCoef * (lpState[i] - y);                     // High Damp: passa-baixas de um polo
                lowState[i] = lpState[i] + lowCoef * (lowState[i] - lpState[i]); // Low Damp: prateleira (DC 1 + shelfK, agudos 1)
                return lpState[i] + shelfK[i] * lowState[i];
            };

            // a saída é tirada depois dos filtros do laço: o High Damp vale já na primeira reflexão, como numa parede
            const size_t active = p.spring ? (size_t) springLines : (size_t) lines;
            float outL = 0.0f, outR = 0.0f;
            std::array<float, lines> v;
            for (size_t i = 0; i < active; ++i)
            {
                const float f = loopFilter (i, readLine (i));
                outL += tapL[i] * f;
                outR += tapR[i] * f;
                v[i] = gain[i] * f;
            }

            // Hadamard N x N (ortonormal: 1 / sqrt (N))
            for (size_t h = 1; h < active; h <<= 1)
                for (size_t i = 0; i < active; i += h << 1)
                    for (size_t j = i; j < i + h; ++j)
                    {
                        const float a = v[j], c = v[j + h];
                        v[j] = a + c;
                        v[j + h] = a - c;
                    }
            const float norm = p.spring ? 0.5f : 0.35355339f;
            const auto& injL = p.spring ? springInjL : injectionL;
            const auto& injR = p.spring ? springInjR : injectionR;
            for (size_t i = 0; i < active; ++i)
            {
                float s = v[i] * norm + injL[i] * xs[0] + injR[i] * xs[1];
                if (p.spring)
                {   // dispersão: all-pass esticados (a + z^-K) / (1 + a z^-K) em série, forma direta II
                    float* b = springBuf.data() + i * (size_t) (springStages * springK) + (size_t) springPos;
                    for (int st = 0; st < springStages; ++st, b += springK)
                    {
                        const float w = s - springAllpass * *b;
                        s = springAllpass * w + *b;
                        *b = w;
                    }
                }
                lineBuf[i * lineSize + (size_t) writePos] = s;
            }
            if (p.spring)
                springPos = springPos + 1 >= springK ? 0 : springPos + 1;
            writePos = (writePos + 1) & lineMask;

            const float mix = mixSm.getNextValue();
            const float dryGain = MixLaw::dry (mix), wetGain = MixLaw::wet (mix) * typeGainSm.getNextValue();
            const float wetL = (earlyGain * early[0] + trim * outL) * wetGain, wetR = (earlyGain * early[1] + trim * outR) * wetGain;
            left[pos + k] = left[pos + k] * dryGain + (right != nullptr ? wetL : 0.5f * (wetL + wetR));
            if (right != nullptr)
                right[pos + k] = right[pos + k] * dryGain + wetR;
        }

        delayNow = delayEnd;
        preNow = preEnd;
        scaleNow = sc;
        pos += n;
    }
}
