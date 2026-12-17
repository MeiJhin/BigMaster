cmake_minimum_required(VERSION 3.22)

# ---------------------------------------------------------------------------
# Identité : nom, version et codes définis UNE SEULE FOIS ici.
# Le code lit JucePlugin_Name / JucePlugin_VersionString.
# ---------------------------------------------------------------------------
set(BM_PRODUCT_NAME "Big Master")
set(BM_VERSION      0.1.0)

project(BigMaster VERSION ${BM_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if (APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
endif()

option(BM_COPY_AFTER_BUILD "Copier le plugin dans le dossier système après chaque build" ON)
option(BM_BUILD_TOOLS      "Construire les tests, l'outil CLI et le générateur de maquette" ON)

# Dépendances : versions figées dans scripts/deps.txt (téléchargées par scripts/fetch_deps.*)
add_subdirectory(external/JUCE EXCLUDE_FROM_ALL)
add_subdirectory(external/clap-juce-extensions EXCLUDE_FROM_ALL)

set(BM_FORMATS VST3)
if (APPLE)
    list(APPEND BM_FORMATS AU)
endif()

juce_add_plugin(BigMaster
    # Identité de tous les plug-ins : suite « Big Suite » (éditeur + catégorie = dossier commun dans les DAW),
    # faits par Big Stealth, entreprise BigAudio (copyright, installateur, menu).
    # Les codes PLUGIN_MANUFACTURER_CODE / PLUGIN_CODE ne changent jamais (projets existants).
    COMPANY_NAME "Big Suite"
    COMPANY_COPYRIGHT "Copyright (c) 2026 BigAudio - Big Suite par Big Stealth"
    BUNDLE_ID "com.bigaudio.bigmaster"
    PLUGIN_MANUFACTURER_CODE BgAu
    PLUGIN_CODE BgMs
    FORMATS ${BM_FORMATS}
    PRODUCT_NAME "${BM_PRODUCT_NAME}"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD ${BM_COPY_AFTER_BUILD}
    VST3_CATEGORIES "Fx" "Big Suite"
    AU_MAIN_TYPE "kAudioUnitType_Effect"
)

clap_juce_extensions_plugin(TARGET BigMaster
    CLAP_ID "com.bigaudio.bigmaster"
    CLAP_FEATURES audio-effect "Big Suite" mastering)

# clap-juce-extensions ne copie pas le .clap sous Windows : on le fait nous-mêmes, dans le dossier CLAP
# de l'utilisateur (%LOCALAPPDATA%\Programs\Common\CLAP, prévu par la norme CLAP, sans droits admin).
if (WIN32 AND BM_COPY_AFTER_BUILD)
    add_custom_command(TARGET BigMaster_CLAP POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$ENV{LOCALAPPDATA}/Programs/Common/CLAP"
        COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:BigMaster_CLAP>" "$ENV{LOCALAPPDATA}/Programs/Common/CLAP/"
        VERBATIM)
endif()

file(GLOB_RECURSE BM_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/*.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/*.cpp)
target_sources(BigMaster PRIVATE ${BM_SOURCES})
target_include_directories(BigMaster PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/Source)

target_compile_definitions(BigMaster
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_REPORT_APP_USAGE=0
)

# Pas de /arch:AVX2 (BigVoix plantait sur les CPU sans AVX2) : SSE2 de base, compatible partout.
if (MSVC)
    target_compile_options(BigMaster PUBLIC $<$<CONFIG:Release>:/O2 /Oi /Ot /fp:fast> /W4 /permissive- /utf-8)
else()
    target_compile_options(BigMaster PUBLIC $<$<CONFIG:Release>:-O3 -ffast-math> -Wall -Wextra)
endif()

target_link_libraries(BigMaster
    PUBLIC
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_audio_formats
        juce::juce_dsp
        juce::juce_gui_basics
        juce::juce_gui_extra
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
    PRIVATE
        juce::juce_recommended_warning_flags
)

# Installateurs : nom et version injectés depuis BM_PRODUCT_NAME / BM_VERSION (une seule source).
set(BM_ARTEFACTS_DIR "${CMAKE_BINARY_DIR}/BigMaster_artefacts/Release")
if (WIN32)
    file(TO_NATIVE_PATH "${BM_ARTEFACTS_DIR}" BM_ARTEFACTS_DIR)
    file(TO_NATIVE_PATH "${CMAKE_SOURCE_DIR}" BM_SOURCE_NATIVE)
    configure_file(installer/BigMaster.iss.in "${CMAKE_BINARY_DIR}/installer/BigMaster.iss" @ONLY)
endif()
file(WRITE "${CMAKE_BINARY_DIR}/bm_info.sh" "BM_PRODUCT_NAME=\"${BM_PRODUCT_NAME}\"\nBM_VERSION=\"${BM_VERSION}\"\n")

if (BM_BUILD_TOOLS)
    add_subdirectory(tools/mockup)
    add_subdirectory(tools/cli)
    if(WIN32)   # outil de comparaison local (Windows seulement : édition de liens AU non prévue sur macOS)
        add_subdirectory(tools/host)
    endif()
    add_subdirectory(tests)
endif()
