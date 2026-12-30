#pragma once

#include "PedalBase.h"
#include "TubeCircuit.h"

/** Ordem do oversampling a 44,1 e 48 kHz (2 = 4x), como no Dreamer; medida em Tests/AmpTests.cpp. */
inline constexpr int vocareOsOrder = 2;

/** O estado de um canal: ver DreamerChannel. */
struct VocareChannel
{
    std::array<double, 6> x1 {};    // 1o estágio e Volume
    std::array<double, 7> x2 {};    // Top Boost: estágio, seguidor de catodo e tone
    std::array<double, 16> x3 {};   // inversor, Cut, potência, transformador e alto-falante
    std::array<double, 3> p1 {}, q1 {};
    std::array<double, 4> p2 {}, q2 {};
    std::array<double, 8> p3 {}, q3 {};
    double ka = 0.0;                                // catodo do Top Boost na amostra anterior (25 uF: quase parado)
    std::array<double, 2> vs {}, is {};             // telas, medidas do catodo, e as correntes de cada par
    double kk = 0.0;                                // catodo das EL84
    double va = 0.0, vb = 0.0, vc = 0.0, vd = 0.0, ve = 0.0;   // fonte: placas da potência, telas, inversor, 1o estágio, Top Boost
    double iChoke = 0.0;
};

/** Vocare: o canal Brilliant com Top Boost de um Vox AC30/6 da JMI, 1964 (TBX-713), da entrada 1 ao alto-falante.

    É uma RECONSTRUÇÃO, não a cópia de um exemplar: não há folha de fábrica do Top Boost integrado. Junta a JMI OS/065 (AC30/6 Normal, issue 4, 11-9-1964: entrada, potência,
    Cut e fonte, com 320 V nas telas) com a JMI OS/010 (unidade Top Boost, issue 3, fev/1965). Fontes, conflitos entre as folhas e aproximações em Tests/spice/amps.py.

    entrada (68 k // 68 k) -> ECC83 -> 500 pF -> Volume 500 k log com 100 pF (`Mode`) -> ECC83 -> seguidor de catodo -> Treble e Bass 1 M log -> mistura com o canal Normal parado (220 k + 220 k)
      -> inversor ECC83 -> Cut (250 k log + 4,7 nF entre as grades) -> 4x EL84 com bias de catodo (50 ohm) -> transformador 4000:8 -> alto-falante. Sem realimentação.
      Fonte: GZ34, choke de 15 H; ela cede com o sinal forte.

    Modelo: três redes ligadas pelas grades (TubeCircuit.h). Cada par de EL84 em paralelo é uma válvula com o dobro da corrente.
    Aproximações do DSP (medidas contra o ngspice no circuito inteiro): Miller fixo entre redes; catodos do Top Boost e das EL84 com uma amostra sobreamostrada de atraso;
    a saída do tone vista da grade do inversor, quando ela conduz, como fonte com resistência fixa; os triodos do canal Normal como resistência; sem o zumbido da rede elétrica, que no original modula o som saturado.

    1,0 na entrada = 1 V de pico. O Cut segue o nome: 0 = aberto, 1 = corta mais agudo; a lei do potenciômetro é a do amp que o Zollner mediu, que gira ao contrário. O Output é do Timbrex e fica no bloco. */
class Vocare : public PedalBase<Vocare, VocareChannel, vocareOsOrder>
{
public:
    void setVolume (float v) noexcept { volume.setTargetValue (juce::jlimit (0.0f, 1.0f, v)); }
    void setTreble (float v) noexcept { treble.setTargetValue (juce::jlimit (0.0f, 1.0f, v)); }
    void setBass (float v) noexcept   { bass.setTargetValue (juce::jlimit (0.0f, 1.0f, v)); }
    void setCut (float v) noexcept    { cut.setTargetValue (juce::jlimit (0.0f, 1.0f, v)); }

    /** Onde vai o capacitor de 100 pF do Volume. As folhas de fábrica discordam, e o som muda nos agudos: Dark tem 3,5 dB a menos em 5 kHz e 6 dB em 8 kHz, com o Volume no meio.
          bright: do cursor ao lado do sinal (VSL OS/013, 1969; Dallas SC/V/1313, 1974): os agudos passam por fora do Volume;
          dark:   do cursor ao terra (JMI OS/010, a folha-base do Top Boost, 1965; E.M.E., 1968; VSL, 1971): os agudos vão ao terra.
        Trocar move o capacitor aos poucos, em 50 ms, como as chaves dos pedais. */
    enum class Mode { bright, dark };
    void setMode (Mode m) noexcept { bright.setTargetValue (m == Mode::bright ? 1.0f : 0.0f); }

    static constexpr double voltsPerUnit = 40.0;   // o mesmo do Dreamer: o maior pico do alto-falante não corta

    /** As tensões de repouso, com os nomes de Tests/spice/amps.py, para os testes. */
    struct Bias { double va, vb, vc, vd, ve, p1, k1, pa, ka, kf, p5, p6, k5, kk; };
    static Bias bias();

#ifdef TIMBREX_TESTING
    enum Node { afterVolume, toneDriver, inverterInput, powerGrid, speaker };
    /** O circuito direto na taxa sobreamostrada, sem os filtros do oversampling, do repouso: para comparar com o ngspice. Depois do prepare. */
    void runCircuit (const double* in, double* out, int n, Node node = speaker, double* supply = nullptr) noexcept;
    double getCircuitRate() const noexcept { return osRate; }
    bool poisonNext = false;
#endif

private:
    friend class PedalBase<Vocare, VocareChannel, vocareOsOrder>;
    using Channel = VocareChannel;

    /** O circuito roda perto de 192 kHz em qualquer host, como no Dreamer. */
    int orderFor (double rate) const noexcept { return rate > 150.0e3 ? 0 : rate > 70.0e3 ? 1 : vocareOsOrder; }
    void prepareFilters();
    void snap() noexcept;
    Channel restState() const noexcept { return rest; }
    bool isMoving() noexcept { return volume.isSmoothing() || treble.isSmoothing() || bass.isSmoothing() || cut.isSmoothing() || bright.isSmoothing(); }
    void updateFilters (int baseSamples) noexcept;
    double tickOs (Channel&, double x) noexcept;
    void setKnobs() noexcept;

    tube::Matrices<3, 6, 4, 2> net1;
    tube::Matrices<4, 7, 2, 5> net2;
    tube::Matrices<9, 16, 4, 3> net3Open;   // com o Cut como última porta
    tube::Matrices<8, 16, 4, 3> net3;
    Channel rest {};
    juce::SmoothedValue<float> volume { 0.5f }, treble { 0.5f }, bass { 0.5f }, cut { 0.3f }, bright { 1.0f };
    int sinceKnobs = 0;
    std::array<double, 5> last { -1.0, -1.0, -1.0, -1.0, -1.0 };
#ifdef TIMBREX_TESTING
    std::array<double, 5> probe {};
#endif
};
