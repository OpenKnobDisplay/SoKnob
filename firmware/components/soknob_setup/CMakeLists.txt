# soknob_setup – WLAN-Verbindung und Einrichtung übers Handy, plattformunabhängig.
#
# Unter ESP-IDF eine normale Komponente; auf dem PC (Simulator, Tests) eine statische Bibliothek.
# Die Einrichtungsseite web/setup.html wird beim Konfigurieren als C-Array eingebettet.

include("${CMAKE_CURRENT_LIST_DIR}/embed.cmake")
set(SETUP_PAGE_C "${CMAKE_CURRENT_BINARY_DIR}/sk_setup_page.c")
# ESP-IDF liest diese Datei beim ersten Durchlauf nur für die Abhängigkeiten („early expansion“)
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
  sk_embed("${CMAKE_CURRENT_LIST_DIR}/web/setup.html" "${SETUP_PAGE_C}" sk_setup_page)
endif()

set(SETUP_SRCS sk_setup_core.c sk_net.c sk_setup_srv.c sk_update.c "${SETUP_PAGE_C}")

if(ESP_PLATFORM)
  idf_component_register(
    SRCS ${SETUP_SRCS}
    INCLUDE_DIRS include
    REQUIRES soknob_sonos
    PRIV_REQUIRES lwip pthread)
else()
  if(NOT TARGET soknob_sonos)
    add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../soknob_sonos" "${CMAKE_CURRENT_BINARY_DIR}/../soknob_sonos")
  endif()
  add_library(soknob_setup STATIC ${SETUP_SRCS})
  target_include_directories(soknob_setup PUBLIC include)
  target_link_libraries(soknob_setup PUBLIC soknob_sonos)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(soknob_setup PRIVATE -Wall -Wextra -Wno-unused-parameter)
  endif()
endif()
