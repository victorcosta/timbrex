#pragma once

#include "../Theme.h"

namespace ui
{

/** Medidor vertical de 10 px (DESIGN.md §4): pico e RMS (RMS mais opaco), cores por faixa de nível,
    marcas em 0, -6, -12, -24 e -48 dB, retenção de clip de 2 s (clique, Enter ou Espaço zeram).
    Só desenha: `setLevels` vem da thread da interface (timer de 30 fps), nunca da thread de áudio. */
class Meter final : public juce::Component
{
public:
    static constexpr float floorDb = -48.0f;
    static constexpr double clipHoldMs = 2000.0;
    static constexpr int padding = 3;   // folga em volta da barra de 10 px para o anel de foco

    /** `name` ("Entrada", "Saída") é o nome acessível. */
    explicit Meter (const juce::String& name);

    /** Níveis lineares (0..1+) do último intervalo. Calcula a queda pelo tempo real entre chamadas. */
    void setLevels (float peak, float rms);

    /** Mesma coisa com tempo explícito (testes). */
    void update (float peak, float rms, double dtSeconds, double nowMs);

    void resetClip() { clipUntilMs = 0.0; repaint(); }
    bool isClipHeld (double nowMs) const { return nowMs < clipUntilMs; }
    float getPeakDb() const { return peakDb; }
    float getRmsDb() const { return rmsDb; }

    /** -48..0 dB para 0..1 (fora disso, limitado). */
    static float dbToProportion (float db) { return juce::jlimit (0.0f, 1.0f, (db - floorDb) / -floorDb); }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { resetClip(); }
    bool keyPressed (const juce::KeyPress&) override;
    void focusGained (FocusChangeType) override;
    void focusLost (FocusChangeType) override;

private:
    static constexpr float fallDbPerSecond = 40.0f;   // queda suave

    float peakDb = -100.0f, rmsDb = -100.0f;
    double clipUntilMs = 0.0, lastUpdateMs = 0.0;
    bool focusVisible = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Meter)
};

} // namespace ui
