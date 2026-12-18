#include "ReverbEngines.h"

#include "SpringReverb.h"   // o pch.h dele faz `using namespace juce`: fica num arquivo só dele

namespace ReverbEngines
{
namespace
{
    // Spring: mola do BYOD. Base da audição: Size 0,5, Reflections 0,5, Spin 0,5, Damping 0,5, Chaos 0, sem Shake.
    // Mono (soma L e R); processa a metade da taxa em blocos de 2 ms.
    class SpringEngine final : public Engine
    {
    public:
        void prepare (double sampleRate) override
        {
            spring = std::make_unique<SpringReverb> (sampleRate);   // aloca
            spring->prepare ({ sampleRate, (juce::uint32) maxBlock, 1 });
            params.size = 0.5f;
            params.reflections = 0.5f;
            params.chaos = 0.0f;
            params.shake = false;
            set ({});
            clearPart (0);
        }

        void set (const Settings& s) noexcept override
        {
            params.decay = s.decay;
            // 0,3 -> 0,54 (a audição usou 0,5). Até 1,2 (o BYOD para em 1): corte em ~3 kHz, senão os agudos da mola mal mudam
            params.damping = 0.25f + 0.95f * s.damping;
            params.spin = s.spin;
            spring->setParams (params);
        }

        void process (const float* inL, const float* inR, float* outL, float* outR, int n) noexcept override
        {
            for (int i = 0; i < n; ++i)
                mono[i] = 0.5f * (inL[i] + inR[i]);
            float* channels[1] { mono };
            spring->processBlock (chowdsp::BufferView<float> (channels, 1, n));
            for (int i = 0; i < n; ++i)
                outL[i] = outR[i] = mono[i];
        }

        int clearParts() const noexcept override { return SpringReverb::resetParts; }
        void clearPart (int part) noexcept override { spring->resetStatePart (part); }

    private:
        std::unique_ptr<SpringReverb> spring;
        SpringReverb::Params params;
        float mono[maxBlock] {};
    };

}

std::unique_ptr<Engine> makeSpring() { return std::make_unique<SpringEngine>(); }
}
