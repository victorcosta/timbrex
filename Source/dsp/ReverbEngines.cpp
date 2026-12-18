#include "ReverbEngines.h"

#include "Plateau/Dattorro.hpp"
#include "DSP/ReverbController.h"

#include <cmath>

namespace ReverbEngines
{
namespace
{
    //==============================================================================================================
    // Plate: Dattorro do Plateau. Base da audição: Size 1, Diffusion 10, In Low 20 Hz, In High 12 kHz, tanque com corte
    // de graves em 250 Hz e de agudos em 6 kHz, Mod Depth 1, Mod Speed 1, Mod Shape 0,5.
    class PlateEngine final : public Engine
    {
    public:
        void prepare (double sampleRate) override
        {
            plate = std::make_unique<Dattorro> (sampleRate, 16.0, 1.0);   // aloca
            plate->setSampleRate (sampleRate);
            plate->setTimeScale (1.0);
            plate->setPreDelay (0.0);   // o pré-delay é do Reverb
            plate->setInputFilterLowCutoffPitch (pitch (20.0));
            maxHz = 0.45 * sampleRate;   // a 22,05 kHz, 12 kHz passaria de Nyquist
            plate->setInputFilterHighCutoffPitch (pitch (std::min (12000.0, maxHz)));
            plate->enableInputDiffusion (true);
            plate->setTankDiffusion (10.0);
            plate->setTankModShape (0.5);
            set ({});
            clearPart (0);
        }

        void set (const Settings& s) noexcept override
        {
            plate->setDecay (s.decay);
            plate->setTankFilterLowCutFrequency (pitch (geo (50.0f, 1250.0f, s.lowDamp)));     // 0,5 -> 250 Hz
            plate->setTankFilterHighCutFrequency (pitch (std::min ((double) geo (11000.0f, 1500.0f, s.damping), maxHz))); // 0,3 -> 6,1 kHz
            plate->setTankModDepth (1.0 + 2.0 * s.mod);
            plate->setTankModSpeed (1.0 + 0.5 * s.mod);
        }

        void process (const float* inL, const float* inR, float* outL, float* outR, int n) noexcept override
        {
            for (int i = 0; i < n; ++i)
            {
                plate->process (inL[i], inR[i]);
                outL[i] = (float) plate->getLeftOutput();
                outR[i] = (float) plate->getRightOutput();
            }
        }

        void clearPart (int) noexcept override { plate->clear(); }

    private:
        static double pitch (double hz) noexcept { return std::log2 (hz / 440.0) + 5.0; }   // frequência na escala do Plateau
        std::unique_ptr<Dattorro> plate;
        double maxHz = 20000.0;
    };

    //==============================================================================================================
    // Cloud: CloudSeedCore. Base da audição: programa DarkPlate com 12 linhas de 120 ms, difusão inicial (6 estágios,
    // 35 ms) e tardia (4 estágios, 30 ms), prateleiras de -3 dB em 250 Hz e 3,5 kHz, corte de graves em 120 Hz, sem multitap.
    class CloudEngine final : public Engine
    {
    public:
        void prepare (double sampleRate) override
        {
            using namespace Cloudseed;
            cloud = std::make_unique<ReverbController> ((int) std::lround (sampleRate));   // aloca
            // Todos os parâmetros são definidos: os que nunca recebem valor ficam em 0 já escalado (ThirdParty/cloudseed/PATCHES.md).
            for (int p = 0; p < Parameter::COUNT; ++p)
                cloud->SetParameter (p, darkPlate[p]);
            const struct { int id; double value; } scaled[] {
                { Parameter::Interpolation, 1 }, { Parameter::InputMix, 0 }, { Parameter::EqCrossSeed, 0 }, { Parameter::DryOut, -30 },
                { Parameter::LowCutEnabled, 1 }, { Parameter::LowCut, 120 }, { Parameter::HighCutEnabled, 0 },
                { Parameter::TapEnabled, 0 }, { Parameter::TapPredelay, 0 },
                { Parameter::EarlyDiffuseEnabled, 1 }, { Parameter::EarlyDiffuseCount, 6 }, { Parameter::EarlyDiffuseDelay, 35 },
                { Parameter::EarlyDiffuseModAmount, 0.3 }, { Parameter::EarlyDiffuseModRate, 0.3 }, { Parameter::EarlyOut, -15 },
                { Parameter::LateMode, 1 }, { Parameter::LateLineCount, 12 }, { Parameter::LateDiffuseEnabled, 1 },
                { Parameter::LateDiffuseCount, 4 }, { Parameter::LateDiffuseDelay, 30 }, { Parameter::LateDiffuseModRate, 0.3 },
                { Parameter::LateLineSize, 120 }, { Parameter::LateLineModRate, 0.4 }, { Parameter::LateOut, -7.1 },
                { Parameter::EqLowShelfEnabled, 1 }, { Parameter::EqLowFreq, 250 }, { Parameter::EqHighShelfEnabled, 1 },
                { Parameter::EqHighFreq, 3500 }, { Parameter::EqLowpassEnabled, 0 },
            };
            for (auto& s : scaled)
                cloud->SetParameter (s.id, normalised (s.id, s.value));
            last.decay = last.damping = last.lowDamp = last.mod = last.diffusion = -1.0f;   // força o primeiro set
            set ({});
            cloud->ClearBuffers();
        }

        void set (const Settings& s) noexcept override
        {
            using namespace Cloudseed;
            // Só o que mudou: Decay e Mod recalculam as 12 linhas (UpdateLines). Comparação exata de propósito (detecta
            // mudança, não proximidade); not_equal_to evita o aviso -Wfloat-equal.
            const std::not_equal_to<float> changed;
            auto apply = [this, changed] (int id, float& old, float now, double value)
            {
                if (changed (now, old))
                {
                    cloud->SetParameter (id, value);
                    old = now;
                }
            };
            apply (Parameter::LateLineDecay, last.decay, s.decay, s.decay);
            apply (Parameter::EqLowGain, last.lowDamp, s.lowDamp, (20.0 - 12.0 * s.lowDamp * s.lowDamp) / 20.0);   // 0,5 -> -3 dB
            apply (Parameter::EqHighGain, last.damping, s.damping, (20.0 - 10.0 * s.damping) / 20.0);             // 0,3 -> -3 dB
            if (changed (s.mod, last.mod))
            {   // quantidade em ms / 2,5 (escala linear do CloudSeed). O Normal (o da audição) já modula: 87% da energia
                // de um seno fica a +-10 cents; o Mod vai a ~60%, como um chorus, sem mudar a altura média.
                cloud->SetParameter (Parameter::LateLineModAmount, (0.8 + 0.6 * s.mod) / 2.5);
                cloud->SetParameter (Parameter::LateDiffuseModAmount, (0.4 + 0.3 * s.mod) / 2.5);
                last.mod = s.mod;
            }
            if (changed (s.diffusion, last.diffusion))
            {   // realimentação dos difusores (escala linear): 0,8 -> 0,78 na cauda (a audição usou 0,8)
                const double feedback = 0.3 + 0.6 * s.diffusion;
                cloud->SetParameter (Parameter::LateDiffuseFeedback, feedback);
                cloud->SetParameter (Parameter::EarlyDiffuseFeedback, feedback - 0.05);
                last.diffusion = s.diffusion;
            }
        }

        void process (const float* inL, const float* inR, float* outL, float* outR, int n) noexcept override
        {
            cloud->Process (const_cast<float*> (inL), const_cast<float*> (inR), outL, outR, n);   // não escreve na entrada
        }

        int clearParts() const noexcept override { return Cloudseed::ReverbController::ClearPartCount; }
        void clearPart (int part) noexcept override { cloud->ClearBuffersPart (part); }

    private:
        // Valor normalizado (0 a 1) que o ScaleParam do CloudSeed leva ao valor pedido. Bisseção; só no prepare.
        static double normalised (int id, double target)
        {
            double lo = 0.0, hi = 1.0;
            if (Cloudseed::ScaleParam (hi, id) <= target)
                return hi;
            if (Cloudseed::ScaleParam (lo, id) >= target)
                return lo;
            for (int i = 0; i < 50; ++i)
            {
                const double mid = 0.5 * (lo + hi);
                (Cloudseed::ScaleParam (mid, id) < target ? lo : hi) = mid;
            }
            return hi;   // hi: nos parâmetros inteiros (contagens) o truncamento não cai para o valor de baixo
        }

        // Programa DarkPlate do CloudSeedCore (Programs.h, MIT), na ordem de Cloudseed::Parameter.
        static constexpr double darkPlate[Cloudseed::Parameter::COUNT] {
            1.0, 1.0, 0.0, 0.2347, 0.64, 0.2933, 0.8706, 0.0, 0.6614, 0.0, 0.196, 1.0, 0.0, 0.9867, 0.0,
            0.296, 0.3067, 0.1439, 0.7707, 0.2467, 1.0, 1.0, 1.0, 0.488, 0.4694, 0.272, 0.24, 0.1468, 0.6346, 0.2293,
            0.8507, 0.1667, 0.0, 1.0, 0.0, 0.388, 0.5134, 0.976, 0.556, 0.768, 0.0, 0.334, 0.185, 0.2181, 0.3653
        };

        std::unique_ptr<Cloudseed::ReverbController> cloud;
        Settings last;
    };
}

std::unique_ptr<Engine> make (Kind kind)
{
    switch (kind)
    {
        case Kind::room:   return makeRoom();
        case Kind::hall:   return makeHall();
        case Kind::plate:  return std::make_unique<PlateEngine>();
        case Kind::spring: return makeSpring();
        case Kind::cloud:  return std::make_unique<CloudEngine>();
    }
    return nullptr;
}
}
