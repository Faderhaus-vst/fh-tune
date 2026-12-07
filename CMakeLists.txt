cmake_minimum_required(VERSION 3.22)

# Statische MSVC-Runtime: das Plugin braucht kein extra VC++-Redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Versionsnummer kommt aus der Datei VERSION (wird beim Release hochgezählt)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" APP_VERSION LIMIT_COUNT 1)
string(STRIP "${APP_VERSION}" APP_VERSION)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

project(PbTune VERSION ${APP_VERSION})

add_subdirectory(libs/JUCE)
include(design/DesignSystem.cmake)
include(kit/PbKit.cmake)

pb_add_plugin(PbTune
    NAME        "FH Tune"
    CODE        Tune
    PRO
    CATEGORIES  Fx Pitch Shift
    SOURCES     Source/TuneDsp.cpp Source/Plugin.cpp
    DSP_SOURCES Source/TuneDsp.cpp
    TEST        Tests/TuneTest.cpp
    STRINGS     Source/Strings.cpp)

design_system_add_test()

# Zielnoten per MIDI: das Plugin nimmt MIDI an, bleibt aber ein Effekt (kein Instrument).
# JUCE liest die Eigenschaft erst beim Erzeugen (Generator-Ausdruck), daher reicht sie nach pb_add_plugin.
set_target_properties(PbTune PROPERTIES JUCE_NEEDS_MIDI_INPUT TRUE)
