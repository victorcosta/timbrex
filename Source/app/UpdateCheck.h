#pragma once

#include <juce_events/juce_events.h>

#include <compare>
#include <functional>
#include <memory>
#include <optional>

/** Consulta de versão nova no GitHub Releases (TBX-736). Só avisa: não baixa nem instala. */
namespace update
{
    inline constexpr auto releasesPage = "https://github.com/victorcosta/timbrex/releases";
    inline constexpr auto latestRelease = "https://api.github.com/repos/victorcosta/timbrex/releases/latest";   // já ignora rascunhos e pré-releases

    struct Version
    {
        int major = 0, minor = 0, patch = 0;
        auto operator<=> (const Version&) const = default;   // por números: 0.10.0 é maior que 0.9.0

        juce::String toString() const { return juce::String (major) + "." + juce::String (minor) + "." + juce::String (patch); }
        /** "1.2.3" ou "v1.2.3"; vazio com qualquer outra coisa. */
        static std::optional<Version> parse (const juce::String&);
    };

    /** A versão deste app ou plugin. */
    Version installed();

    struct Result
    {
        enum class State { upToDate, available, noRelease, offline, limited, failed };
        State state = State::failed;
        Version latest;       // só em upToDate e available
        juce::String notes;   // texto simples, só em available

        /** O que dizer ao usuário. */
        juce::String message() const;
        /** A página da versão nova, ou a das releases. Montada aqui: nada do que a rede responde vira endereço. */
        juce::String page() const;
    };

    /** Interpreta a resposta. `status` 0 = não houve conexão. */
    Result read (int status, const juce::String& body, const Version& mine);

    /** Outro endereço no lugar do GitHub, para os testes. Vazio volta ao normal. */
    void useAddress (const juce::String&);

    /** A consulta automática: no máximo uma por dia (horas em ms). Um relógio que voltou no tempo não a trava. */
    bool isDue (juce::int64 now, juce::int64 last);

    /** Consulta numa thread própria. Destruir cancela, mesmo no meio da conexão. Thread da interface. */
    class Checker final : private juce::Thread,
                          private juce::AsyncUpdater,
                          private juce::Timer
    {
    public:
        explicit Checker (int timeoutMs = 10000);
        ~Checker() override;

        std::function<void (const Result&)> onResult;   // na thread da interface
        /** Uma de cada vez: não faz nada se já há uma em andamento. */
        void start();
        bool isBusy() const { return busy; }

    private:
        void run() override;
        void handleAsyncUpdate() override;
        void timerCallback() override;   // o prazo da consulta inteira

        const int timeout;
        std::unique_ptr<juce::WebInputStream> stream;   // criado e apagado com a thread parada; a interface chama cancel()
        Result result;                                  // escrito pela thread, lido depois do triggerAsyncUpdate
        bool busy = false;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Checker)
    };
}
