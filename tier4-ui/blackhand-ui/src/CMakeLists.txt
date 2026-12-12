cmake_minimum_required(VERSION 3.14)
project(blackhand_ui C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)


add_executable(blackhand-ui
  main.c
  bh_skin.c
  draw_utils.c
  frame_renderer.c
  platform/hardware.c
  screens/screen_home.c
  screens/screen_settings.c
  services/settings_service.c
  services/theme_service.c
  services/pin_service.c
  services/multitap_service.c
  ui-ipcs/storage_ipc.c
)


# tier5-bluetooth/ui: set by blackhand-ui.mk when tier 5 is in the build.
set(BT_UI_DIR "" CACHE PATH "the Bluetooth screen (tier5-bluetooth/ui)")
if(BT_UI_DIR)
  target_sources(blackhand-ui PRIVATE ${BT_UI_DIR}/screen_bluetooth.c)
  target_include_directories(blackhand-ui PRIVATE ${BT_UI_DIR})
  target_compile_definitions(blackhand-ui PRIVATE BLACKHAND_BT)
endif()

# tier6-apps/ui: set by blackhand-ui.mk when tier 6 is in the build.
set(APPS_UI_DIR "" CACHE PATH "notes, music and memos (tier6-apps/ui)")
if(APPS_UI_DIR)
  target_sources(blackhand-ui PRIVATE ${APPS_UI_DIR}/screen_notes.c ${APPS_UI_DIR}/screen_music.c
    ${APPS_UI_DIR}/screen_memos.c)
  target_include_directories(blackhand-ui PRIVATE ${APPS_UI_DIR})
  target_compile_definitions(blackhand-ui PRIVATE BLACKHAND_APPS)
endif()

# tier7-phone/ui: set by blackhand-ui.mk when tier 7 is in the build.
set(PHONE_UI_DIR "" CACHE PATH "phone apps (tier7-phone/ui)")
if(PHONE_UI_DIR)
  set(PHONE_SOURCES
    phone.c
    screens/screen_calls.c
    screens/screen_messages.c
    screens/screen_contacts.c
    services/audio_policy.c
    services/comm_service.c
    services/contacts_service.c
    services/draft_service.c
    services/file_store.c
    ui-ipcs/audio_ipc.c
    ui-ipcs/modem_ipc.c
  )
  list(TRANSFORM PHONE_SOURCES PREPEND ${PHONE_UI_DIR}/)
  target_sources(blackhand-ui PRIVATE ${PHONE_SOURCES})
  target_include_directories(blackhand-ui PRIVATE ${PHONE_UI_DIR})
  target_compile_definitions(blackhand-ui PRIVATE BLACKHAND_PHONE)
endif()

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
  m
)

if(NOTCURSES_LIBRARY)
  list(APPEND BLACKHAND_UI_LINK_LIBS "${NOTCURSES_LIBRARY}")
endif()
if(NOTCURSES_CORE_LIBRARY)
  list(APPEND BLACKHAND_UI_LINK_LIBS "${NOTCURSES_CORE_LIBRARY}")
endif()

target_link_libraries(blackhand-ui PRIVATE ${BLACKHAND_UI_LINK_LIBS})

install(TARGETS blackhand-ui RUNTIME DESTINATION bin)
