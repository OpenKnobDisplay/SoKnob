# soknob_ui – die App SoKnob (Musik) als Modul des Kerns (components/knobcore, ui_module.h).
#
# Nur für ESP-IDF: Simulator und Tests sammeln die Dateien selbst ein (sim/CMakeLists.txt).

if(NOT ESP_PLATFORM)
  message(FATAL_ERROR "soknob_ui: diese Datei ist nur für ESP-IDF; der Simulator baut sim/")
endif()

# Alle .c-Dateien wie im Simulator; nach einer neuen Datei einmal neu konfigurieren
file(GLOB UI_SRCS "${CMAKE_CURRENT_LIST_DIR}/*.c")

idf_component_register(
  SRCS ${UI_SRCS}
  INCLUDE_DIRS include
  PRIV_INCLUDE_DIRS .
  REQUIRES knobcore lvgl soknob_sonos
  PRIV_REQUIRES pthread esp_driver_ppa esp_mm) # LVGL-Interna; mit PPA binden die driver/ppa.h und esp_cache.h ein
