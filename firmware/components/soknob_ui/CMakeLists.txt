# soknob_ui – die Oberfläche (LVGL), plattformunabhängig.
#
# Nur für ESP-IDF: Simulator und Tests sammeln die Dateien selbst ein (sim/CMakeLists.txt).

if(NOT ESP_PLATFORM)
  message(FATAL_ERROR "soknob_ui: diese Datei ist nur für ESP-IDF; der Simulator baut sim/")
endif()

# Alle .c-Dateien wie im Simulator; nach einer neuen Datei einmal neu konfigurieren
# core/: Kern der Oberfläche (Rahmen, Bausteine, Glas, Einstellungen; künftig KnobCore), kennt kein Sonos.
# soknob/: die App SoKnob als Modul. Die Grenze prüft der Simulator-Build (eigene Bibliothek für core).
file(GLOB UI_SRCS "${CMAKE_CURRENT_LIST_DIR}/core/*.c" "${CMAKE_CURRENT_LIST_DIR}/soknob/*.c")

idf_component_register(
  SRCS ${UI_SRCS}
  INCLUDE_DIRS core/include soknob/include
  PRIV_INCLUDE_DIRS core soknob
  REQUIRES lvgl soknob_sonos soknob_i18n soknob_setup
  PRIV_REQUIRES pthread esp_driver_ppa esp_mm) # ui_widgets.c nutzt LVGL-Interna; mit PPA binden die driver/ppa.h und esp_cache.h ein
