#include "Rotary.h"

namespace
{
    constexpr float twoPi = juce::MathConstants<float>::twoPi;
    constexpr float minDelaySamples = 2.0f;   // o interpolador cúbico precisa de uma amostra à frente do ponto lido

    int nextPowerOfTwo (int n)
    {
        int p = 64;
        while (p < n) p <<= 1;
        return p;
    }
}

void Rotary::Rotor::configure (double fs)
{
    accCoef = 1.0 - std::exp (-1.0 / ((double) accSeconds * fs));
    decCoef = 1.0 - std::exp (-1.0 / ((double) decSeconds * fs));

    // Diretividade u^2 com u = (1 + cos)/2, mais o piso: o ganho médio de potência sai de momentos fechados.
    const float f = floorGain;
    const float meanSquare = f * f + 2.0f * f * (1.0f - f) * (3.0f / 8.0f) + (1.0f - f) * (1.0f - f) * (35.0f / 128.0f);
    norm = 1.0f / std::sqrt (meanSquare);

    const double maxDelay = 2.0 * radius / speedOfSound * fs + minDelaySamples + 4.0;
    const int size = nextPowerOfTwo ((int) std::ceil (maxDelay) + 4);
    line.assign ((size_t) size, 0.0f);
    mask = size - 1;
}

void Rotary::Rotor::reset (bool keepSpeed) noexcept
{
    std::fill (line.begin(), line.end(), 0.0f);
    writeIndex = 0;
    lp[0] = lp[1] = 0.0f;
    angle = 0.0;
    if (keepSpeed)
        hz = targetHz;
}

float Rotary::Rotor::read (float delaySamples) const noexcept
{
    // Cúbica de Hermite (Catmull-Rom) sobre 4 amostras; delaySamples está em [2, tamanho - 4].
    const int i = (int) delaySamples;
    const float t = 1.0f - (delaySamples - (float) i);   // fração a partir da amostra mais antiga das duas centrais
    const float y0 = line[(size_t) ((writeIndex - i - 2) & mask)];
    const float y1 = line[(size_t) ((writeIndex - i - 1) & mask)];
    const float y2 = line[(size_t) ((writeIndex - i) & mask)];
    const float y3 = line[(size_t) ((writeIndex - i + 1) & mask)];
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + y1;
}

void Rotary::Rotor::tick (float in, float& outLeft, float& outRight, const Rotary& owner) noexcept
{
    hz += (targetHz - hz) * (targetHz > hz ? accCoef : decCoef);
    angle += hz / owner.sampleRate;
    angle -= std::floor (angle);

    writeIndex = (writeIndex + 1) & mask;
    line[(size_t) writeIndex] = in;

    const float theta = twoPi * (float) angle;
    const float s = std::sin (theta), c = std::cos (theta);
    constexpr float d = micDistance;
    const float nearest = d - radius;

    for (int m = 0; m < 2; ++m)
    {
        // microfone a +-60 graus da frente; cos(theta - azimute) é a mesma conta da distância e da diretividade
        const float cosRel = c * owner.cosMic + (m == 0 ? s : -s) * owner.sinMic;
        const float distance = std::sqrt (d * d + radius * radius - 2.0f * d * radius * cosRel);
        const float y = read ((distance - nearest) * owner.samplesPerMetre + minDelaySamples);

        const float u = 0.5f * (1.0f + cosRel);
        const float facing = u * u;   // 1 apontando para o microfone, 0 do lado oposto
        const float x = owner.lpScale * (lpAwayHz + (lpFacingHz - lpAwayHz) * facing);
        lp[m] += (x / (1.0f + x)) * (y - lp[m]);
        (m == 0 ? outLeft : outRight) = lp[m] * (floorGain + (1.0f - floorGain) * facing) * norm;
    }
}

void Rotary::prepare (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    samplesPerMetre = (float) sampleRate / speedOfSound;
    lpScale = twoPi / (float) sampleRate;
    cosMic = std::cos (micHalfAngle);
    sinMic = std::sin (micHalfAngle);

    crossover.prepare ({ spec.sampleRate, spec.maximumBlockSize, 1 });
    crossover.setCutoffFrequency (crossoverHz);

    horn.radius = hornRadius;  horn.floorGain = hornFloor;  horn.lpAwayHz = hornLowpassAwayHz;  horn.lpFacingHz = hornLowpassFacingHz;
    horn.accSeconds = hornAccSeconds;  horn.decSeconds = hornDecSeconds;
    drum.radius = drumRadius;  drum.floorGain = drumFloor;  drum.lpAwayHz = drumLowpassAwayHz;  drum.lpFacingHz = drumLowpassFacingHz;
    drum.accSeconds = drumAccSeconds;  drum.decSeconds = drumDecSeconds;
    horn.configure (sampleRate);
    drum.configure (sampleRate);

    for (auto* s : { &hornGainSm, &drumGainSm, &mixSm })
        s->reset (sampleRate, 0.03);
    setHornRates (slowHorn, fastHorn);
    setBalance (balance);
    setMix (mix);
    for (auto* s : { &hornGainSm, &drumGainSm, &mixSm })
        s->setCurrentAndTargetValue (s->getTargetValue());
    reset();
}

void Rotary::reset() noexcept
{
    crossover.reset();
    horn.reset (true);
    drum.reset (true);
}

void Rotary::setHornRates (float slowHz, float fastHz) noexcept
{
    horn.slowHz = slowHorn = slowHz;
    horn.fastHz = fastHorn = fastHz;
    drum.slowHz = (float) ((double) slowHz * drumSlowHz / hornSlowHz);   // em double: sem Sync dá exatamente as velocidades do Leslie
    drum.fastHz = (float) ((double) fastHz * drumFastHz / hornFastHz);
    setSpeed (speed);
}

void Rotary::setSpeed (Speed newSpeed) noexcept
{
    speed = newSpeed;
    horn.targetHz = (double) (speed == Speed::fast ? horn.fastHz : horn.slowHz);
    drum.targetHz = (double) (speed == Speed::fast ? drum.fastHz : drum.slowHz);
}

void Rotary::setBalance (float newBalance) noexcept
{
    balance = juce::jlimit (0.0f, 1.0f, newBalance);
    hornGainSm.setTargetValue (juce::jmin (1.0f, 2.0f * balance));
    drumGainSm.setTargetValue (juce::jmin (1.0f, 2.0f * (1.0f - balance)));
}

void Rotary::setMix (float newMix) noexcept
{
    mix = juce::jlimit (0.0f, 1.0f, newMix);
    mixSm.setTargetValue (mix);
}

void Rotary::process (juce::dsp::ProcessContextReplacing<float>& context) noexcept
{
    auto& block = context.getOutputBlock();
    if (context.isBypassed || block.getNumChannels() == 0)
        return;

    const int numSamples = (int) block.getNumSamples();
    const bool stereo = block.getNumChannels() > 1;
    auto* left = block.getChannelPointer (0);
    auto* right = stereo ? block.getChannelPointer (1) : left;

    for (int i = 0; i < numSamples; ++i)
    {
        const float dryL = left[i], dryR = right[i];
        float low = 0.0f, high = 0.0f;
        crossover.processSample (0, 0.5f * (dryL + dryR), low, high);

        float hornL, hornR, drumL, drumR;
        horn.tick (high, hornL, hornR, *this);
        drum.tick (low, drumL, drumR, *this);

        const float gh = hornGainSm.getNextValue(), gd = drumGainSm.getNextValue(), mx = mixSm.getNextValue();
        const float wetL = gh * hornL + gd * drumL, wetR = gh * hornR + gd * drumR;
        left[i] = dryL + (wetL - dryL) * mx;
        if (stereo)
            right[i] = dryR + (wetR - dryR) * mx;
    }
}
