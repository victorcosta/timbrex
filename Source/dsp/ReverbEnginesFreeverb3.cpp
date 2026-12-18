#include "ReverbEngines.h"

// Só o Freeverb3 neste arquivo: os cabeçalhos dele definem macros (isfinite, M_PI...) que quebram o que vem depois.
#include "freeverb/earlyref.hpp"
#include "freeverb/efilter.hpp"
#include "freeverb/progenitor2.hpp"
#include "freeverb/zrev2.hpp"

namespace ReverbEngines
{
namespace
{
    // Primeiras reflexões do Dragonfly (Freeverb3 earlyref), iguais nas duas salas.
    void setupEarly (fv3::earlyref_f& early, double sr)
    {
        early.loadPresetReflection (FV3_EARLYREF_PRESET_1);
        early.setMuteOnChange (false);
        early.setdryr (0);
        early.setwet (0);   // 0 dB
        early.setLRDelay (0.3f);
        early.setLRCrossApFreq (750, 4);
        early.setDiffusionApFreq (150, 4);
        early.setSampleRate ((float) sr);
    }

    void setupLate (fv3::revbase_f& late, double sr)
    {
        late.setMuteOnChange (false);
        late.setwet (0);
        late.setdryr (0);
        late.setwidth (1.0f);
        late.setSampleRate ((float) sr);
    }

    // Níveis da cadeia do Dragonfly (Early Level 10%, Early Send 20%, Late Level 20%); o Reverb normaliza o total.
    constexpr float earlyLevel = 0.1f, earlySend = 0.2f, lateLevel = 0.2f;

    //==============================================================================================================
    // Room: Dragonfly Room (Freeverb3 progenitor2 + earlyref). Base da audição: Size 15 m, Diffuse 80%, Spin 0,4 Hz,
    // Wander 30%, In High Cut 16 kHz, Early Damp 8 kHz, Late Damp 7 kHz, In Low Cut 80 Hz.
    class RoomEngine final : public Engine
    {
    public:
        void prepare (double sampleRate) override
        {
            sr = sampleRate;
            setupEarly (early, sr);
            setupLate (late, sr);
            early.setRSFactor (1.5f);   // Size 15 (aloca: fixo aqui)
            late.setRSFactor (1.5f);
            early.setwidth (100.0f / 120.0f);
            late.setPreDelay (0.1f);    // o pré-delay é do Reverb; o Dragonfly não aceita menos de 0,1 ms
            late.setidiffusion1 (80.0f / 120.0f);
            late.setodiffusion1 (80.0f / 120.0f);
            late.setbassboost (0);
            late.setdamp2 (600);
            early.setoutputlpf (8000);
            for (auto& f : lpf)
                f.setLPF_BW (std::min (16000.0f, maxHz()), (float) sr);
            set ({});
            clearPart (0);
        }

        void set (const Settings& s) noexcept override
        {
            late.setrt60 (s.decay);
            const float damp = std::min (geo (16000.0f, 2000.0f, s.damping), maxHz());   // 0,3 -> 8,5 kHz (a audição usou 7 kHz)
            late.setdamp (damp);
            late.setoutputdamp (damp);
            const float lowCut = geo (20.0f, 400.0f, s.lowDamp);     // 0,5 -> 89 Hz (a audição usou 80 Hz)
            for (auto& f : hpf)
                f.setHPF_BW (lowCut, (float) sr);
            const float spin = 0.4f + 0.8f * s.mod, wander = 30.0f + 10.0f * s.mod;
            late.setspin (spin);
            late.setspin2 (std::sqrt (100.0f - (10.0f - spin) * (10.0f - spin)) / 2.0f);
            late.setwander (wander / 200.0f + 0.1f);
            late.setwander2 (wander / 200.0f + 0.1f);
        }

        void process (const float* inL, const float* inR, float* outL, float* outR, int n) noexcept override
        {
            for (int i = 0; i < n; ++i)
            {
                fin[0][i] = lpf[0].process (hpf[0].process (inL[i]));
                fin[1][i] = lpf[1].process (hpf[1].process (inR[i]));
            }
            early.processreplace (fin[0], fin[1], eo[0], eo[1], n);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i)
                    li[c][i] = earlySend * eo[c][i] + fin[c][i];
            late.processreplace (li[0], li[1], lo[0], lo[1], n);
            for (int i = 0; i < n; ++i)
            {
                outL[i] = earlyLevel * eo[0][i] + lateLevel * lo[0][i];
                outR[i] = earlyLevel * eo[1][i] + lateLevel * lo[1][i];
            }
        }

        int clearParts() const noexcept override { return 2; }   // reflexões e cauda separadas: ~150 a 270 us juntas
        void clearPart (int part) noexcept override
        {
            if (part == 0)
            {
                early.mute();
                for (auto* f : { &hpf[0], &hpf[1], &lpf[0], &lpf[1] })
                    f->mute();
            }
            else
                late.mute();
        }

    private:
        float maxHz() const noexcept { return 0.45f * (float) sr; }   // a 22,05 kHz, 16 kHz passaria de Nyquist

        double sr = 48000.0;
        fv3::earlyref_f early;
        fv3::progenitor2_f late;
        fv3::iir_1st_f hpf[2], lpf[2];
        float fin[2][maxBlock] {}, eo[2][maxBlock] {}, li[2][maxBlock] {}, lo[2][maxBlock] {};
    };

    //==============================================================================================================
    // Hall: Dragonfly Hall (Freeverb3 zrev2 + earlyref). Base da audição: Size 30 m, Diffuse 90%, Low Cut 80 Hz,
    // Low Cross 500 Hz x 0,8, High Cut 9 kHz, High Cross 5,5 kHz x 0,6, Spin 2,9 Hz, Wander 15 ms, Modulation 15%.
    class HallEngine final : public Engine
    {
    public:
        void prepare (double sampleRate) override
        {
            setupEarly (early, sampleRate);
            setupLate (late, sampleRate);
            early.setRSFactor (3.0f);         // Size 30 (aloca: fixo aqui)
            late.setRSFactor (30.0f / 80.0f);
            early.setwidth (1.0f);
            late.setPreDelay (0.1f);
            late.setidiffusion1 (90.0f / 140.0f);
            late.setapfeedback (90.0f / 140.0f);
            early.setoutputhpf (80);
            late.setoutputhpf (80);
            late.setxover_low (500);
            early.setoutputlpf (9000);
            late.setoutputlpf (9000);
            late.setxover_high (5500);
            late.setwander (15);              // realoca: fixo aqui (o Mod mexe só no spin e na modulação)
            set ({});
            clearPart (0);
        }

        void set (const Settings& s) noexcept override
        {
            late.setrt60 (s.decay);
            late.setrt60_factor_low (geo (1.3f, 0.5f, s.lowDamp));    // 0,5 -> 0,81 (a audição usou 0,8)
            late.setrt60_factor_high (geo (1.0f, 0.2f, s.damping));   // 0,3 -> 0,62 (a audição usou 0,6)
            // Mod: o Normal (o da audição) já modula; o Mod soma o que dá sem desafinar. Medido num seno de 1 kHz (janela de
            // 10,9 s): ~94% da energia a +-10 cents (com 2x isto, 74%)
            late.setspin (2.9f + 0.45f * s.mod);
            const float m = 0.15f + 0.15f * s.mod;
            late.setspinfactor (m);
            late.setlfofactor (m);
        }

        void process (const float* inL, const float* inR, float* outL, float* outR, int n) noexcept override
        {
            for (int i = 0; i < n; ++i)
            {
                in[0][i] = inL[i];
                in[1][i] = inR[i];
            }
            early.processreplace (in[0], in[1], eo[0], eo[1], n);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i)
                    li[c][i] = earlySend * eo[c][i] + in[c][i];
            late.processreplace (li[0], li[1], lo[0], lo[1], n);
            for (int i = 0; i < n; ++i)
            {
                outL[i] = earlyLevel * eo[0][i] + lateLevel * lo[0][i];
                outR[i] = earlyLevel * eo[1][i] + lateLevel * lo[1][i];
            }
        }

        int clearParts() const noexcept override { return 2; }
        void clearPart (int part) noexcept override
        {
            if (part == 0)
                early.mute();
            else
                late.mute();
        }

    private:
        fv3::earlyref_f early;
        fv3::zrev2_f late;
        float in[2][maxBlock] {}, eo[2][maxBlock] {}, li[2][maxBlock] {}, lo[2][maxBlock] {};
    };

}

std::unique_ptr<Engine> makeRoom() { return std::make_unique<RoomEngine>(); }
std::unique_ptr<Engine> makeHall() { return std::make_unique<HallEngine>(); }
}
