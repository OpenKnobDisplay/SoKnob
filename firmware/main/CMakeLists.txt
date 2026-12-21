# main – Einstieg der Firmware (app_main) für die App SoKnob.
#
# Den allgemeinen Start und die Hardware (Display, Touch, Drehring, Akku, WLAN, OTA …) übernimmt das
# Board von KnobCore (knob_start; Repo KnobCore, boards/waveshare_esp32p4_knob). Den Start der App
# (Sonos-Task, JPEG-Dekoder, menuconfig „SoKnob“) bringt die Komponente soknob_app mit; KnobOS nutzt sie auch.

idf_component_register(
  SRCS main.c
  INCLUDE_DIRS .
  REQUIRES waveshare_esp32p4_knob knobcore soknob_ui soknob_sonos soknob_app
  PRIV_REQUIRES esp_app_format)
