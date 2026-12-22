#pragma once

#include "PedalBase.h"

#include <complex>

/** Ordem do oversampling (1 = 2x), escolhida por medida de aliasing e CPU (ver o teste do BB Drive). */
inline constexpr int bbDriveOsOrder = 2;

/** BB Drive: modelo do circuito do overdrive de baixo ganho (Marshall Bluesbreaker), componente a componente.
    Fontes: parte de componentes e explicação dos estágios dos kits General Guitar Gadgets, PedalPCB e Aion FX (Cerulean).
    Não existe esquema oficial público; o que é inferência está marcado em BBDrive.cpp.

    entrada (10 nF / 1 M: graves abaixo de ~16 Hz)
      -> estágio 1, não-inversor: 1 + Rfb / Zg. Rfb = parte do pot Gain (100 k linear) em paralelo com 47 pF;
         Zg = (4,7 k + 10 nF) || (3,3 k + 10 nF): o ganho sobe com a frequência (com o Gain no máximo: 1,6 em 100 Hz, ~6 em 500 Hz,
         ~18 em 1,5 kHz, ~33 em 3,4 kHz e ~46 em 10 kHz); no mínimo é 1.
      -> estágio 2, inversor, com os diodos na realimentação: entrada = (10 k + 100 nF + a outra parte do pot Gain),
         realimentação = 220 k || (6,8 k + 2 x 1N914 em antiparalelo com 2 x 1N914). Os dois estágios dividem o pot:
         ganho do estágio 2 de 2 (mínimo) a 22 (máximo). Resolvido por amostra (Newton), sem estado.
      -> filtro de 6,8 k + 10 nF e o Tone (25 k linear em série com um segundo 10 nF), acoplamento de saída e Volume (100 k log).

    Unidade: 1,0 da amostra = 1 V no circuito. A polaridade (o estágio 2 inverte) não é modelada. Processa até 2 canais. */
struct BBDriveChannel
{
    analog::Iir<1>::State hpIn {}, coupling {};
    analog::Iir<3>::State stage1 {}, post {};   // post: filtro de saída e acoplamento
    double u = 0.0;   // tensão no conjunto de diodos (ponto de partida do Newton)
};

class BBDrive : public PedalBase<BBDrive, BBDriveChannel, bbDriveOsOrder>
{
public:
    // Knobs de 0 a 1, como no pedal. Suavizados.
    void setGain (float knob) noexcept   { gain.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }
    void setTone (float knob) noexcept   { tone.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }
    void setVolume (float knob) noexcept { volume.setTargetValue ((float) analog::audioTaper (knob)); }

    /** Resposta de pequeno sinal (diodos desligados) do circuito, pela fórmula. Os testes comparam o DSP com ela. */
    static std::complex<double> linearResponse (double hz, float gain, float tone, float volume);

    static constexpr double voltsPerUnit = 1.0;

private:
    friend class PedalBase<BBDrive, BBDriveChannel, bbDriveOsOrder>;
    using Channel = BBDriveChannel;

    void prepareFilters();
    void snap() noexcept;
    bool isMoving() noexcept { return gain.isSmoothing() || tone.isSmoothing() || volume.isSmoothing(); }
    void updateFilters (int baseSamples) noexcept;
    double tickOs (Channel& s, double x) noexcept;
    void setGainFilters (double g) noexcept;
    void setPostFilter (double t) noexcept;

    analog::Iir<1> hpIn, coupling;
    analog::Iir<3> stage1, post;
    juce::SmoothedValue<float> gain { 0.5f }, tone { 0.5f }, volume { 0.1f };   // volume guarda o ganho do pot, não a posição
    float lastGain = -1.0f, lastTone = -1.0f;
    double volumeGain = 0.1;
};
