#include "GreenDrive.h"

#include <cmath>

namespace
{
    // Componentes (TS9; o TS808 só muda o op-amp e os dois resistores do buffer de saída, ver `outputDivider`)
    constexpr double C1 = 0.02e-6, R1 = 1.0e3, R2 = 510.0e3;   // entrada: acoplamento e bias do seguidor
    constexpr double C2 = 1.0e-6, R5 = 10.0e3;                 // acoplamento até o clipping
    constexpr double R6 = 4.7e3, C3 = 0.047e-6;                // Zi: 720 Hz
    constexpr double R7 = 51.0e3, driveMax = 500.0e3, C4 = 51.0e-12;
    constexpr double Is = 2.52e-9, nVt = 1.752 * 0.02585;      // 1N4148 (modelo SPICE usual)
    constexpr double R8 = 1.0e3, C5 = 0.22e-6, R16 = 10.0e3;   // passa-baixas antes do tone
    constexpr double toneMax = 20.0e3, R11 = 220.0, C9 = 0.22e-6, R17 = 1.0e3;
    constexpr double R18 = 1.0e3, levelMax = 100.0e3;
    constexpr double opampSwing = 3.5;                         // 4558 a 9 V: ~±3,5 V em torno do bias

    // Buffer de saída (R.G. Keen, tabela de resistores por modelo): série e shunt ao terra depois do emissor, com 10 µF no meio.
    // Único elemento do modelo que muda entre os modos: o divisor dos dois resistores (808: 0,990099; TS9: 0,995322; 0,046 dB).
    // FORA do modelo, por medida e por falta de dado:
    //  - corner do acoplamento de saída (10 µF): 1,6 Hz no 808 e 0,16 Hz no TS9; em 20 Hz são 0,03 dB, inaudível;
    //  - impedância de descida do seguidor, que Keen diz cair pela metade no 808, para ~5 k (na descida o transistor só desliga: o
    //    808 empurra a entrada do amp para baixo com o dobro da força). O efeito é sobre a grade de uma válvula; o Timbrex alimenta uma captura
    //    NAM, sem impedância de entrada. O corte do próprio seguidor (emissor em ~3,9 V = 4,5 V - 0,6 V, estimado; Re 10 k) só
    //    chega a -1,96 V no 808 (-3,55 V no TS9). A saída do Green Drive fica em ±0,5 a 0,7 V com a guitarra calibrada
    //    (0,25 V) e só passa de 2 V com entrada de ~1,7 V para cima (medido no teste), bem acima de guitarra;
    //  - o op-amp: os dois vinham com o JRC4558; Keen atribui o som a trocar o op-amp (recuperação nos cantos do clipping), mas
    //    é teoria dele, sem medida, e não separa 808 de TS9. Sem dado, não dá para modelar.
    double outputDivider (GreenDrive::Mode mode)
    {
        constexpr double rSeries808 = 100.0, rShunt808 = 10.0e3, rSeries9 = 470.0, rShunt9 = 100.0e3;
        return mode == GreenDrive::Mode::ts808 ? rShunt808 / (rShunt808 + rSeries808) : rShunt9 / (rShunt9 + rSeries9);
    }
    float outputRatioFor (GreenDrive::Mode mode) { return (float) (outputDivider (mode) / outputDivider (GreenDrive::Mode::ts9)); }   // TS9 = 1 exato

    // Pot A (logarítmico): 10% da resistência no meio do curso
    double audioTaper (double x) { return (std::pow (81.0, x) - 1.0) / 80.0; }
    double feedbackResistance (double drive) { return R7 + driveMax * audioTaper (drive); }
    double toneFraction (double tone) { return 0.005 + 0.99 * juce::jlimit (0.0, 1.0, tone); }   // sem resistência zero nas pontas
    double levelGain (double level) { return juce::jlimit (0.0, 1.0, level) * levelMax / (levelMax + R18); }

    // Tone: H(s) = (n0 + n1 s) / (d0 + d1 s + d2 s²). a = fração do pot do lado do + (0 = escuro, 1 = brilhante).
    // Nós: N (+ do op-amp, depois do 1k/0,22 µF/10k), W (cursor, 220 + 0,22 µF à terra), - = N (op-amp ideal);
    // Vout = VN + R17 (VN - VW) / Rb. Resolvendo: G = 1/Ra + 1/Rb, D = G R11 C9 + C9, E = D + R17 C9 / Rb.
    struct ToneCoeffs { double n0, n1, d0, d1, d2; };
    ToneCoeffs toneAnalog (double tone)
    {
        const double a = toneFraction (tone), Ra = a * toneMax, Rb = (1.0 - a) * toneMax;
        const double G = 1.0 / Ra + 1.0 / Rb, D = G * R11 * C9 + C9, E = D + R17 * C9 / Rb;
        const double g0 = 1.0 / R8 + 1.0 / R16;
        return { G / R8, E / R8, g0 * G, g0 * D + C5 * G + C9 / Ra, C5 * D };
    }

    double diodeCurrent (double v) { return Is * (std::exp (v / nVt) - std::exp (-v / nVt)); }
}

std::complex<double> GreenDrive::linearResponse (double hz, float driveKnob, float toneKnob, float levelKnob, Mode mode)
{
    const std::complex<double> s (0.0, juce::MathConstants<double>::twoPi * hz);
    const auto in1 = s / (s + 1.0 / (C1 * (R1 + R2)));
    const auto in2 = s / (s + 1.0 / (C2 * R5));
    const double gd0 = 2.0 * Is / nVt;   // diodos parados: condutância de pequeno sinal
    const auto zf = 1.0 / (1.0 / feedbackResistance (driveKnob) + s * C4 + gd0);
    const auto zi = R6 + 1.0 / (s * C3);
    const auto t = toneAnalog (toneKnob);
    const auto toneH = (t.n0 + t.n1 * s) / (t.d0 + t.d1 * s + t.d2 * s * s);
    return in1 * in2 * (1.0 + zf / zi) * toneH * levelGain (levelKnob) * (double) outputRatioFor (mode);
}

void GreenDrive::prepare (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate > 0.0 ? spec.sampleRate : 48000.0;
    maxBlock = juce::jmax (1, (int) spec.maximumBlockSize);
    numChannels = juce::jlimit (1, maxChannels, (int) spec.numChannels);

    oversampling = std::make_unique<juce::dsp::Oversampling<float>> (
        (size_t) numChannels, (size_t) 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
    oversampling->initProcessing ((size_t) maxBlock);
    latency.store ((int) std::lround (oversampling->getLatencyInSamples()));

    // Passa-altas de 1ª ordem pela bilinear: y = a (x - x1) + b y1
    const double K = 2.0 * sampleRate;
    const double w1 = 1.0 / (C1 * (R1 + R2)), w2 = 1.0 / (C2 * R5);
    hp1a = K / (K + w1); hp1b = (K - w1) / (K + w1);
    hp2a = K / (K + w2); hp2b = (K - w2) / (K + w2);

    for (auto* v : { &drive, &tone, &level, &outputRatio })
    {
        v->reset (sampleRate, 0.05);
        v->setCurrentAndTargetValue (v->getTargetValue());
    }
    reset();
}

void GreenDrive::reset() noexcept
{
    if (oversampling != nullptr)
        oversampling->reset();
    state.fill ({});
    lastTone = -1.0f;
    updateTone (tone.getCurrentValue());
    snapToTargets = true;
}

void GreenDrive::setDrive (float knob) noexcept { drive.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }
void GreenDrive::setTone (float knob) noexcept  { tone.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }
void GreenDrive::setLevel (float knob) noexcept { level.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }
void GreenDrive::setMode (Mode m) noexcept      { outputRatio.setTargetValue (outputRatioFor (m)); }

void GreenDrive::updateTone (double t) noexcept
{
    const auto c = toneAnalog (t);
    const double K = 2.0 * sampleRate * oversamplingFactor;   // o tone roda a 4x
    const double A0 = c.d0 + c.d1 * K + c.d2 * K * K;
    tb = { (c.n0 + c.n1 * K) / A0, 2.0 * c.n0 / A0, (c.n0 - c.n1 * K) / A0,
           (2.0 * c.d0 - 2.0 * c.d2 * K * K) / A0, (c.d0 - c.d1 * K + c.d2 * K * K) / A0 };
    lastTone = (float) t;
}

void GreenDrive::process (juce::dsp::ProcessContextReplacing<float>& context) noexcept
{
    auto& block = context.getOutputBlock();
    jassert ((int) block.getNumChannels() <= numChannels);
    const int channels = juce::jmin ((int) block.getNumChannels(), numChannels);
    const int total = (int) block.getNumSamples();
    const double T = 1.0 / (sampleRate * oversamplingFactor), h = 0.5 * T, a3 = T / (2.0 * C3);
    if (snapToTargets)
    {   // 1º bloco depois do prepare/reset: os knobs já começam no valor do preset, sem rampa (o Level subiria de -6 dB)
        for (auto* v : { &drive, &tone, &level, &outputRatio })
            v->setCurrentAndTargetValue (v->getTargetValue());
        updateTone (tone.getCurrentValue());
        snapToTargets = false;
    }

    for (int pos = 0; pos < total; pos += maxBlock)
    {
        const int n = juce::jmin (maxBlock, total - pos);
        auto sub = block.getSubBlock ((size_t) pos, (size_t) n).getSubsetChannelBlock (0, (size_t) channels);

        // acoplamentos da entrada, na taxa do host
        for (int ch = 0; ch < channels; ++ch)
        {
            auto& s = state[(size_t) ch];
            float* x = sub.getChannelPointer ((size_t) ch);
            for (int i = 0; i < n; ++i)
            {
                const double in = std::isfinite (x[i]) ? (double) x[i] : 0.0;   // um NaN travaria os estados para sempre
                const double y1 = hp1a * (in - s.hp1x) + hp1b * s.hp1y;
                s.hp1x = in; s.hp1y = y1;
                const double y2 = hp2a * (y1 - s.hp2x) + hp2b * s.hp2y;
                s.hp2x = y1; s.hp2y = y2;
                x[i] = (float) y2;
            }
        }

        // L = R (o normal antes do amp: a cadeia é mono até um efeito estéreo): calcula um canal e copia
        const bool same = channels == 2 && std::equal (sub.getChannelPointer (0), sub.getChannelPointer (0) + n, sub.getChannelPointer (1));
        const int computed = same ? 1 : channels;

        auto up = oversampling->processSamplesUp (sub);
        const int n4 = n * oversamplingFactor;
        const bool moving = drive.isSmoothing() || tone.isSmoothing();
        const int step = (moving ? 1 : toneUpdateInterval) * oversamplingFactor;   // knob girando: coeficientes a cada amostra
        for (int start = 0; start < n4; start += step)
        {
            const int len = juce::jmin (step, n4 - start);
            const int baseLen = len / oversamplingFactor;
            const double gf = 1.0 / feedbackResistance (drive.skip (baseLen));
            if (const float t = tone.skip (baseLen); ! juce::exactlyEqual (t, lastTone))
                updateTone (t);

            for (int ch = 0; ch < computed; ++ch)
            {
                auto& s = state[(size_t) ch];
                float* x = up.getChannelPointer ((size_t) ch) + start;
                for (int i = 0; i < len; ++i)
                {
                    const double u = x[i] * voltsPerUnit;

                    // Zi (4,7k + 47 nF): trapézio no capacitor; a corrente que passa nele é a do Zf
                    const double vC = (s.vC3 + a3 * (s.iPrev + u / R6)) / (1.0 + a3 / R6);
                    const double iz = (u - vC) / R6;

                    // Zf: C4 dv/dt = i - v/Rf - Id(v). Trapézio + Newton (a função é crescente; passo limitado)
                    const double rhs = C4 * s.vf + h * (iz + s.fPrev);
                    double v = s.vf;
                    for (int k = 0; k < 24; ++k)
                    {
                        const double ep = std::exp (v / nVt), en = 1.0 / ep;
                        const double f = C4 * v + h * (gf * v + Is * (ep - en)) - rhs;
                        const double df = C4 + h * (gf + Is / nVt * (ep + en));
                        const double dv = juce::jlimit (-0.1, 0.1, f / df);
                        v = juce::jlimit (-1.2, 1.2, v - dv);
                        if (std::abs (dv) < 1.0e-9)
                            break;
                    }
                    s.vC3 = vC;
                    s.iPrev = iz;
                    s.vf = v;
                    s.fPrev = iz - gf * v - diodeCurrent (v);

                    const double clip = juce::jlimit (-opampSwing, opampSwing, u + v);

                    // tone (biquad, DF2T)
                    const double y = tb[0] * clip + s.z1;
                    s.z1 = tb[1] * clip - tb[3] * y + s.z2;
                    s.z2 = tb[2] * clip - tb[4] * y;
                    x[i] = (float) (y / voltsPerUnit);
                }
            }
        }
        if (same)
        {
            std::copy (up.getChannelPointer (0), up.getChannelPointer (0) + n4, up.getChannelPointer (1));
            state[1] = state[0];   // o canal 2 segue igual se a entrada deixar de ser mono
        }
        oversampling->processSamplesDown (sub);

        for (int i = 0; i < n; ++i)
        {
            const float g = (float) (levelGain (level.getNextValue()) * outputRatio.getNextValue());
            for (int ch = 0; ch < channels; ++ch)
                sub.getChannelPointer ((size_t) ch)[i] *= g;
        }
    }
}
