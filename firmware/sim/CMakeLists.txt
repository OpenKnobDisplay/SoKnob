# SoKnob – PC-Simulator (LVGL + SDL2)
#
# Baut dieselben Komponenten (components/soknob_*) wie die ESP-IDF-Firmware. Fenster, Maus und Tastatur
# liefert KnobCore (knob_sim); hier stehen nur Sonos-Task, Spotify-Anmeldung und Demo.
#
#   cmake -S firmware/sim -B firmware/sim/build -G Ninja
#   cmake --build firmware/sim/build
#   firmware/sim/build/soknob_sim

cmake_minimum_required(VERSION 3.16)
project(soknob_sim C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)   # für die Code-Vervollständigung in VS Code
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build-Typ" FORCE)  # mit Debug-Symbolen (Haltepunkte)
endif()

set(FW_DIR "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(REPO_DIR "${FW_DIR}/..")

# Mess-Build: cmake … -B firmware/sim/build-prof -DKNOB_SIM_PROF=ON -DCMAKE_BUILD_TYPE=Release
# (Zeit und Aufrufe je LVGL-Funktion, sim_prof.c in KnobCore)

# ---------------------------------------------------------------------------
#  SoKnob-Komponenten (plattformunabhängig, identisch auf dem ESP32-P4)
# ---------------------------------------------------------------------------
# Kern (Repo KnobCore, von GitHub, cmake/knobcore.cmake): Bibliotheken knob_base, knob_i18n, knob_setup,
# knob_ui und mit KNOB_SIM der Simulator-Rahmen knob_sim samt LVGL (Stand legt KnobCore fest). Der Kern sieht
# nur seine eigenen Header und LVGL; das Prüfprogramm knob_check (aus KnobCore) bricht den Bau ab, wenn er
# auf die App oder den Sonos-Kern zugreift.
set(KNOB_SIM ON CACHE BOOL "" FORCE)
set(KNOB_APP_LANG_DIR "${FW_DIR}/lang") # Übersetzungen der App; der Kern bringt seine eigenen mit
include("${FW_DIR}/cmake/knobcore.cmake")
add_subdirectory("${FW_DIR}/components/soknob_sonos" "${CMAKE_BINARY_DIR}/soknob_sonos")

# App SoKnob als Modul des Kerns
set(UI_DIR "${FW_DIR}/components/soknob_ui")
file(GLOB UI_SOKNOB_SRC CONFIGURE_DEPENDS "${UI_DIR}/*.c")
add_library(soknob_ui STATIC ${UI_SOKNOB_SRC})
target_include_directories(soknob_ui PUBLIC "${UI_DIR}/include" PRIVATE "${UI_DIR}")
target_link_libraries(soknob_ui PUBLIC knob_ui lvgl soknob_sonos)

# Kommandozeilen-Werkzeug: Räume und Wiedergabe anzeigen (nur lesen), wie sonos_local.py
add_executable(sonos_cli "${FW_DIR}/tools/sonos_cli.c")
target_link_libraries(sonos_cli PRIVATE soknob_sonos)

# ---------------------------------------------------------------------------
#  Simulator-Programm
# ---------------------------------------------------------------------------
add_executable(soknob_sim main.c sim_tokens.c sim_demo.c)
target_link_libraries(soknob_sim PRIVATE knob_sim soknob_ui lvgl m pthread)
# Version wie auf dem Gerät (version.txt + git), für die Kennung der Anfragen
include("${FW_DIR}/cmake/version.cmake")
sk_firmware_version(SOKNOB_SIM_VERSION)
target_compile_definitions(soknob_sim PRIVATE
  SOKNOB_VERSION="${SOKNOB_SIM_VERSION}"
  SOKNOB_DEMO_DIR="${CMAKE_CURRENT_SOURCE_DIR}/demo")
