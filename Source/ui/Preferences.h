#pragma once

#include <juce_data_structures/juce_data_structures.h>

/** Preferências do usuário da interface (escala, primeira abertura, reduzir movimento).

    Arquivo próprio em ~/Library/Application Support/Timbrex.ui.settings (Windows e Linux: pasta equivalente do JUCE).
    Não é o Timbrex.settings do app standalone: o JUCE o reescreve inteiro, a partir de uma cópia lida na
    abertura, ao fechar a janela, e apagaria as chaves gravadas durante a sessão.

    Cada leitura e cada gravação abre o arquivo de novo (são raras): chaves que este código não conhece, gravadas
    por outro módulo no mesmo arquivo, são preservadas. Use `get`/`set` para chaves novas. */
namespace ui::Preferences
{
    inline constexpr float minScale = 0.75f, maxScale = 2.0f;

    /** Só para testes: outro arquivo no lugar do padrão (vazio = volta ao padrão). */
    void useFile (const juce::File&);
    juce::File getFile();

    juce::String get (const juce::String& key, const juce::String& fallback = {});
    void set (const juce::String& key, const juce::String& value);

    float getUiScale();                 // "uiScale": 0,75 a 2,0 (1,0 se ausente ou inválido)
    void setUiScale (float);
    bool isOnboardingDone();            // "onboardingDone"
    void setOnboardingDone (bool);
    bool getReducedMotion();            // "reducedMotion"
    void setReducedMotion (bool);
    bool getBlockOverload();            // "blockOverload": recusar edições acima de 100 % estimados (desligado por padrão, ADR-008)
    void setBlockOverload (bool);
    /** Consulta automática de versão nova, só no app (TBX-736): ligada de fábrica, no máximo uma por dia. */
    bool getUpdateChecks();
    void setUpdateChecks (bool);
    juce::int64 getLastUpdateCheck();          // ms; 0 = nunca
    void setLastUpdateCheck (juce::int64);
    /** A versão nova que a última consulta achou ("0.3.0"); vazio = nenhuma. */
    juce::String getUpdateFound();
    void setUpdateFound (const juce::String& version);
}
