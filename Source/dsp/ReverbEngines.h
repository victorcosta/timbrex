#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>

/** Motores dos reverbs de referência (ADR-007), atrás de uma interface comum. Uso interno: só o Reverb e a ferramenta
    de calibração (Tests/ReverbCalibration.cpp) incluem; os cabeçalhos de terceiros ficam no .cpp.

    Cada motor recebe as configurações da audição de 2026-12-17 como ponto de partida e mapeia os knobs (0 a 1) para os
    parâmetros dele. O Decay chega já em unidade do motor (`Settings::decay`): o Reverb converte RT60 -> parâmetro por
    tabela calibrada com impulso, porque nenhuma base entrega o RT60 pedido. */
namespace ReverbEngines
{
    enum class Kind { room, hall, plate, spring, cloud };

    struct Settings
    {
        float decay = 0.5f;       // parâmetro de decaimento do motor (Room e Hall: rt60 do Freeverb3; Plate: decay do
                                  // Dattorro; Spring: decay do BYOD; Cloud: LateLineDecay normalizado do CloudSeed)
        float damping = 0.3f;     // High Damp, 0 a 1
        float lowDamp = 0.5f;     // Low Damp, 0 a 1
        float mod = 0.0f;         // 0 = Normal, 1 = Mod (suavizado entre os dois)
        float spin = 0.5f;        // Spring: dispersão
        float diffusion = 0.8f;   // Cloud: difusão da cauda
    };

    class Engine
    {
    public:
        static constexpr int maxBlock = 64;   // amostras por chamada de process

        virtual ~Engine() = default;
        virtual void prepare (double sampleRate) = 0;   // aloca; deixa o motor limpo
        virtual void set (const Settings&) noexcept = 0;   // não aloca
        // Wet estéreo (a mola soma L e R e devolve o mesmo nos dois). n <= maxBlock; entrada e saída não se sobrepõem.
        virtual void process (const float* inL, const float* inR, float* outL, float* outR, int n) noexcept = 0;
        // Limpeza em partes de custo limitado (o CloudSeed tem ~16 MB a 48 kHz): chamar clearPart (0 .. clearParts() - 1).
        virtual int clearParts() const noexcept { return 1; }
        virtual void clearPart (int part) noexcept = 0;
    };

    std::unique_ptr<Engine> make (Kind kind);

    // Fábricas em arquivos separados: os cabeçalhos do Freeverb3 definem macros (isfinite, M_PI...) que quebram o que vem
    // depois deles, e o pch.h da mola faz `using namespace juce`. Use make().
    std::unique_ptr<Engine> makeRoom();
    std::unique_ptr<Engine> makeHall();
    std::unique_ptr<Engine> makeSpring();

    /** Interpolação geométrica entre dois valores positivos (frequências, tempos): t = 0 -> a, t = 1 -> b. */
    inline float geo (float a, float b, float t) noexcept { return a * std::pow (b / a, t); }

    /** Ponto da curva medida do motor: parâmetro de decaimento -> RT60 dos médios (s). */
    struct DecayPoint { float native, rt60; };

    /** Parâmetro do motor que dá o RT60 pedido: interpolação em log(RT60) entre pontos medidos (RT60 crescente),
        extrapolando pelos dois pontos das pontas. */
    inline float nativeDecay (const DecayPoint* points, int count, float rt60) noexcept
    {
        int i = 1;
        while (i < count - 1 && points[i].rt60 < rt60)
            ++i;
        const auto& a = points[i - 1];
        const auto& b = points[i];
        const float t = (std::log (rt60) - std::log (a.rt60)) / (std::log (b.rt60) - std::log (a.rt60));
        return a.native + t * (b.native - a.native);
    }
}
