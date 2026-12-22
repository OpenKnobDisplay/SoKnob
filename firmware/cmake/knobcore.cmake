# knobcore.cmake – KnobCore für PC-Builds (Simulator, Tests) von GitHub holen.
#
# Auf dem Gerät holt der Komponenten-Manager von ESP-IDF KnobCore (main/idf_component.yml). Am PC macht
# das CMake mit FetchContent: beim ersten Konfigurieren wird das Repo in den Build-Ordner geladen
# (_deps/knobcore-src), danach bei jedem Bauen auf den neuesten Stand von KNOBCORE_GIT_TAG gebracht.
#
# Lokal am Kern entwickeln: Umgebungsvariable KNOBCORE_PATH auf die Arbeitskopie setzen (oder
# -DFETCHCONTENT_SOURCE_DIR_KNOBCORE=…); dann wird nichts geladen.
#
# Danach gibt es die Bibliotheken knob_base, knob_i18n, knob_setup (und mit LVGL knob_ui) und
# KNOBCORE_DIR (Wurzel des Repos, z. B. für Tests einzelner Dateien).
include_guard(GLOBAL)

set(KNOBCORE_GIT_TAG "main" CACHE STRING "Stand von KnobCore (Zweig oder Tag)")
if(DEFINED ENV{KNOBCORE_PATH} AND NOT FETCHCONTENT_SOURCE_DIR_KNOBCORE)
  set(FETCHCONTENT_SOURCE_DIR_KNOBCORE "$ENV{KNOBCORE_PATH}")
endif()

include(FetchContent)
FetchContent_Declare(knobcore
  GIT_REPOSITORY https://github.com/OpenKnobDisplay/KnobCore.git
  GIT_TAG ${KNOBCORE_GIT_TAG}
  GIT_SHALLOW TRUE
  SOURCE_SUBDIR knobcore)
FetchContent_MakeAvailable(knobcore)
set(KNOBCORE_DIR "${knobcore_SOURCE_DIR}")
message(STATUS "KnobCore: ${KNOBCORE_DIR}")
