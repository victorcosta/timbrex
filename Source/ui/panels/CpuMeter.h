#pragma once

#include "../BlockStyle.h"

namespace ui
{

/** Carga do Timbrex em fração do prazo de cada callback (1 = 100 %), para a barra de status e o painel de detalhes (ADR-008). */
struct CpuReading
{
    double sampleRate = 0.0;             // <= 0: sem áudio
    float average = 0.0f, peak = 0.0f;   // medidos no último segundo
    budget::Check estimate;              // pico estimado da cadeia, contando os blocos desligados
    bool calibrating = false;            // algum bloco ligado ainda sem medida
    int misses = 0;                      // desde o último Reset
    bool fromDevice = false;             // misses: true = "Dropouts" do dispositivo; false = "Late blocks" do Timbrex
    bool plugin = false;

    bool isOn() const { return sampleRate > 0.0; }
    juce::String missesName() const { return fromDevice ? "Dropouts" : "Late blocks"; }
    /** "~78%", "~12%, calibrating…" */
    juce::String estimateText() const;
};

/** Total de falhas informadas pelo dispositivo de áudio. O contador dele zera ao reabrir e é outro em cada dispositivo; o total só zera
    no Reset. */
class DeviceMisses
{
public:
    int read (const juce::String& device, int count)
    {
        if (device != name || count < last)
            last = 0;
        name = device;
        total += count - last;
        last = count;
        return total;
    }
    void reset() { total = 0; }

private:
    juce::String name;
    int total = 0, last = 0;
};

/** Medidor da barra de status (docs/design/cpu-meter.html): barra com a média e um traço no pico, "CPU 12%" e, só quando importa, a
    calibração, a estimativa (a partir de 70 %) e a contagem de falhas (10 s depois de uma). Clique, Enter ou Espaço abrem o painel. */
class CpuMeter final : public juce::Button
{
public:
    CpuMeter();

    void set (const CpuReading&);
    int getPreferredWidth() const;
    juce::String getText() const;   // o que está escrito ao lado da barra
    bool keyPressed (const juce::KeyPress&) override;

    void paintButton (juce::Graphics&, bool isMouseOver, bool isButtonDown) override;
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }

    static constexpr int barWidth = 56, barHeight = 6, markHeight = 12;

private:
    struct Part { juce::String text; juce::Colour colour; };
    std::vector<Part> parts() const;

    CpuReading now;
    int lastMisses = 0;
    double missesUntil = 0.0;   // ms

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CpuMeter)
};

/** Painel que abre no medidor: cobre o editor, mas só a caixa aparece; clicar fora ou Escape fecha. */
class CpuPanel final : public juce::Component
{
public:
    CpuPanel();

    std::function<void()> onReset;   // zera só a contagem de falhas
    std::function<void()> onClose;

    /** `anchor`: o medidor, nas coordenadas do editor; a caixa fica logo acima. */
    void open (juce::Rectangle<int> anchor);
    void close();
    void setAnchor (juce::Rectangle<int>);   // a janela mudou de tamanho: só reposiciona
    void set (const CpuReading&);

    juce::Rectangle<int> getBox() const { return box; }
    juce::Button& getResetButton() { return reset; }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    struct Row { juce::String label, value; juce::Colour colour; };
    std::vector<Row> rows() const;
    juce::StringArray notes() const;
    juce::String title() const { return now.plugin ? "Timbrex CPU" : "CPU"; }

    CpuReading now;
    juce::Rectangle<int> anchorBox, box;
    int openHeight = 0;   // não encolhe enquanto aberto: o Reset não foge do ponteiro quando a sugestão some
    juce::TextButton reset { "Reset" };
    juce::String shownText;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CpuPanel)
};

} // namespace ui
