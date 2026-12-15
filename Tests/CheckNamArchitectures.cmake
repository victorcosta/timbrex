# TBX-108: confere que o código de cada arquitetura do NAM chegou ao binário final (app, VST3, AU).
# Uso: cmake -DBINARIES="a;b;c" -P CheckNamArchitectures.cmake
# Cada texto abaixo só existe no .cpp da arquitetura; se o linker descartou o objeto, o registro some junto.
set(markers
    "SlimmableContainer: 'submodels' must be a non-empty array"   # container.cpp
    "Sequential: each child must be a complete NAM model"          # sequential.cpp
    "Linear requires equal channel counts or one input/output channel")   # linear.cpp

set(failed FALSE)
foreach(binary IN LISTS BINARIES)
    if(NOT EXISTS "${binary}")
        message(SEND_ERROR "binário não encontrado: ${binary}")
        set(failed TRUE)
        continue()
    endif()
    foreach(marker IN LISTS markers)
        file(STRINGS "${binary}" found LIMIT_COUNT 1 REGEX "${marker}")
        if(found)
            message(STATUS "ok    ${marker} -> ${binary}")
        else()
            message(SEND_ERROR "FALHA ${marker} ausente em ${binary}")
            set(failed TRUE)
        endif()
    endforeach()
endforeach()

if(failed)
    message(FATAL_ERROR "Arquiteturas do NAM ausentes no binário final (ver ADR-002 e TBX-108).")
endif()
