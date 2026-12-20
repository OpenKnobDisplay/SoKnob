# SoKnob – ESP-IDF-Projekt für den Waveshare ESP32-P4 Knob (Touch-AMOLED 1,75")
#
#   source ~/.espressif/tools/activate_idf_v6.1.1.sh
#   idf.py -C firmware build
#   idf.py -C firmware -p /dev/cu.usbmodem… -b 921600 flash
#
# ESP-IDF sucht Komponenten in main/ und components/. Die Abhängigkeiten aus der
# Komponenten-Registry (LVGL, Board Manager, Display- und Touch-Treiber) stehen in
# main/idf_component.yml; idf.py lädt sie beim ersten Bauen nach managed_components/.
# sim/ und test/ sind PC-Projekte und gehören nicht zu diesem Build.

cmake_minimum_required(VERSION 3.16)

# ccache (falls installiert): merkt sich übersetzte Dateien. Nach Änderungen an sdkconfig wird
# sonst fast alles neu gebaut, weil jede Datei sdkconfig.h einbindet; mit ccache nur das, was die
# geänderten Werte wirklich benutzt.
find_program(SK_CCACHE ccache)
if(SK_CCACHE)
  set(CCACHE_ENABLE 1)
endif()

# Versionsnummer (version.txt + git, siehe cmake/version.cmake) statt ESP-IDFs `git describe`. Neu
# berechnen, sobald sich der Git-Stand ändert (Commit, Checkout, Tag): .git/logs/HEAD und die Tags beobachten.
include("${CMAKE_CURRENT_LIST_DIR}/cmake/version.cmake")
sk_firmware_version(PROJECT_VER)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/version.txt")
foreach(git_file logs/HEAD packed-refs)
  if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/../.git/${git_file}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/../.git/${git_file}")
  endif()
endforeach()

# KnobCore (Kern und Board) kommt von GitHub über den Komponenten-Manager (main/idf_component.yml).
# Lokal am Kern entwickeln: Umgebungsvariable KNOBCORE_PATH auf die Arbeitskopie setzen. Lokale Komponenten
# gleichen Namens haben Vorrang vor den geladenen.
if(DEFINED ENV{KNOBCORE_PATH})
  set(EXTRA_COMPONENT_DIRS "$ENV{KNOBCORE_PATH}/knobcore" "$ENV{KNOBCORE_PATH}/boards/waveshare_esp32p4_knob"
                           "$ENV{KNOBCORE_PATH}/components/esp-extconn")
  message(STATUS "KnobCore lokal: $ENV{KNOBCORE_PATH}")
endif()

# Übersetzungen der App (lang/*.po); KnobCore bringt seine eigenen mit
set(KNOB_APP_LANG_DIR "${CMAKE_CURRENT_LIST_DIR}/lang")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(soknob)

# esp_lv_decoder (kommt mit esp_lvgl_adapter) bindet LVGL-Interna ein, die mit eingeschalteter PPA
# den PPA-Treiber (driver/ppa.h) brauchen, deklariert ihn aber nicht selbst
if(TARGET lvgl_docoder_lib)
  target_link_libraries(lvgl_docoder_lib PRIVATE idf::esp_driver_ppa)
endif()
