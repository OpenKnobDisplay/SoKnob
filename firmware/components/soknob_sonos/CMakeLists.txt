# soknob_sonos – lokale Sonos-Steuerung (UPnP/SOAP), plattformunabhängig.
#
# Unter ESP-IDF eine normale Komponente; auf dem PC (Simulator, Tests) eine statische Bibliothek.

set(SONOS_SRCS
  sk_http.c
  sk_xml.c
  sk_soap.c
  sk_topology.c
  sk_track.c
  sk_control.c
  sk_items.c
  sk_gena.c
  sk_events.c
  sk_smapi.c
  sk_spotify.c
  sk_sonos_task.c
)

if(ESP_PLATFORM)
  idf_component_register(
    SRCS ${SONOS_SRCS} sk_platform_esp.c sk_https_esp.c
    INCLUDE_DIRS include
    REQUIRES soknob_i18n lwip pthread esp_timer esp_netif esp_http_client mbedtls)
else()
  if(NOT TARGET soknob_i18n)
    add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../soknob_i18n" "${CMAKE_CURRENT_BINARY_DIR}/../soknob_i18n")
  endif()
  add_library(soknob_sonos STATIC ${SONOS_SRCS} sk_platform_posix.c sk_https_curl.c)
  target_include_directories(soknob_sonos PUBLIC include)
  find_package(Threads REQUIRED)
  target_link_libraries(soknob_sonos PUBLIC Threads::Threads soknob_i18n)
  # HTTPS (Spotify-Cover, Spotify über SMAPI) über libcurl, falls vorhanden
  find_package(CURL QUIET)
  if(CURL_FOUND)
    target_link_libraries(soknob_sonos PRIVATE CURL::libcurl)
    target_compile_definitions(soknob_sonos PRIVATE SK_HAVE_CURL=1)
  else()
    message(STATUS "libcurl nicht gefunden: keine HTTPS-Cover im Simulator")
  endif()
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(soknob_sonos PRIVATE -Wall -Wextra -Wno-unused-parameter)
  endif()
endif()
