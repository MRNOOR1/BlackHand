# Tier 5's Bluetooth screen, compiled into the tier 4 UI (see its CMakeLists.txt).
target_sources(blackhand-ui PRIVATE ${CMAKE_CURRENT_LIST_DIR}/screen_bluetooth.c)
target_include_directories(blackhand-ui PRIVATE ${CMAKE_CURRENT_LIST_DIR})
