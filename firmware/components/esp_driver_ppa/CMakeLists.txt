# SPDX-License-Identifier: Apache-2.0
#
# Ersetzt die ESP-IDF-Komponente esp_driver_ppa (gleicher Name, Projektkomponenten haben Vorrang).
# Alle Quellen kommen unverändert aus dem installierten ESP-IDF, nur src/ppa_srm.c ist die
# gepatchte Kopie aus diesem Ordner. Hintergrund: README.md.

idf_build_get_property(idf_path IDF_PATH)
set(idf_ppa "${idf_path}/components/esp_driver_ppa")

# Die Kopie passt nur zu der ESP-IDF-Version, aus der sie stammt. Ändert sich das Original,
# bricht der Bau ab: dann prüfen, ob ESP-IDF den Fehler selbst behebt, sonst neu kopieren
# und patchen (README.md) und die Prüfsumme hier anpassen.
set(ppa_srm_sha256_v611 "a506365ec6216cd70a3770b41661e4700c4db8360eff6be8f9cf5a678374e2b3")
file(SHA256 "${idf_ppa}/src/ppa_srm.c" ppa_srm_sha256)
if(NOT ppa_srm_sha256 STREQUAL ppa_srm_sha256_v611)
    message(FATAL_ERROR
        "esp_driver_ppa: ${idf_ppa}/src/ppa_srm.c weicht von ESP-IDF v6.1.1 ab. "
        "Die gepatchte Kopie in ${CMAKE_CURRENT_LIST_DIR} muss neu erstellt werden (siehe README.md).")
endif()

idf_build_get_property(target IDF_TARGET)

set(srcs)
if(CONFIG_SOC_PPA_SUPPORTED)
    list(APPEND srcs "${idf_ppa}/src/ppa_core.c"
                     "ppa_srm.c"
                     "${idf_ppa}/src/ppa_blend.c"
                     "${idf_ppa}/src/ppa_fill.c")
    if(CONFIG_SOC_PAU_SUPPORTED)
        list(APPEND srcs "${idf_ppa}/${target}/ppa_retention.c")
    endif()
endif()

if(${target} STREQUAL "linux")
    set(priv_requires "")
else()
    set(priv_requires esp_mm esp_pm esp_driver_dma efuse)
endif()

idf_component_register(SRCS ${srcs}
                       INCLUDE_DIRS "${idf_ppa}/include"
                       PRIV_INCLUDE_DIRS "${idf_ppa}/src"
                       REQUIRES esp_hal_ppa
                       PRIV_REQUIRES "${priv_requires}")
