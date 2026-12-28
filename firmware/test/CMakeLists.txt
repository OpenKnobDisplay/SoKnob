# SoKnob – Host-Tests (laufen am PC, ohne Hardware, ohne Netzwerk, ohne LVGL)
#
#   cmake -S firmware/test -B firmware/test/build -G Ninja
#   cmake --build firmware/test/build
#   ctest --test-dir firmware/test/build --output-on-failure

cmake_minimum_required(VERSION 3.16)
project(soknob_tests C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build-Typ" FORCE)
endif()

# Fehler wie Speicherüberläufe sofort finden (AddressSanitizer / UndefinedBehaviorSanitizer)
option(SOKNOB_SANITIZE "Tests mit Sanitizern bauen" ON)
if(SOKNOB_SANITIZE AND CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

set(KNOB_APP_LANG_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../components/soknob_ui/lang") # Übersetzungen der App
include(../cmake/knobcore.cmake) # KnobCore von GitHub (KNOBCORE_PATH: lokale Arbeitskopie)
add_subdirectory(../components/soknob_sonos "${CMAKE_BINARY_DIR}/soknob_sonos")

# Bildrechnung der Oberfläche (ohne LVGL)
add_library(soknob_imgproc STATIC ${KNOBCORE_DIR}/knobcore/ui/ui_imgproc.c ${KNOBCORE_DIR}/knobcore/ui/ui_glassproc.c
            ${KNOBCORE_DIR}/knobcore/ui/ui_cube.c ../components/soknob_ui/ui_devart.c)
target_include_directories(soknob_imgproc PUBLIC ${KNOBCORE_DIR}/knobcore/ui/include ../components/soknob_ui/include)

enable_testing()
foreach(name test_xml test_topology test_track test_items test_gena test_smapi test_http test_volume)
  add_executable(${name} ${name}.c)
  target_link_libraries(${name} PRIVATE soknob_sonos)
  target_compile_options(${name} PRIVATE -Wall -Wextra)
  add_test(NAME ${name} COMMAND ${name})
endforeach()

add_executable(test_imgproc test_imgproc.c)
target_link_libraries(test_imgproc PRIVATE soknob_imgproc m)
target_compile_options(test_imgproc PRIVATE -Wall -Wextra)
add_test(NAME test_imgproc COMMAND test_imgproc)

add_executable(test_glassproc test_glassproc.c)
target_link_libraries(test_glassproc PRIVATE soknob_imgproc m)
target_compile_options(test_glassproc PRIVATE -Wall -Wextra)
add_test(NAME test_glassproc COMMAND test_glassproc)

add_executable(test_devart test_devart.c)
target_link_libraries(test_devart PRIVATE soknob_imgproc m)
target_compile_options(test_devart PRIVATE -Wall -Wextra)
add_test(NAME test_devart COMMAND test_devart)

add_executable(test_cube test_cube.c)
target_link_libraries(test_cube PRIVATE soknob_imgproc m)
target_compile_options(test_cube PRIVATE -Wall -Wextra)
add_test(NAME test_cube COMMAND test_cube)

add_executable(test_i18n test_i18n.c)
target_link_libraries(test_i18n PRIVATE knob_i18n)
target_compile_options(test_i18n PRIVATE -Wall -Wextra)
target_compile_definitions(test_i18n PRIVATE SOKNOB_COMPONENTS="${CMAKE_CURRENT_SOURCE_DIR}/../components"
  KNOBCORE_DIR="${KNOBCORE_DIR}/knobcore")
add_test(NAME test_i18n COMMAND test_i18n)

# WLAN-Einrichtung: Formular, DNS, HTTP-Kopf, Ablauf (ohne Netz)
add_executable(test_setup test_setup.c)
target_link_libraries(test_setup PRIVATE knob_setup)
target_compile_options(test_setup PRIVATE -Wall -Wextra)
add_test(NAME test_setup COMMAND test_setup)

add_executable(test_update test_update.c)
target_link_libraries(test_update PRIVATE knob_setup)
target_compile_options(test_update PRIVATE -Wall -Wextra)
add_test(NAME test_update COMMAND test_update)

# Akkuanzeige: Sichtbarkeit, Füllstand, Warnung (ohne LVGL)
add_executable(test_battery test_battery.c ${KNOBCORE_DIR}/knobcore/ui/ui_battery.c)
target_include_directories(test_battery PRIVATE ${KNOBCORE_DIR}/knobcore/ui/include)
target_compile_options(test_battery PRIVATE -Wall -Wextra)
add_test(NAME test_battery COMMAND test_battery)

# Nach dem Wecken aufs Netz warten (nur Ablauf)
add_executable(test_netwait test_netwait.c)
target_include_directories(test_netwait PRIVATE ${KNOBCORE_DIR}/knobcore/base/include)
target_compile_options(test_netwait PRIVATE -Wall -Wextra)
add_test(NAME test_netwait COMMAND test_netwait)

# Nachtzeit der Standby-Uhr (KnobCore)
# Wischgesten: Geschwindigkeit und Weiterlaufen beim Loslassen (ohne LVGL)
add_executable(test_gesture test_gesture.c ${KNOBCORE_DIR}/knobcore/ui/ui_gesture.c)
target_include_directories(test_gesture PRIVATE ${KNOBCORE_DIR}/knobcore/ui/include)
target_link_libraries(test_gesture PRIVATE m)
target_compile_options(test_gesture PRIVATE -Wall -Wextra)
add_test(NAME test_gesture COMMAND test_gesture)

# Knopf am Gehäuse: kurz, halten (ohne LVGL)
add_executable(test_button test_button.c ${KNOBCORE_DIR}/knobcore/ui/ui_button.c)
target_include_directories(test_button PRIVATE ${KNOBCORE_DIR}/knobcore/ui/include)
target_compile_options(test_button PRIVATE -Wall -Wextra)
add_test(NAME test_button COMMAND test_button)

# Akkuprotokoll: Ringpuffer und CSV (ohne Netz, Board sk_plog.c)
add_executable(test_plog test_plog.c ${KNOBCORE_DIR}/boards/waveshare_esp32p4_knob/sk_plog.c)
target_include_directories(test_plog PRIVATE ${KNOBCORE_DIR}/boards/waveshare_esp32p4_knob)
target_compile_options(test_plog PRIVATE -Wall -Wextra)
add_test(NAME test_plog COMMAND test_plog)

# Aufgelegte Hand (KnobCore, sk_palm.h)
add_executable(test_palm test_palm.c)
target_include_directories(test_palm PRIVATE ${KNOBCORE_DIR}/knobcore/base/include)
target_compile_options(test_palm PRIVATE -Wall -Wextra)
add_test(NAME test_palm COMMAND test_palm)

# Karussell mit Schwung (KnobCore, ui_spin.h)
add_executable(test_spin test_spin.c)
target_include_directories(test_spin PRIVATE ${KNOBCORE_DIR}/knobcore/ui/include)
target_compile_options(test_spin PRIVATE -Wall -Wextra)
target_link_libraries(test_spin PRIVATE m)
add_test(NAME test_spin COMMAND test_spin)

# Restlaufzeit und Ladedauer des Akkus (KnobCore, ui_estimate.c)
add_executable(test_estimate test_estimate.c ${KNOBCORE_DIR}/knobcore/ui/ui_estimate.c)
target_include_directories(test_estimate PRIVATE ${KNOBCORE_DIR}/knobcore/ui/include ${KNOBCORE_DIR}/knobcore/base/include)
target_compile_options(test_estimate PRIVATE -Wall -Wextra)
target_link_libraries(test_estimate PRIVATE m)
add_test(NAME test_estimate COMMAND test_estimate)
