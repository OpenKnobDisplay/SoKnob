# SPDX-FileCopyrightText: 2026 SoKnob contributors
# SPDX-License-Identifier: Apache-2.0
#
# Versionsnummer der Firmware (Semantic Versioning, https://semver.org/lang/de/).
#
#   firmware/version.txt   die nächste bzw. aktuelle Version, z. B. 0.1.0
#
# Ergebnis:
#   - Release: HEAD trägt genau den Tag v<version.txt>          → „0.1.0“
#   - Entwicklung: N Commits nach dem letzten Tag v*              → „0.1.0-dev.N“
#     (ohne Tag: N = alle Commits). Gilt als Vorabversion, also älter als 0.1.0;
#     das Update über WLAN (sk_update.c) bietet das Release deshalb an.
# Das Commit-Kürzel steht nicht in der Version, nur im Startlog (main.c).
#
# Als Skript: `cmake -P firmware/cmake/version.cmake` gibt die Version aus (release.sh).

function(sk_firmware_version out_var)
  set(fw "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/..")
  file(STRINGS "${fw}/version.txt" base LIMIT_COUNT 1)
  string(STRIP "${base}" base)
  if(NOT base MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "firmware/version.txt: „${base}“ ist keine Version wie 0.1.0")
  endif()
  find_package(Git QUIET)
  set(ver "${base}-dev")
  if(GIT_FOUND)
    execute_process(COMMAND "${GIT_EXECUTABLE}" describe --tags --exact-match --match "v*" HEAD
                    WORKING_DIRECTORY "${fw}" OUTPUT_VARIABLE tag RESULT_VARIABLE rc
                    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(rc EQUAL 0 AND tag STREQUAL "v${base}")
      set(ver "${base}")
    else()
      execute_process(COMMAND "${GIT_EXECUTABLE}" describe --tags --long --match "v*" HEAD
                      WORKING_DIRECTORY "${fw}" OUTPUT_VARIABLE desc RESULT_VARIABLE rc
                      OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
      if(rc EQUAL 0 AND desc MATCHES "-([0-9]+)-g[0-9a-f]+$")
        set(n "${CMAKE_MATCH_1}")
      else()
        execute_process(COMMAND "${GIT_EXECUTABLE}" rev-list --count HEAD
                        WORKING_DIRECTORY "${fw}" OUTPUT_VARIABLE n RESULT_VARIABLE rc
                        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        if(NOT rc EQUAL 0)
          set(n 0)
        endif()
      endif()
      set(ver "${base}-dev.${n}")
    endif()
  endif()
  set(${out_var} "${ver}" PARENT_SCOPE)
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
  sk_firmware_version(v)
  message("${v}")
endif()
