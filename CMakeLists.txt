cmake_minimum_required(VERSION 3.24)   # o Signalsmith Stretch (TBX-409) pede 3.24

project(Timbrex VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(APPLE)
    # Universal binary (Apple Silicon + Intel). Remova x86_64 para compilar mais rápido.
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
endif()

include(FetchContent)

# ---------------------------------------------------------------------------
# Dependências
# ---------------------------------------------------------------------------
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.15
    GIT_SHALLOW    ON
)

FetchContent_Declare(
    NeuralAmpModelerCore
    GIT_REPOSITORY https://github.com/sdatkinson/NeuralAmpModelerCore.git
    GIT_TAG        v0.6.2
    GIT_SHALLOW    ON
    GIT_SUBMODULES Dependencies/eigen
)

# Pitch shift (TBX-409, ADR-006). MIT, só cabeçalhos; o Stretch usa as FFTs do signalsmith-linear
# (no macOS, a do Accelerate, que é do sistema). O nome "signalsmith-linear" é o mesmo que o Stretch declara:
# a primeira declaração vale, então a tag fica fixada aqui.
FetchContent_Declare(
    signalsmith-linear
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/linear.git
    GIT_TAG        0.6.4
    GIT_SHALLOW    ON
)
FetchContent_Declare(
    SignalsmithStretch
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/signalsmith-stretch.git
    GIT_TAG        1.4.0
    GIT_SHALLOW    ON
)

FetchContent_MakeAvailable(JUCE SignalsmithStretch)

# SYSTEM (CMake 3.25+; antes é ignorado): esconde os avisos de compilação do código de terceiros
set_target_properties(signalsmith-stretch signalsmith-linear PROPERTIES SYSTEM TRUE)
# O MSVC precisa de /bigobj para os templates do Stretch (o CMake dele só põe a flag no próprio diretório)
if(MSVC)
    set_source_files_properties(Source/dsp/PitchShifter.cpp PROPERTIES COMPILE_OPTIONS /bigobj)
endif()

# ---------------------------------------------------------------------------
# Reverbs de referência (TBX-415, ADR-007). Licenças e mudanças em ThirdParty/*/PATCHES.md.
# ---------------------------------------------------------------------------
# Spring: chowdsp_utils (GPL-3 e BSD-3 por módulo), sem mudanças. Tarball do commit fixo (o repositório é grande).
FetchContent_Declare(
    chowdsp_utils
    URL      https://github.com/Chowdhury-DSP/chowdsp_utils/archive/34db5bd24adace1771c0e734ced13dc5624295ff.tar.gz
    URL_HASH SHA256=456f0b171eb58472f850195fd0148cd340fce0ea8c6d432ef66824a7f031b013
)
set(JUCE_MODULES_DIR "${juce_SOURCE_DIR}/modules")   # o chowdsp_utils registra os módulos dele como módulos JUCE
FetchContent_MakeAvailable(chowdsp_utils)
# SYSTEM: os módulos são compilados dentro dos nossos alvos; esconde os avisos dos cabeçalhos deles
set_target_properties(chowdsp_core chowdsp_data_structures chowdsp_simd chowdsp_math chowdsp_dsp_data_structures
                      chowdsp_filters chowdsp_dsp_utils chowdsp_buffers PROPERTIES SYSTEM TRUE)

# Room e Hall (Freeverb3, via Dragonfly), Plate (Dattorro do Plateau) e Cloud (CloudSeedCore): C++ puro, compilado uma vez.
file(GLOB TIMBREX_FV3_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/freeverb3/freeverb/*.cpp")
add_library(timbrex_reverbs STATIC
    ${TIMBREX_FV3_SOURCES}
    ThirdParty/valley/Plateau/Dattorro.cpp
    ThirdParty/valley/dsp/filters/OnePoleFilters.cpp
    ThirdParty/cloudseed/Parameters.cpp
    ThirdParty/cloudseed/DSP/Biquad.cpp
    ThirdParty/cloudseed/DSP/RandomBuffer.cpp
)
# SYSTEM: esconde os avisos de compilação do código de terceiros
target_include_directories(timbrex_reverbs SYSTEM PUBLIC
    ThirdParty/freeverb3
    ThirdParty/valley
    ThirdParty/cloudseed
    ThirdParty/byod-spring
)
target_compile_definitions(timbrex_reverbs PUBLIC LIBFV3_FLOAT $<$<CXX_COMPILER_ID:MSVC>:_USE_MATH_DEFINES>)
set_target_properties(timbrex_reverbs PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(timbrex_reverbs PRIVATE /w)
else()
    target_compile_options(timbrex_reverbs PRIVATE -w)
endif()

# A mola usa JUCE e os módulos do chowdsp, que são compilados por alvo: entra direto em cada alvo que tem o reverb.
set(TIMBREX_REVERB_SOURCES
    Source/dsp/Reverb.cpp
    Source/dsp/ReverbEngines.cpp
    Source/dsp/ReverbEnginesFreeverb3.cpp
    Source/dsp/ReverbEngineSpring.cpp
    ThirdParty/byod-spring/SpringReverb.cpp
)
# juce_audio_processors: o chowdsp_dsp_utils usa quando o módulo está disponível
set(TIMBREX_REVERB_LIBS timbrex_reverbs chowdsp::chowdsp_dsp_utils chowdsp::chowdsp_buffers juce::juce_audio_processors)
set_source_files_properties(ThirdParty/byod-spring/SpringReverb.cpp PROPERTIES
    COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w>")

# O CMakeLists do NAM Core só compila as ferramentas de linha de comando,
# então baixamos o código e montamos a biblioteca aqui.
FetchContent_GetProperties(NeuralAmpModelerCore)
if(NOT neuralampmodelercore_POPULATED)
    FetchContent_Populate(NeuralAmpModelerCore)
endif()

set(NAM_DIR ${neuralampmodelercore_SOURCE_DIR})
file(GLOB NAM_SOURCES_TOP CONFIGURE_DEPENDS "${NAM_DIR}/NAM/*.cpp")
file(GLOB NAM_SOURCES_SUB CONFIGURE_DEPENDS "${NAM_DIR}/NAM/*/*.cpp")

# OBJECT (e não STATIC): o NAM registra as arquiteturas (WaveNet, LSTM, A2...) em
# inicializadores estáticos. Numa biblioteca estática o linker descarta esses
# objetos e nenhuma captura carrega ("No config parser registered").
add_library(nam_core OBJECT ${NAM_SOURCES_TOP} ${NAM_SOURCES_SUB})
# SYSTEM: esconde os avisos de compilação do código de terceiros (NAM, Eigen, json.hpp)
target_include_directories(nam_core SYSTEM PUBLIC
    ${NAM_DIR}
    ${NAM_DIR}/NAM
    ${NAM_DIR}/Dependencies/eigen
    ${NAM_DIR}/Dependencies/nlohmann
)
target_compile_definitions(nam_core PUBLIC NAM_SAMPLE_FLOAT NAM_ENABLE_A2_FAST)
set_target_properties(nam_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_definitions(nam_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(nam_core PRIVATE $<$<CONFIG:Release>:/O2>)
else()
    target_compile_options(nam_core PRIVATE $<$<CONFIG:Release>:-O3>)
endif()

# ---------------------------------------------------------------------------
# Plugin / app standalone
# ---------------------------------------------------------------------------
set(TIMBREX_FORMATS Standalone VST3)
if(APPLE)
    list(APPEND TIMBREX_FORMATS AU)
endif()

juce_add_plugin(Timbrex
    COMPANY_NAME                "Timbrex"
    PRODUCT_NAME                "Timbrex"
    BUNDLE_ID                   "dev.timbrex.app"
    ICON_BIG                    "${CMAKE_CURRENT_SOURCE_DIR}/Resources/icon/icon.png"   # gerado por TimbrexUiGallery --icon (Source/ui/AppIcon.h)
    PLUGIN_MANUFACTURER_CODE    Tmbx
    PLUGIN_CODE                 Tbx1
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT  "O Timbrex precisa da entrada de áudio para processar sua guitarra."
    COPY_PLUGIN_AFTER_BUILD     FALSE
    FORMATS                     ${TIMBREX_FORMATS}
)

# ---------------------------------------------------------------------------
# Interface: tema, LookAndFeel e componentes (usada pelo app e pela galeria de testes)
# ---------------------------------------------------------------------------
# Inter (OFL) embutida no binário; licença junto, em Resources/fonts/OFL.txt.
juce_add_binary_data(TimbrexAssets SOURCES
    Resources/fonts/Inter-Regular.ttf
    Resources/fonts/Inter-Medium.ttf
    Resources/fonts/Inter-SemiBold.ttf
    Resources/fonts/OFL.txt
    # presets de fábrica (.timbrex, ADR-005); a ordem da lista fica em Source/ui/PresetSession.cpp
    Resources/presets/limpo.timbrex
    Resources/presets/crunch.timbrex
    Resources/presets/highgain.timbrex
    Resources/presets/ambiente.timbrex
    Resources/presets/solo.timbrex
)
set_target_properties(TimbrexAssets PROPERTIES POSITION_INDEPENDENT_CODE ON)

# IRs embutidas dos Cabs modelados. As tabelas que as usam estão em Source/dsp/DreamerCab.cpp.
file(GLOB TIMBREX_DREAMER_CAB_IRS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Resources/cabs/deluxe-reverb-1966-c12q/*.wav)
list(LENGTH TIMBREX_DREAMER_CAB_IRS TIMBREX_DREAMER_CAB_IR_COUNT)
if(NOT TIMBREX_DREAMER_CAB_IR_COUNT EQUAL 28)
    message(FATAL_ERROR "Dreamer Cab: esperava 28 IRs em Resources/cabs/deluxe-reverb-1966-c12q, achei ${TIMBREX_DREAMER_CAB_IR_COUNT}")
endif()
file(GLOB TIMBREX_VOCARE_CAB_IRS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Resources/cabs/vocare-blue-ac-2x12/*.wav)
list(LENGTH TIMBREX_VOCARE_CAB_IRS TIMBREX_VOCARE_CAB_IR_COUNT)
if(NOT TIMBREX_VOCARE_CAB_IR_COUNT EQUAL 22)
    message(FATAL_ERROR "Vocare Cab: esperava 22 IRs em Resources/cabs/vocare-blue-ac-2x12, achei ${TIMBREX_VOCARE_CAB_IR_COUNT}")
endif()
file(GLOB TIMBREX_ALBUS_CAB_IRS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Resources/cabs/albus-g12-65-evm12l/*.wav)
list(LENGTH TIMBREX_ALBUS_CAB_IRS TIMBREX_ALBUS_CAB_IR_COUNT)
if(NOT TIMBREX_ALBUS_CAB_IR_COUNT EQUAL 4)
    message(FATAL_ERROR "Albus Cab: esperava 4 IRs em Resources/cabs/albus-g12-65-evm12l, achei ${TIMBREX_ALBUS_CAB_IR_COUNT}")
endif()
juce_add_binary_data(TimbrexCabs NAMESPACE CabData HEADER_NAME CabData.h SOURCES ${TIMBREX_DREAMER_CAB_IRS} ${TIMBREX_VOCARE_CAB_IRS} ${TIMBREX_ALBUS_CAB_IRS})
set_target_properties(TimbrexCabs PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Compilado direto em cada alvo (e não numa biblioteca): os módulos JUCE são compilados por alvo.
set(TIMBREX_UI_SOURCES
    Source/ui/components/CabView.cpp
    Source/ui/components/OptionButton.cpp
    Source/ui/Theme.cpp
    Source/ui/Preferences.cpp
    Source/app/UpdateCheck.cpp
    Source/ui/PresetSession.cpp
    Source/ui/LibraryIndex.cpp
    Source/ui/LookAndFeel.cpp
    Source/ui/components/Knob.cpp
    Source/ui/components/Footswitch.cpp
    Source/ui/components/IconButton.cpp
    Source/ui/components/Meter.cpp
    Source/ui/components/BlockCard.cpp
    Source/ui/components/SceneButton.cpp
    Source/ui/components/PathPoint.cpp
    Source/ui/panels/TopBar.cpp
    Source/ui/panels/ChainView.cpp
    Source/ui/panels/BlockPanel.cpp
    Source/ui/panels/StatusBar.cpp
    Source/ui/panels/CpuMeter.cpp
    Source/ui/panels/Tuner.cpp
    Source/ui/panels/Onboarding.cpp
    Source/ui/panels/PresetBrowser.cpp
    Source/ui/panels/BlockSelector.cpp
    Source/ui/components/TempoBox.cpp
    Source/ui/panels/TempoPanel.cpp
    Source/ui/panels/UpdatePanel.cpp
    Source/ui/panels/LibraryBrowser.cpp
)

target_sources(Timbrex PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/chain/Chain.cpp
    Source/chain/Budget.cpp
    Source/presets/PresetFormat.cpp
    Source/presets/PresetManager.cpp
    Source/chain/BlockTypes.cpp
    Source/chain/PathEdit.cpp
    Source/dsp/NamAmp.cpp
    Source/dsp/Delay.cpp
    Source/dsp/Dreamer.cpp
    Source/dsp/DreamerCab.cpp
    Source/dsp/Vocare.cpp
    Source/dsp/Albus.cpp
    Source/dsp/DualDelay.cpp
    Source/dsp/Tuner.cpp
    ${TIMBREX_UI_SOURCES}
    Source/dsp/GreenDrive.cpp
    Source/dsp/BBDrive.cpp
    Source/dsp/Centauro.cpp
    Source/dsp/ODC.cpp
    Source/dsp/Rato.cpp
    Source/dsp/YellowDist.cpp
    Source/dsp/Cruncher.cpp
    Source/dsp/BigFuzz.cpp
    Source/dsp/Boost.cpp
    Source/dsp/Compressor.cpp
    Source/dsp/AmpEq.cpp
    Source/dsp/CutFilter.cpp
    Source/dsp/ParametricEq.cpp
    Source/dsp/Chorus.cpp
    Source/dsp/Phaser.cpp
    Source/dsp/Tremolo.cpp
    Source/dsp/Rotary.cpp
    Source/dsp/Wah.cpp
    ${TIMBREX_REVERB_SOURCES}
    Source/dsp/PitchShifter.cpp
)

target_include_directories(Timbrex PRIVATE Source)

target_compile_definitions(Timbrex PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
)

target_link_libraries(Timbrex
    PRIVATE
        nam_core
        TimbrexAssets
        TimbrexCabs
        signalsmith-stretch
        ${TIMBREX_REVERB_LIBS}
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# TBX-108: o juce_add_plugin empacota o código acima numa biblioteca ESTÁTICA (Timbrex_SharedCode), e o
# linker do app/VST3/AU descarta dela os objetos do NAM que só têm o registro estático da arquitetura
# (ex.: container.cpp -> SlimmableContainer). Ligar os objetos direto em cada formato garante o ADR-002.
foreach(format IN LISTS TIMBREX_FORMATS)
    target_sources(Timbrex_${format} PRIVATE $<TARGET_OBJECTS:nam_core>)
endforeach()

# ---------------------------------------------------------------------------
# Testes (cmake -DTIMBREX_BUILD_TESTS=ON)
# TIMBREX_TESTING=1 (só no TimbrexEffectsTestsA e no TimbrexAmpTests, que medem os circuitos): liga as sondas e os contadores de Newton esgotado dos pedais (PedalBase.h);
# o plugin e os demais alvos não o definem, e nada disso é escrito na thread de áudio deles.
# ---------------------------------------------------------------------------
option(TIMBREX_BUILD_TESTS "Compila os testes de linha de comando" OFF)
if(TIMBREX_BUILD_TESTS)
    juce_add_console_app(TimbrexTests PRODUCT_NAME "TimbrexTests")
    # O processor (e o editor, que ele cria) entram nos testes para comparar a cadeia e testar a API.
    target_sources(TimbrexTests PRIVATE
        Tests/TestMain.cpp
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/chain/Chain.cpp
        Source/chain/Budget.cpp
        Source/presets/PresetFormat.cpp
        Source/presets/PresetManager.cpp
        Source/chain/BlockTypes.cpp
        Source/chain/PathEdit.cpp
        Source/dsp/NamAmp.cpp
        Source/dsp/Delay.cpp
        Source/dsp/Dreamer.cpp
        Source/dsp/DreamerCab.cpp
        Source/dsp/Vocare.cpp
        Source/dsp/Albus.cpp
        Source/dsp/DualDelay.cpp
        Source/dsp/Tuner.cpp
        Source/dsp/GreenDrive.cpp
        Source/dsp/BBDrive.cpp
        Source/dsp/Centauro.cpp
        Source/dsp/ODC.cpp
        Source/dsp/Rato.cpp
        Source/dsp/YellowDist.cpp
        Source/dsp/Cruncher.cpp
        Source/dsp/BigFuzz.cpp
        Source/dsp/Boost.cpp
        Source/dsp/Compressor.cpp
        Source/dsp/AmpEq.cpp
        Source/dsp/CutFilter.cpp
        Source/dsp/ParametricEq.cpp
        Source/dsp/Chorus.cpp
        Source/dsp/Phaser.cpp
        Source/dsp/Tremolo.cpp
        Source/dsp/Rotary.cpp
        Source/dsp/Wah.cpp
        ${TIMBREX_REVERB_SOURCES}
        Source/dsp/PitchShifter.cpp
        ${TIMBREX_UI_SOURCES}
    )
    target_include_directories(TimbrexTests PRIVATE Source)
    target_compile_definitions(TimbrexTests PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JucePlugin_Name="Timbrex"
        JucePlugin_VersionString="${PROJECT_VERSION}"
        JUCE_MODAL_LOOPS_PERMITTED=1
        TIMBREX_TESTS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Tests"
        TIMBREX_EXAMPLE_MODELS="${NAM_DIR}/example_models"
    )
    target_link_libraries(TimbrexTests PRIVATE
        nam_core
        TimbrexAssets
        TimbrexCabs
        signalsmith-stretch
        ${TIMBREX_REVERB_LIBS}
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_recommended_config_flags
    )
    enable_testing()
    add_test(NAME TimbrexTests COMMAND TimbrexTests)

    # TBX-108: os testes acima ligam o nam_core direto; isto confere os binários que o usuário abre.
    set(TIMBREX_FORMAT_BINARIES "")
    foreach(format IN LISTS TIMBREX_FORMATS)
        list(APPEND TIMBREX_FORMAT_BINARIES "$<TARGET_FILE:Timbrex_${format}>")
    endforeach()
    add_test(NAME TimbrexNamArchitectures
             COMMAND ${CMAKE_COMMAND} "-DBINARIES=${TIMBREX_FORMAT_BINARIES}"
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/Tests/CheckNamArchitectures.cmake)

    # Galeria da UI: checa nome/valor acessíveis e comportamento dos componentes e grava PNGs
    # (offscreen, sem abrir janela) em ${TIMBREX_UI_GALLERY_DIR}.
    set(TIMBREX_UI_GALLERY_DIR "/tmp/timbrex-ui" CACHE PATH "Pasta dos PNGs da galeria da UI")
    juce_add_console_app(TimbrexUiGallery PRODUCT_NAME "TimbrexUiGallery")
    # O processor de verdade entra para fotografar o editor inteiro (editor.png). Todos os efeitos de
    # Source/dsp entram já, para a galeria seguir ligando quando eles virarem blocos.
    target_sources(TimbrexUiGallery PRIVATE
        Tests/UiGallery.cpp
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/chain/Chain.cpp
        Source/chain/Budget.cpp
        Source/presets/PresetFormat.cpp
        Source/presets/PresetManager.cpp
        Source/chain/BlockTypes.cpp
        Source/chain/PathEdit.cpp
        Source/dsp/NamAmp.cpp
        Source/dsp/Delay.cpp
        Source/dsp/Dreamer.cpp
        Source/dsp/DreamerCab.cpp
        Source/dsp/Vocare.cpp
        Source/dsp/Albus.cpp
        Source/dsp/DualDelay.cpp
        Source/dsp/Tuner.cpp
        Source/dsp/GreenDrive.cpp
        Source/dsp/BBDrive.cpp
        Source/dsp/Centauro.cpp
        Source/dsp/ODC.cpp
        Source/dsp/Rato.cpp
        Source/dsp/YellowDist.cpp
        Source/dsp/Cruncher.cpp
        Source/dsp/BigFuzz.cpp
        Source/dsp/Boost.cpp
        Source/dsp/Compressor.cpp
        Source/dsp/AmpEq.cpp
        Source/dsp/CutFilter.cpp
        Source/dsp/ParametricEq.cpp
        Source/dsp/Chorus.cpp
        Source/dsp/Phaser.cpp
        Source/dsp/Tremolo.cpp
        Source/dsp/Rotary.cpp
        Source/dsp/Wah.cpp
        ${TIMBREX_REVERB_SOURCES}
        Source/dsp/PitchShifter.cpp
        ${TIMBREX_UI_SOURCES}
    )
    target_include_directories(TimbrexUiGallery PRIVATE Source)
    target_compile_definitions(TimbrexUiGallery PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1
        JucePlugin_Name="Timbrex"
        JucePlugin_VersionString="${PROJECT_VERSION}"
        TIMBREX_EXAMPLE_MODELS="${NAM_DIR}/example_models"
    )
    target_link_libraries(TimbrexUiGallery PRIVATE
        nam_core
        TimbrexAssets
        TimbrexCabs
        signalsmith-stretch
        ${TIMBREX_REVERB_LIBS}
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
    )
    add_test(NAME TimbrexUiGallery COMMAND TimbrexUiGallery ${TIMBREX_UI_GALLERY_DIR})
    juce_add_console_app(TimbrexEffectsTestsA PRODUCT_NAME "TimbrexEffectsTestsA")
    target_sources(TimbrexEffectsTestsA PRIVATE
        Tests/EffectsTestsA.cpp
        Source/dsp/GreenDrive.cpp
        Source/dsp/BBDrive.cpp
        Source/dsp/Centauro.cpp
        Source/dsp/ODC.cpp
        Source/dsp/Rato.cpp
        Source/dsp/YellowDist.cpp
        Source/dsp/Cruncher.cpp
        Source/dsp/BigFuzz.cpp
        Source/dsp/Boost.cpp
        Source/dsp/Compressor.cpp
        Source/dsp/AmpEq.cpp
        Source/dsp/CutFilter.cpp
        Source/dsp/ParametricEq.cpp
    )
    target_include_directories(TimbrexEffectsTestsA PRIVATE Source)
    target_compile_definitions(TimbrexEffectsTestsA PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        TIMBREX_TESTING=1
    )
    target_link_libraries(TimbrexEffectsTestsA PRIVATE
        juce::juce_dsp
        juce::juce_recommended_config_flags
    )
    add_test(NAME TimbrexEffectsTestsA COMMAND TimbrexEffectsTestsA)
    juce_add_console_app(TimbrexAmpTests PRODUCT_NAME "TimbrexAmpTests")
    target_sources(TimbrexAmpTests PRIVATE
        Tests/AmpTests.cpp
        Source/dsp/Dreamer.cpp
        Source/dsp/Vocare.cpp
        Source/dsp/Albus.cpp
    )
    target_include_directories(TimbrexAmpTests PRIVATE Source)
    target_compile_definitions(TimbrexAmpTests PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        TIMBREX_TESTING=1
    )
    target_link_libraries(TimbrexAmpTests PRIVATE
        juce::juce_dsp
        juce::juce_recommended_config_flags
    )
    add_test(NAME TimbrexAmpTests COMMAND TimbrexAmpTests)
    juce_add_console_app(TimbrexCabTests PRODUCT_NAME "TimbrexCabTests")
    target_sources(TimbrexCabTests PRIVATE
        Tests/CabTests.cpp
        Source/dsp/DreamerCab.cpp
    )
    target_include_directories(TimbrexCabTests PRIVATE Source)
    target_compile_definitions(TimbrexCabTests PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
    )
    target_link_libraries(TimbrexCabTests PRIVATE
        TimbrexCabs
        juce::juce_dsp
        juce::juce_recommended_config_flags
    )
    add_test(NAME TimbrexCabTests COMMAND TimbrexCabTests)
    juce_add_console_app(TimbrexEffectsTestsB PRODUCT_NAME "TimbrexEffectsTestsB")
    target_sources(TimbrexEffectsTestsB PRIVATE
        Tests/EffectsTestsB.cpp
        Source/dsp/Chorus.cpp
        Source/dsp/Delay.cpp
        Source/dsp/DualDelay.cpp
        Source/dsp/Phaser.cpp
        Source/dsp/Tremolo.cpp
        Source/dsp/Rotary.cpp
        Source/dsp/Wah.cpp
    )
    target_include_directories(TimbrexEffectsTestsB PRIVATE Source)
    target_compile_definitions(TimbrexEffectsTestsB PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
    )
    target_link_libraries(TimbrexEffectsTestsB PRIVATE
        juce::juce_dsp
        juce::juce_recommended_config_flags
    )
    add_test(NAME TimbrexEffectsTestsB COMMAND TimbrexEffectsTestsB)
    juce_add_console_app(TimbrexEffectsTestsC PRODUCT_NAME "TimbrexEffectsTestsC")
    target_sources(TimbrexEffectsTestsC PRIVATE
        Tests/EffectsTestsC.cpp
        ${TIMBREX_REVERB_SOURCES}
    )
    target_include_directories(TimbrexEffectsTestsC PRIVATE Source)
    target_compile_definitions(TimbrexEffectsTestsC PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
    )
    target_link_libraries(TimbrexEffectsTestsC PRIVATE
        ${TIMBREX_REVERB_LIBS}
        juce::juce_dsp
        juce::juce_recommended_config_flags
    )
    add_test(NAME TimbrexEffectsTestsC COMMAND TimbrexEffectsTestsC)
    # Calibração dos reverbs (TBX-415): imprime as tabelas de Source/dsp/Reverb.cpp. Ferramenta, fora do ctest.
    juce_add_console_app(TimbrexReverbCalibration PRODUCT_NAME "TimbrexReverbCalibration")
    target_sources(TimbrexReverbCalibration PRIVATE Tests/ReverbCalibration.cpp ${TIMBREX_REVERB_SOURCES})
    target_include_directories(TimbrexReverbCalibration PRIVATE Source)
    target_compile_definitions(TimbrexReverbCalibration PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(TimbrexReverbCalibration PRIVATE ${TIMBREX_REVERB_LIBS} juce::juce_dsp juce::juce_recommended_config_flags)
    juce_add_console_app(TimbrexEffectsTestsD PRODUCT_NAME "TimbrexEffectsTestsD")
    target_sources(TimbrexEffectsTestsD PRIVATE
        Tests/EffectsTestsD.cpp
        Source/dsp/PitchShifter.cpp
        Source/dsp/Tuner.cpp
    )
    target_include_directories(TimbrexEffectsTestsD PRIVATE Source)
    target_compile_definitions(TimbrexEffectsTestsD PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
    )
    target_link_libraries(TimbrexEffectsTestsD PRIVATE
        signalsmith-stretch
        juce::juce_dsp
        juce::juce_recommended_config_flags
    )
    add_test(NAME TimbrexEffectsTestsD COMMAND TimbrexEffectsTestsD)
endif()
