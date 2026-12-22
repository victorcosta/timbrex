#pragma once

#include "PedalBase.h"

#include <complex>

/** Ordem do oversampling (1 = 2x, 2 = 4x), escolhida por medida: ver o teste do Big Fuzz (aliasing e CPU) e o ROADMAP (TBX-719). */
inline constexpr int bigFuzzOsOrder = 2;

/** Big Fuzz: o Electro-Harmonix Big Muff Pi, componente a componente, com a chave de versão Triangle / Ram's Head / Russian.
    As três versões têm a mesma topologia; trocam resistores e capacitores (tabela em BigFuzz.cpp, com a revisão de cada uma e a fonte):
      - Triangle   = Kit Rae "Version 1 Triangle 72#2" (a BOM "Triangle" da General Guitar Gadgets segue este circuito, com divergências);
      - Ram's Head = Kit Rae "Version 2 Violet 1st Version 1973 #4" (a variante V2 mais comum, segundo ele);
      - Russian    = Kit Rae "Version 7C/8 Bubble Font Green/Black Russian" (o netlist do Big-Bubble-Muff, MIT, conferido contra o ngspice).
    Numeração do Kit Rae: Q4 é o booster de entrada e Q1 o estágio de saída.

    entrada (R2 + C1) -> Q4 emissor comum com realimentação em derivação (R9 || C10 do coletor à base, R14 da base ao terra, R13 no coletor, R22 no emissor)
      -> C4 -> Sustain (100 k linear, divisor com R23 ao terra) -> C5 + R19 -> Q3 (mesmo estágio, mais C6 em série com dois 1N914 antiparalelos da base
      ao coletor: o clipe) -> C13 + R12 -> Q2 (igual ao Q3, com C7 e o par de diodos) -> tone passivo direto do coletor do Q2 (passa-altas C9 + R5,
      passa-baixas R8 + C8, Tone 100 k linear entre os dois) -> C3 -> Q1 (polarização por divisor R7 / R3, R6 no coletor, R4 no emissor) -> C2 -> Volume
      (100 k linear) -> carga de 1 MΩ (a entrada do amp).

    Modelo: o circuito inteiro numa só rede (os estágios carregam uns aos outros pelo R19 / R12 e pelo tone), com os capacitores em trapézio e os quatro
    transistores em Ebers-Moll (núcleo do BC547C) e os diodos em Shockley (1N914). 14 incógnitas por amostra (base, coletor e emissor de cada transistor
    e o nó entre o capacitor e os diodos de cada clipe), resolvidas por Newton com eliminação em blocos (a matriz é tridiagonal por blocos: cada estágio só
    vê o vizinho por um ramo linear). O Newton tem limite de iterações, passo limitado nas junções (o `pnjlim` do SPICE, também no chute inicial, que é a
    extrapolação linear das duas amostras anteriores) e, se não convergir, fica com a melhor estimativa; estado não finito volta ao repouso (`restState`).
    Escolhido por medida contra o ngspice (os dados do Big-Bubble-Muff): o nodal acerta a forma de onda do Russian em -66 / -50 / -44 dB (1 kHz, 10 mV / 0,1 V / 1 V)
    e -100 / -97 / -90 dB (100 Hz, Sustain 0 / 0,5 / 1), nos arquivos inteiros; o teste confere o último período de cada um (Tests/BigBubbleMuffSpice.h). Estágio a
    estágio (a base do estágio seguinte da amostra anterior) dava -45 / -45 / -41 e -61 / -70 / -62 dB (medido durante o desenvolvimento, não reproduzido por teste)
    com as mesmas iterações e a mesma CPU: com a eliminação em blocos o acoplamento exato custa só duas substituições por estágio.
    O Tone e a chave rebalanceiam as cargas dos capacitores para o repouso novo a cada passo da rampa (tira o degrau CC que o pot do Tone e a polarização
    passariam adiante; o regime é o do circuito). Ver BigFuzz.cpp.

    Unidade: 1,0 da amostra = 1 V no circuito. Processa até 2 canais. */
struct BigFuzzChannel
{
    std::array<double, 14> x {}, xPrev {};   // solução das duas amostras anteriores: Q4 (b, c, e), Q3 (b, c, e, d), Q2 (b, c, e, d), Q1 (b, c, e), V absolutos
    std::array<double, 13> v {}, i {};    // capacitores (trapézio): tensão e corrente, na ordem de `Cap` em BigFuzz.cpp
};

class BigFuzz : public PedalBase<BigFuzz, BigFuzzChannel, bigFuzzOsOrder>
{
public:
    enum class Version { triangle, ramsHead, russian };

    // Knobs de 0 a 1, como no pedal (os três pots são lineares nas três versões, pelos esquemas do Kit Rae). Suavizados; a chave é uma rampa de 50 ms.
    void setSustain (float knob) noexcept { sustain.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }
    void setTone (float knob) noexcept    { tone.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }
    void setVolume (float knob) noexcept  { volume.setTargetValue (juce::jlimit (0.0f, 1.0f, knob)); }
    void setVersion (Version v) noexcept  { version.setTargetValue ((float) v); }

    /** Tensões de cada nó em pequeno sinal (fasores, entrada = 1 V), pelo nodal complexo do circuito linearizado no ponto de repouso (diodos parados).
        Independente do DSP no tempo; os testes comparam com ele. Índices em `Node`. */
    enum Node { n1, b4, c4, e4, s3, s2, n5, b3, c3, e3, d3, n13, b2, c2, e2, d2, t3, t2, t1, b1, c1, e1, v3, out, numNodes };
    static std::array<std::complex<double>, numNodes> smallSignal (double hz, float sustain, float tone, float volume, Version v);
    static std::complex<double> linearResponse (double hz, float sustain, float tone, float volume, Version v) { return smallSignal (hz, sustain, tone, volume, v)[out]; }

    /** Ponto de repouso (V absolutos), na ordem de `BigFuzzChannel::x`. */
    static std::array<double, 14> bias (Version v);

    /** Componentes de uma versão, para os testes (nomes do Kit Rae). */
    struct Parts { double R2, C1, R14, R9, C10, R13, R22, C4, R23, C5, R19, R20, R17, C12, C6, R18, R21, C13, R12, R16, R15, C11, C7, R11, R10, C9, R5, R8, C8, C3, R7, R3, R6, R4, C2; };
    static const Parts& parts (Version v);

#ifdef TIMBREX_TESTING
    /** Só no build de teste (escrita na thread de áudio): extremos dos coletores e da tensão nos diodos de cada clipe (d - c) desde o último `resetProbe`. */
    struct Probe { std::array<double, 4> cMax {}, cMin {}; double clip3Max = 0.0, clip3Min = 0.0, clip2Max = 0.0, clip2Min = 0.0; };
    Probe getProbe() const noexcept { return probe; }
    void resetProbe() noexcept { probe = { { -1.0e9, -1.0e9, -1.0e9, -1.0e9 }, { 1.0e9, 1.0e9, 1.0e9, 1.0e9 } }; }
    /** Falha forçada: `maxIterations` = limite do Newton (1 força a estimativa sem convergir); `poisonNext` põe NaN no estado na próxima amostra. */
    int testMaxIterations = 0;
    bool poisonNext = false;
    /** O circuito direto na taxa sobreamostrada (sem os filtros do oversampling), no canal 0, partindo do repouso com os knobs nos alvos: para comparar com o
        ngspice na mesma grade. Depois do `prepare`. */
    void runCircuit (const double* in, double* out, int n) noexcept { snap(); for (int i = 0; i < n; ++i) out[i] = tickOs (state[0], in[i]); }
    /** O maior resíduo das leis de Kirchhoff (A) nos quatro estágios, nas 257 entradas da tabela de repouso ao longo da chave: confere que o Newton offline convergiu. */
    static double restResidual();
#endif

    static constexpr double voltsPerUnit = 1.0;
    static constexpr int maxIterations = 40;

private:
    friend class PedalBase<BigFuzz, BigFuzzChannel, bigFuzzOsOrder>;
    using Channel = BigFuzzChannel;

    void prepareFilters();
    void snap() noexcept;
    Channel restState() const noexcept;
    Channel restAt (double ver, double tn) const noexcept;
    bool isMoving() noexcept { return sustain.isSmoothing() || tone.isSmoothing() || volume.isSmoothing() || version.isSmoothing(); }
    void updateFilters (int baseSamples) noexcept;
    double tickOs (Channel& s, double x) noexcept;
    void setCircuit (double sus, double tn, double vol, double ver) noexcept;

    // Condutâncias da taxa sobreamostrada na posição atual dos knobs e da chave (ver `setCircuit`)
    struct Net
    {
        double gIn, rC1, G10, g14, g9, g13, g22;                  // entrada e Q4
        double kAA, kAC, kCC, rC4, rC5;                           // Sustain (C4 + pot + R23 + C5 + R19) como par de portas: coletor do Q4 e base do Q3
        double g20, g17, G12, G6, g18, g21;                       // Q3
        double gN, rC13;                                          // C13 + R12
        double g16, g15, G11, G7, g11, g10;                       // Q2
        double G9, G8, G3, gR8;                                   // capacitores do tone e o R8
        std::array<std::array<double, 3>, 3> mInv;                // tone: inversa da matriz dos nós T3, T2, T1
        std::array<double, 3> ta, tb;                             // tone: nós por volt no coletor do Q2 e na base do Q1
        double yc, ycb, ybc, yb;                                  // tone: o par de portas (corrente que sai do coletor do Q2, que entra na base do Q1)
        double g7, g3, g6, g4;                                    // Q1
        double gO, rC2, rPar;                                     // C2 + Volume + carga
    } net {};
    static constexpr double restSteps = 128.0;
    using RestTable = std::array<std::array<double, 14>, 257>;     // ponto de repouso ao longo da chave, a cada 1/128 de versão (0 = Triangle, 128 = Ram's Head, 256 = Russian)
    static const RestTable& restTable();                          // calculada uma vez por processo, compartilhada
    const RestTable* restX = nullptr;                             // = &restTable(), posto no prepare: a thread de áudio não passa pela guarda da estática
    Channel rest {};                                              // restAt (lastVersion, lastTone): o repouso atual (rebalanceamento e recuperação de NaN)
    juce::SmoothedValue<float> sustain { 0.5f }, tone { 0.5f }, volume { 0.5f }, version { 2.0f };
    float lastSustain = -1.0f, lastTone = -1.0f, lastVolume = -1.0f, lastVersion = -1.0f;
#ifdef TIMBREX_TESTING
    Probe probe;
#endif
};
