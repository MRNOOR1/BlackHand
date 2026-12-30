cmake_minimum_required(VERSION 3.14)
project(blackhand_ui C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_executable(blackhand-ui
  main.c
  ui.c
  bh_skin.c
  draw_utils.c
  frame_renderer.c
  platform/hardware.c
  screens/screen_home.c
  screens/screen_settings.c
  screens/screen_region.c
  screens/screen_wifi.c
  services/settings_service.c
  services/theme_service.c
  services/pin_service.c
  services/multitap_service.c
  services/wifi_service.c
  services/region_service.c
  ui-ipcs/storage_ipc.c
)

set(BLACKHAND_UI_MODULES "" CACHE STRING "Semicolon-separated higher-tier UI module directories")
foreach(mod_dir IN LISTS BLACKHAND_UI_MODULES)
  if(EXISTS "${mod_dir}/module.cmake")
    include("${mod_dir}/module.cmake")
  endif()
endforeach()

target_include_directories(blackhand-ui PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${CMAKE_CURRENT_SOURCE_DIR}/platform
  ${CMAKE_CURRENT_SOURCE_DIR}/screens
  ${CMAKE_CURRENT_SOURCE_DIR}/services
  ${CMAKE_CURRENT_SOURCE_DIR}/ui-ipcs
)

target_compile_definitions(blackhand-ui PRIVATE
  _XOPEN_SOURCE=700
  _DEFAULT_SOURCE
)

target_compile_options(blackhand-ui PRIVATE -Wall -Wextra)

find_path(NOTCURSES_INCLUDE_DIR
  NAMES notcurses/notcurses.h
  HINTS
    "${CMAKE_SYSROOT}/usr/include"
    "${CMAKE_FIND_ROOT_PATH}/usr/include"
)

find_library(NOTCURSES_LIBRARY
  NAMES notcurses
  HINTS
    "${CMAKE_SYSROOT}/usr/lib"
    "${CMAKE_FIND_ROOT_PATH}/usr/lib"
)

find_library(NOTCURSES_CORE_LIBRARY
  NAMES notcurses-core
  HINTS
    "${CMAKE_SYSROOT}/usr/lib"
    "${CMAKE_FIND_ROOT_PATH}/usr/lib"
)

if(NOT NOTCURSES_INCLUDE_DIR)
  message(FATAL_ERROR "notcurses headers not found")
endif()
if(NOT NOTCURSES_LIBRARY AND NOT NOTCURSES_CORE_LIBRARY)
  message(FATAL_ERROR "neither libnotcurses nor libnotcurses-core found")
endif()

target_include_directories(blackhand-ui PRIVATE "${NOTCURSES_INCLUDE_DIR}")

find_path(BLACKHAND_IPC_INCLUDE_DIR
  NAMES blackhand/ipc.h
  HINTS
    "${CMAKE_SYSROOT}/usr/include"
    "${CMAKE_FIND_ROOT_PATH}/usr/include"
)
find_library(BLACKHAND_IPC_LIBRARY
  NAMES blackhand-ipc
  HINTS
    "${CMAKE_SYSROOT}/usr/lib"
    "${CMAKE_FIND_ROOT_PATH}/usr/lib"
)

if(NOT BLACKHAND_IPC_INCLUDE_DIR)
  message(FATAL_ERROR "blackhand-ipc headers not found — build blackhand-ipc first")
endif()
if(NOT BLACKHAND_IPC_LIBRARY)
  message(FATAL_ERROR "libblackhand-ipc.a not found — build blackhand-ipc first")
endif()

target_include_directories(blackhand-ui PRIVATE "${BLACKHAND_IPC_INCLUDE_DIR}/blackhand")

find_package(Threads REQUIRED)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)

set(BLACKHAND_UI_LINK_LIBS
  "${BLACKHAND_IPC_LIBRARY}"
  Threads::Threads
  OpenSSL::Crypto
)

if(NOTCURSES_LIBRARY)
  list(APPEND BLACKHAND_UI_LINK_LIBS "${NOTCURSES_LIBRARY}")
endif()
if(NOTCURSES_CORE_LIBRARY)
  list(APPEND BLACKHAND_UI_LINK_LIBS "${NOTCURSES_CORE_LIBRARY}")
endif()

target_link_libraries(blackhand-ui PRIVATE ${BLACKHAND_UI_LINK_LIBS})

install(TARGETS blackhand-ui RUNTIME DESTINATION bin)
