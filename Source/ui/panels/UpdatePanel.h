#pragma once

#include "app/UpdateCheck.h"
#include "../Theme.h"

namespace ui
{

/** Consulta de versão nova (TBX-736): versão instalada, versão disponível, notas e a página no GitHub. Não baixa nada.
    Cobre o editor, mas só a caixa aparece, sob o botão Settings; clicar fora ou Escape fecha. */
class UpdatePanel final : public juce::Component
{
public:
    UpdatePanel();

    std::function<void()> onCheck, onClose;
    std::function<void (const juce::String& page)> onOpenPage;

    /** `anchor`: o botão Settings, nas coordenadas do editor. */
    void open (juce::Rectangle<int> anchor);
    void close();
    void setAnchor (juce::Rectangle<int>);   // a janela mudou de tamanho: só reposiciona
    void showChecking();
    void showResult (const update::Result&);

    juce::Rectangle<int> getBox() const { return box; }
    juce::String getMessage() const { return result ? result->message() : juce::String ("Checking for updates..."); }
    juce::String getNotes() const { return notes.getText(); }
    juce::Button& getPageButton() { return page; }
    juce::Button& getCheckButton() { return check; }
    juce::Button& getCloseButton() { return closeButton; }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void refresh();
    bool isAvailable() const { return result && result->state == update::Result::State::available; }
    juce::String latestText() const;

    std::optional<update::Result> result;   // vazio = consultando
    juce::Rectangle<int> anchorBox, box;
    juce::TextEditor notes;
    juce::TextButton page { "View on GitHub" }, check { "Check Again" }, closeButton { "Close" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UpdatePanel)
};

} // namespace ui
