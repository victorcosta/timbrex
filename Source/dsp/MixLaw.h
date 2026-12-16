#pragma once

/** Lei do knob Mix de Delay e Reverb (0 a 1), em ganhos de amplitude do efeito (wet) e do som original (dry):
    - 0 a 50%: o original fica inteiro (dry = 1) e o efeito sobe em curva quadrática (começo suave: 10% = -28 dB,
      25% = -12 dB); em 50% efeito e original têm o mesmo nível;
    - 50% a 100%: o efeito fica inteiro (wet = 1) e o original desce em curva quadrática até sumir em 100%.
    As duas funções são contínuas em 50%. Chame com o mix já suavizado. */
namespace MixLaw
{
    inline float wet (float mix) noexcept
    {
        const float u = 2.0f * mix;
        return mix < 0.5f ? u * u : 1.0f;
    }

    inline float dry (float mix) noexcept
    {
        const float u = 2.0f * (1.0f - mix);
        return mix <= 0.5f ? 1.0f : u * u;
    }
}
