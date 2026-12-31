#pragma once

#include "PedalBase.h"
#include "TubeCircuit.h"

/** Ordem do oversampling a 44,1 e 48 kHz (2 = 4x), escolhida por medida: ver Tests/AmpTests.cpp (aliasing e CPU) e o ROADMAP (TBX-713). */
inline constexpr int dreamerOsOrder = 2;

/** O estado de um canal: capacitores e indutores de cada rede (em trapézio), as tensões das portas das válvulas (partida do Newton) e a fonte. */
struct DreamerChannel
{
    std::array<double, 8> x1 {};    // 1o estágio, tone e Volume
    std::array<double, 5> x2 {};    // 2o estágio
    std::array<double, 2> x3 {};    // estágio extra do canal Vibrato
    std::array<double, 16> x4 {};   // inversor, potência, transformador e alto-falante
    std::array<double, 3> p1 {}, p2 {};
    std::array<double, 2> p3 {};
    std::array<double, 8> p4 {};
    std::array<double, 3> q1 {}, q2 {};             // as mesmas portas na amostra anterior: a partida segue a reta das duas últimas
    std::array<double, 2> q3 {};
    std::array<double, 8> q4 {};
    double ka = 0.0, ke = 0.0;                      // catodos dos 2o e 3o estágios na amostra anterior (25 uF: quase parados)
    std::array<double, 2> vs {}, is {};             // telas: tensão (partida da próxima amostra) e corrente
    double va = 0.0, vb = 0.0, vc = 0.0, vd = 0.0;  // fonte: placas da potência, telas, inversor, pré
    double iChoke = 0.0;
};

/** Dreamer: o canal Vibrato do Fender Deluxe Reverb AB763 (TBX-713), componente a componente, da entrada 1 ao alto-falante. Sem reverb nem tremolo, mas com o
    que resta deles no caminho do som direto (fábrica: thetubestore.com/lib/thetubestore/schematics/Fender/Fender-Deluxe-Reverb-AB763-Schematic.pdf):
      - o estágio extra depois do Volume (3,3 M // 10 pF contra 220 k), que existe para somar o reverb;
      - o resistor de 470 k do Reverb, que com o Reverb em 0 vai ao terra nessa mesma grade;
      - a entrada do circuito de reverb (500 pF + 1 M) pendurada no 2o estágio;
      - o potenciômetro Intensity (50 k), que carrega o estágio extra mesmo com o tremolo parado: cerca de -5 dB.
    Também fica o canal Normal, parado: ele divide a mistura (outros -5 dB), e o 2o triodo dele, no mesmo catodo, devolve à mistura um pouco do sinal.

    entrada (68 k // 68 k) -> 7025 -> tone (Treble 250 k A, Bass 250 k A, Middle fixo de 6,8 k) -> Volume 1 M A com 47 pF -> 7025 -> 3,3 M // 10 pF -> 7025
      -> mistura -> inversor 12AT7 -> 2x 6V6GT com bias fixo de -35 V -> transformador 6600:8 -> alto-falante, com realimentação (820 / 47) da saída ao inversor.
      Fonte: GZ34, choke e quatro capacitores; ela cede com o sinal forte (o "sag").

    Modelo: quatro redes lineares ligadas pelas grades (TubeCircuit.h). A potência, com inversor, transformador, alto-falante e realimentação, é uma rede só, sem atraso no laço.
    Aproximações (medidas contra o ngspice no circuito inteiro, Tests/spice/amps.py): capacitância de Miller fixa entre redes; catodos com uma amostra
    sobreamostrada de atraso (25 uF); os dois triodos parados como resistências; o acionador do
    reverb como 1 M, sem a corrente de grade (efeito medido: até 0,1 ponto de THD); sem o zumbido da rede elétrica. As das peças (transformador, alto-falante, fonte) estão em amps.py.

    1,0 na entrada = 1 V de pico. A saída é a tensão no alto-falante, dividida por `voltsPerUnit`. O Output não existe no amp original: é um recurso do Timbrex, no bloco. */
class Dreamer : public PedalBase<Dreamer, DreamerChannel, dreamerOsOrder>
{
public:
    void setVolume (float v) noexcept { volume.setTargetValue (juce::jlimit (0.0f, 1.0f, v)); }
    void setTreble (float v) noexcept { treble.setTargetValue (juce::jlimit (0.0f, 1.0f, v)); }
    void setBass (float v) noexcept   { bass.setTargetValue (juce::jlimit (0.0f, 1.0f, v)); }

    static constexpr double voltsPerUnit = 40.0;   // com guitarra gravada e Volume no meio, o nível dos Amps por captura; o maior pico do alto-falante (~36 V) não corta

    /** As tensões de repouso, com os nomes de Tests/spice/amps.py, para os testes. */
    struct Bias { double va, vb, vc, vd, p1, k1, p2, ka, p4, ke, pa, pb, k5; };
    static Bias bias();

#ifdef TIMBREX_TESTING
    enum Node { afterVolume, thirdGrid, thirdOut, powerGrid, speaker };
    /** O circuito direto na taxa sobreamostrada, sem os filtros do oversampling, do repouso: para comparar com o ngspice. Depois do prepare. */
    void runCircuit (const double* in, double* out, int n, Node node = speaker, double* supply = nullptr) noexcept;
    double getCircuitRate() const noexcept { return osRate; }
    bool poisonNext = false;
#endif

private:
    friend class PedalBase<Dreamer, DreamerChannel, dreamerOsOrder>;
    using Channel = DreamerChannel;

    /** O circuito roda perto de 192 kHz em qualquer host: 4x a 48 kHz, 2x a 96 kHz, direto a 192 kHz. Acima disso só o custo sobe. */
    int orderFor (double rate) const noexcept { return rate > 150.0e3 ? 0 : rate > 70.0e3 ? 1 : dreamerOsOrder; }
    void prepareFilters();
    void snap() noexcept;
    Channel restState() const noexcept { return rest; }
    bool isMoving() noexcept { return volume.isSmoothing() || treble.isSmoothing() || bass.isSmoothing(); }
    void updateFilters (int baseSamples) noexcept;
    double tickOs (Channel&, double x) noexcept;
    void setTone() noexcept;

    using Net1 = tube::Matrices<3, 8, 3, 2>;
    using Net2 = tube::Matrices<3, 5, 4, 3>;
    using Net3 = tube::Matrices<2, 2, 3, 3>;
    using Net4 = tube::Matrices<8, 16, 5, 3>;
    Net1 net1; Net2 net2; Net3 net3; Net4 net4;
    Channel rest {};
    juce::SmoothedValue<float> volume { 0.5f }, treble { 0.5f }, bass { 0.5f };
    std::array<double, 3> lastTone { -1.0, -1.0, -1.0 };
#ifdef TIMBREX_TESTING
    std::array<double, 5> probe {};
#endif
};
