#pragma once

#include "PresetFormat.h"

#include <juce_core/juce_core.h>

/**
    Pasta de biblioteca (preferência "libraryFolder", em `ui::Preferences`) e caminhos de arquivo dos presets (ADR-005 §8).
    Sem estado: cada chamada lê a preferência (raras, e o host chama de qualquer thread). O TBX-306 acrescenta o índice
    da biblioteca por cima; a API de pasta fica.
*/
class PresetManager
{
public:
    /** ~/Documents/Timbrex/Biblioteca */
    static juce::File defaultLibraryFolder();

    juce::File getLibraryFolder() const;
    void setLibraryFolder (const juce::File&);

    /** Referência para gravar: `library` só quando o arquivo está dentro da biblioteca; `absolute` sempre. */
    preset::FileRef makeRef (const juce::File&) const;
    /** Com a pasta de biblioteca já lida (uma leitura só, fora de travas). */
    preset::FileRef makeRef (const juce::File&, const juce::File& library) const;

    /** Procura na biblioteca, depois no caminho absoluto, depois na pasta do preset. File() se não achar. */
    juce::File resolve (const preset::FileRef&, const juce::File& presetFolder) const;

    /** Caminho que a referência aponta (para mostrar "arquivo não encontrado: nome"), exista ou não. */
    juce::File referencedFile (const preset::FileRef&) const;
};
