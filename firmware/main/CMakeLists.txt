# main – Einstieg der Firmware (app_main) für die App SoKnob.
#
# Die Hardware (Display, Touch, Drehring, Akku, WLAN, OTA …) steckt im Board von KnobCore
# (components/knobcore/boards/waveshare_esp32p4_knob). Hier bleibt, was nur SoKnob braucht: der Start
# des Sonos-Tasks und das Dekodieren der Cover mit dem JPEG-Baustein des Chips (sk_jpeg.c).

idf_component_register(
  SRCS main.c sk_jpeg.c
  INCLUDE_DIRS .
  LDFRAGMENTS sk_extram.lf # statische Variablen der App ins PSRAM
  REQUIRES waveshare_esp32p4_knob knobcore soknob_ui soknob_sonos lvgl
  PRIV_REQUIRES esp_timer pthread app_update esp_app_format esp_driver_jpeg esp_pm)
