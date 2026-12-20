# SoKnob – PC-Simulator (LVGL + SDL2)
#
# Baut dieselben Komponenten (components/soknob_*), die später auch die ESP-IDF-Firmware
# verwendet. Nur dieser Ordner (sim/) ist PC-spezifisch: Fenster, Maus, Tastatur.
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

# ---------------------------------------------------------------------------
#  LVGL
#  LVGL gehört nicht ins Repo. CMake lädt beim ersten Konfigurieren genau diesen Stand
#  (LVGL 9.6) von GitHub in den Build-Ordner. Wer schon eine Kopie hat, kann sie angeben:
#    cmake … -DSOKNOB_LVGL_DIR=/pfad/zu/lvgl
# ---------------------------------------------------------------------------
set(LVGL_COMMIT e6a0df58de371b0dade6951a13217c0b7126ee4c)
set(SOKNOB_LVGL_DIR "" CACHE PATH "Optional: vorhandener LVGL-Quellordner (Stand ${LVGL_COMMIT})")

# Mess-Build: cmake … -B firmware/sim/build-prof -DSOKNOB_SIM_PROF=ON -DCMAKE_BUILD_TYPE=Release
# (Zeit und Aufrufe je LVGL-Funktion, siehe sim_prof.c)
option(SOKNOB_SIM_PROF "LVGL-Messzähler einbauen" OFF)
if(SOKNOB_SIM_PROF)
  add_compile_definitions(SOKNOB_SIM_PROF)
  include_directories("${CMAKE_CURRENT_SOURCE_DIR}")
endif()

set(LV_BUILD_CONF_PATH "${CMAKE_CURRENT_SOURCE_DIR}/lv_conf.h" CACHE PATH "" FORCE)
find_package(Python3 COMPONENTS Interpreter REQUIRED)  # LVGL liest lv_conf.h mit einem Python-Skript
set(LV_BUILD_SET_CONFIG_OPTS ON CACHE BOOL "" FORCE)

if(SOKNOB_LVGL_DIR AND EXISTS "${SOKNOB_LVGL_DIR}/CMakeLists.txt")
  message(STATUS "LVGL aus ${SOKNOB_LVGL_DIR}")
  add_subdirectory("${SOKNOB_LVGL_DIR}" "${CMAKE_BINARY_DIR}/lvgl")
else()
  include(FetchContent)
  message(STATUS "LVGL ${LVGL_COMMIT} (wird beim ersten Mal geladen)")
  FetchContent_Declare(lvgl URL https://github.com/lvgl/lvgl/archive/${LVGL_COMMIT}.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(lvgl)
endif()

# ---------------------------------------------------------------------------
#  SoKnob-Komponenten (plattformunabhängig, identisch auf dem ESP32-P4)
# ---------------------------------------------------------------------------
add_subdirectory("${FW_DIR}/components/soknob_sonos" "${CMAKE_BINARY_DIR}/soknob_sonos")
add_subdirectory("${FW_DIR}/components/soknob_setup" "${CMAKE_BINARY_DIR}/soknob_setup")

# Kern der Oberfläche (künftig KnobCore): eigene Bibliothek ohne Sonos. Er sieht nur seine eigenen Header,
# LVGL und die Schnittstellen von Sprachen und WLAN-Einrichtung; greift er auf die App SoKnob oder den
# Sonos-Kern zu, bricht der Bau ab. So bleibt die Grenze für den späteren Umzug sauber.
set(UI_DIR "${FW_DIR}/components/soknob_ui")
file(GLOB UI_CORE_SRC CONFIGURE_DEPENDS "${UI_DIR}/core/*.c")
add_library(soknob_ui_core STATIC ${UI_CORE_SRC})
target_include_directories(soknob_ui_core PUBLIC "${UI_DIR}/core/include" PRIVATE "${UI_DIR}/core"
  "${FW_DIR}/components/soknob_i18n/include" "${FW_DIR}/components/soknob_setup/include")
target_link_libraries(soknob_ui_core PUBLIC lvgl)

# App SoKnob (Musik) als Modul des Kerns
file(GLOB UI_SOKNOB_SRC CONFIGURE_DEPENDS "${UI_DIR}/soknob/*.c")
add_library(soknob_ui STATIC ${UI_SOKNOB_SRC})
target_include_directories(soknob_ui PUBLIC "${UI_DIR}/soknob/include" PRIVATE "${UI_DIR}/soknob" "${UI_DIR}/core")
target_link_libraries(soknob_ui PUBLIC soknob_ui_core lvgl soknob_sonos soknob_setup)
# Kern und App rufen sich gegenseitig auf (Modul, Haken): beim Binden beide Seiten auflösen
target_link_libraries(soknob_ui_core INTERFACE soknob_ui soknob_i18n soknob_setup)

# Kommandozeilen-Werkzeug: Räume und Wiedergabe anzeigen (nur lesen), wie sonos_local.py
add_executable(sonos_cli "${FW_DIR}/tools/sonos_cli.c")
target_link_libraries(sonos_cli PRIVATE soknob_sonos)

# ---------------------------------------------------------------------------
#  Simulator-Programm
# ---------------------------------------------------------------------------
add_executable(soknob_sim main.c sim_tokens.c sim_net.c sim_demo.c)
if(SOKNOB_SIM_PROF)
  target_sources(soknob_sim PRIVATE sim_prof.c)
endif()
target_link_libraries(soknob_sim PRIVATE soknob_ui lvgl m pthread)
# Version wie auf dem Gerät (version.txt + git), für die Kennung der Anfragen
include("${FW_DIR}/cmake/version.cmake")
sk_firmware_version(SOKNOB_SIM_VERSION)
# Schriften: Inter aus firmware/fonts
target_compile_definitions(soknob_sim PRIVATE
  SOKNOB_VERSION="${SOKNOB_SIM_VERSION}"
  SOKNOB_FONT_DIR="${REPO_DIR}/firmware/fonts"
  SOKNOB_DEMO_DIR="${CMAKE_CURRENT_SOURCE_DIR}/demo")
