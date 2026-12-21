# soknob_app – App SoKnob auf dem Gerät starten (nur ESP-IDF): Sonos-Task (sok_start.c), Cover über den
# JPEG-Baustein des Chips (sk_jpeg.c) und das menuconfig-Menü „SoKnob“ (Kconfig). Die Firmware SoKnob und
# KnobOS binden dieselbe Komponente ein. Am PC (Simulator, Tests) gibt es sie nicht.
if(NOT ESP_PLATFORM)
  return()
endif()

idf_component_register(
  SRCS sok_start.c sk_jpeg.c
  INCLUDE_DIRS include
  LDFRAGMENTS sk_extram.lf # statische Variablen von SoKnob ins PSRAM
  REQUIRES soknob_ui soknob_sonos waveshare_esp32p4_knob # sok_start.h: knob_app_t
  PRIV_REQUIRES knobcore esp_timer esp_driver_jpeg log esp_app_format
  # sk_jpeg.c ersetzt schwache Funktionen aus soknob_ui (ui_cover_decode): ohne WHOLE_ARCHIVE nähme der
  # Linker die Datei nicht mit, weil die Software-Fassung die Namen schon liefert.
  WHOLE_ARCHIVE)
