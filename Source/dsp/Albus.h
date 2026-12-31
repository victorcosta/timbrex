#pragma once

#include "PedalBase.h"
#include "TubeCircuit.h"

/** Ordem do oversampling a 44,1 e 48 kHz (2 = 4x), como no Dreamer; medida em Tests/AmpTests.cpp. */
inline constexpr int albusOsOrder = 2;

/** O estado de um canal: ver DreamerChannel. */
struct AlbusChannel
{
    std::array<double, 16> x1 {};   // pré limpo: os dois triodos, equalização e Volume
    std::array<double, 10> x2 {};   // os dois triodos do overdrive
    std::array<double, 17> x3 {};   // Master, inversor, Presence, potência, transformador e alto-falante
    std::array<double, 4> p1 {}, q1 {}, p2 {}, q2 {};
    std::array<double, 8> p3 {}, q3 {};
    std::array<double, 2> vs {}, is {};                        // telas: tensão e corrente de cada par
    double va = 0.0, vb = 0.0, vc = 0.0, vd = 0.0, ve = 0.0;   // fonte: placas da potência, telas, inversor, overdrive, pré limpo
    double iChoke = 0.0;
    double resting = 1.0;           // 1 = o canal overdrive está parado, e x2 e p2 não são calculados
};

/** Albus: o Dumble Overdrive Special no 124 na versão de 1988 (TBX-713, ADR-013), da entrada Normal ao alto-falante.

    É engenharia reversa: não há folha de fábrica. Os valores são os originais do no 124, sem as mudanças de 2025 que a folha publicada traz. Fontes e aproximações em Tests/spice/amps.py.

    entrada (33 k) -> 7025 -> equalização (Treble 250 k, Middle 250 k A, Bass 500 k A; Voice, Deep) -> Volume 1 M A (Bright) -> 7025 com realimentação local de 40 M
      -> [canal overdrive: divisor fixo -> 7025 -> Overdrive 250 k -> 7025 -> Ratio 100 k] -> Master 1 M A -> inversor 7025 -> 4x 6L6GC com bias fixo -> transformador 2000:4
      -> dois alto-falantes de 8 ohm em paralelo, com realimentação (4,7 k / 390) e o Presence dentro dela. Fonte de diodos, com choke; ela cede com o sinal forte.

    Modelo: três redes ligadas pelas grades (TubeCircuit.h). Cada par de 6L6 em paralelo é uma válvula com o dobro da corrente. Com o canal overdrive desligado, o amp aterra a entrada
    dele: as válvulas ficam em repouso, e aqui a rede nem é calculada.
    Entre as redes, só a carga de uma na outra é aproximada: o Master vê o inversor como uma resistência fixa ao carregar o canal que soa.
    1,0 na entrada = 1 V de pico. O Output é do Timbrex e fica no bloco. */
class Albus : public PedalBase<Albus, AlbusChannel, albusOsOrder>
{
public:
    void setVolume (float v) noexcept    { set (volume, v); }
    void setTreble (float v) noexcept    { set (treble, v); }
    void setMiddle (float v) noexcept    { set (middle, v); }
    void setBass (float v) noexcept      { set (bass, v); }
    void setOverdrive (float v) noexcept { set (overdrive, v); }   // o "Level" da folha: ganho entre os dois triodos do overdrive
    void setRatio (float v) noexcept     { set (ratio, v); }       // o nível do canal overdrive
    void setMaster (float v) noexcept    { set (master, v); }
    void setPresence (float v) noexcept  { set (presence, v); }

    /** A chave Rock/Jazz do original; no centro ela solta o Bass e a ponta de baixo do Treble, e é o PAB (preamp boost). Trocar move os contatos aos poucos, em 50 ms. */
    enum class Voice { rock, jazz, pab };
    void setVoice (Voice v) noexcept     { set (rock, v == Voice::rock ? 1.0f : 0.0f); set (jazz, v == Voice::jazz ? 1.0f : 0.0f); }
    void setDeep (bool on) noexcept      { set (deep, on ? 1.0f : 0.0f); }
    void setBright (bool on) noexcept    { set (bright, on ? 1.0f : 0.0f); }
    void setOverdriveOn (bool on) noexcept { set (channel, on ? 1.0f : 0.0f); }

    static constexpr double voltsPerUnit = 40.0;   // o mesmo do Dreamer e do Vocare: o maior pico do alto-falante não corta

    /** As tensões de repouso, com os nomes de Tests/spice/amps.py, para os testes. */
    struct Bias { double va, vb, vc, vd, ve, p1, k1, p2, p3, k3, p4, p5, p6, k5; };
    static Bias bias();

#ifdef TIMBREX_TESTING
    enum Node { afterVolume, cleanOut, inverterInput, powerGrid, speaker };
    /** O circuito direto na taxa sobreamostrada, sem os filtros do oversampling, do repouso: para comparar com o ngspice. Depois do prepare. */
    void runCircuit (const double* in, double* out, int n, Node node = speaker, double* supply = nullptr) noexcept;
    double getCircuitRate() const noexcept { return osRate; }
    bool poisonNext = false;
#endif

private:
    friend class PedalBase<Albus, AlbusChannel, albusOsOrder>;
    using Channel = AlbusChannel;
    using Smoothed = juce::SmoothedValue<float>;

    static void set (Smoothed& s, float v) noexcept { s.setTargetValue (juce::jlimit (0.0f, 1.0f, v)); }
    std::array<Smoothed*, 13> knobs() noexcept
    {
        return { &volume, &treble, &middle, &bass, &rock, &jazz, &deep, &bright, &overdrive, &ratio, &master, &presence, &channel };
    }

    /** O circuito roda perto de 192 kHz em qualquer host, como no Dreamer. */
    int orderFor (double rate) const noexcept { return rate > 150.0e3 ? 0 : rate > 70.0e3 ? 1 : albusOsOrder; }
    void prepareFilters();
    void snap() noexcept;
    Channel restState() const noexcept { return rest; }
    bool isMoving() noexcept { for (auto* k : knobs()) if (k->isSmoothing()) return true; return false; }
    void updateFilters (int baseSamples) noexcept;
    double tickOs (Channel&, double x) noexcept;
    void setKnobs() noexcept;

    tube::Matrices<4, 16, 2, 4> net1;
    tube::Matrices<4, 10, 2, 3> net2;
    tube::Matrices<10, 17, 5, 4> net3Open;   // com o Presence e o Master como as duas últimas portas
    tube::Matrices<9, 17, 5, 4> net3Master;  // com o Master fechado
    tube::Matrices<8, 17, 5, 4> net3;
    Channel rest {};
    std::array<double, 10> restSlope {};   // quanto x2 em repouso anda por volt da fonte
    Smoothed volume { 0.5f }, treble { 0.5f }, middle { 0.5f }, bass { 0.5f }, rock { 1.0f }, jazz { 0.0f }, deep { 0.0f }, bright { 0.0f },
             overdrive { 0.5f }, ratio { 0.5f }, master { 0.5f }, presence { 0.5f }, channel { 0.0f };
    std::array<double, 13> last {};
    int sinceKnobs = 0;
    double driven = 0.0, masterDrive = 1.0;   // quanto do canal overdrive soa; a corrente do Master por volt
#ifdef TIMBREX_TESTING
    std::array<double, 5> probe {};
#endif
};
