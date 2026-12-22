#pragma once

#include "PedalBase.h"

#include <complex>

/** Ordem do oversampling (1 = 2x), escolhida por medida de aliasing e CPU (ver o teste do BB Drive). */
inline constexpr int bbDriveOsOrder = 2;

/** BB Drive: modelo do circuito do overdrive de baixo ganho (Marshall Bluesbreaker), componente a componente.
    Referência: o Bluesbreaker da caixa preta, pelo esquema da General Guitar Gadgets (generalguitargadgets.com/pdf/ggg_mbb_sc.pdf), igual ao do Aion Cerulean no modo V2.
    Não existe esquema oficial público. Conferido contra o ngspice (Tests/spice/drives.py); sem comparação com um pedal físico.

    entrada (10 nF / 1 M: graves abaixo de ~16 Hz)
      -> estágio 1, não-inversor: 1 + Rfb / Zg. Rfb = parte do pot Gain (100 k linear) em paralelo com 47 pF;
         Zg = 4,7 k || (3,3 k + 10 nF), em série com outros 10 nF ao terra: o ganho sobe com a frequência; no mínimo é 1.
      -> estágio 2, inversor, com os diodos na realimentação: entrada = (10 k + 100 nF + a outra parte do pot Gain),
         realimentação = 220 k || (6,8 k + 2 x 1N914 em antiparalelo com 2 x 1N914). Os dois estágios dividem o pot:
         ganho do estágio 2 de 2 (mínimo) a 22 (máximo). Resolvido por amostra (Newton), sem estado.
      -> 1 k e o Tone (pot de 25 k linear da saída a 10 nF ao terra), do cursor 6,8 k + 10 nF, Volume (100 k log) e o acoplamento de saída.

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
