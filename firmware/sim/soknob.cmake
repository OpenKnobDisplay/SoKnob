# soknob.cmake – App SoKnob für PC-Builds (Simulator), auch zum Einbinden in KnobOS.
#
# Voraussetzung: KnobCore ist geladen (cmake/knobcore.cmake mit KNOB_SIM=ON). Danach gibt es:
#   soknob_sonos   Sonos-Kern (components/soknob_sonos)
#   soknob_ui      die App als Modul des Kerns (components/soknob_ui)
#   soknob_sim_app Optionen, Sonos-Start, Spotify-Anmeldung und Demo im Simulator (sok_sim.h)
# und SOKNOB_FW_DIR (Ordner firmware/ von SoKnob). Die Übersetzungen (soknob_ui/lang) meldet es beim Kern an.
include_guard(GLOBAL)

get_filename_component(SOKNOB_FW_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(SOKNOB_FW_DIR "${SOKNOB_FW_DIR}")

add_subdirectory("${SOKNOB_FW_DIR}/components/soknob_sonos" "${CMAKE_BINARY_DIR}/soknob_sonos")

set(_sok_ui "${SOKNOB_FW_DIR}/components/soknob_ui")
file(GLOB _sok_ui_src CONFIGURE_DEPENDS "${_sok_ui}/*.c")
add_library(soknob_ui STATIC ${_sok_ui_src})
target_include_directories(soknob_ui PUBLIC "${_sok_ui}/include" PRIVATE "${_sok_ui}")
target_link_libraries(soknob_ui PUBLIC knob_ui lvgl soknob_sonos)
knob_add_lang("${_sok_ui}/lang")

set(_sok_sim "${SOKNOB_FW_DIR}/sim")
add_library(soknob_sim_app STATIC "${_sok_sim}/sok_sim.c" "${_sok_sim}/sim_tokens.c" "${_sok_sim}/sim_demo.c")
target_include_directories(soknob_sim_app PUBLIC "${_sok_sim}")
target_link_libraries(soknob_sim_app PUBLIC knob_sim soknob_ui)
target_compile_definitions(soknob_sim_app PRIVATE SOKNOB_DEMO_DIR="${_sok_sim}/demo")
