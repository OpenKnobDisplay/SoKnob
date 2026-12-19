# soknob_i18n – Sprachauswahl mit Sprachdateien (ohne LVGL, ohne Netz).
#
# Die Übersetzungen liegen als gettext-Dateien in firmware/lang/xx.po. Beim Bauen erzeugt
# tools/i18n.py daraus sk_lang_gen.c (im Build-Ordner) und bricht bei falschen Platzhaltern ab.

# ESP-IDF liest jede Komponente zuerst im Skriptmodus, nur um die Abhängigkeiten zu sammeln
# („early expansion“). Dort gibt es weder Globbing mit CONFIGURE_DEPENDS noch eigene Befehle.
if(ESP_PLATFORM AND CMAKE_BUILD_EARLY_EXPANSION)
  idf_component_register(INCLUDE_DIRS include)
  return()
endif()

set(I18N_LANG_DIR "${CMAKE_CURRENT_LIST_DIR}/../../lang")
set(I18N_TOOL "${CMAKE_CURRENT_LIST_DIR}/../../tools/i18n.py")
file(GLOB I18N_PO CONFIGURE_DEPENDS "${I18N_LANG_DIR}/*.po")
set(I18N_GEN "${CMAKE_CURRENT_BINARY_DIR}/sk_lang_gen.c")
if(NOT Python3_EXECUTABLE)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
endif()
add_custom_command(
  OUTPUT "${I18N_GEN}"
  COMMAND "${Python3_EXECUTABLE}" "${I18N_TOOL}" gen "${I18N_GEN}" ${I18N_PO}
  DEPENDS ${I18N_PO} "${I18N_TOOL}"
  COMMENT "Sprachdateien übersetzen (lang/xx.po)"
  VERBATIM)

if(ESP_PLATFORM)
  idf_component_register(SRCS sk_i18n.c "${I18N_GEN}" INCLUDE_DIRS include)
else()
  add_library(soknob_i18n STATIC sk_i18n.c "${I18N_GEN}")
  target_include_directories(soknob_i18n PUBLIC include)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(soknob_i18n PRIVATE -Wall -Wextra)
  endif()
endif()
