# Tier 8's PHONE, MESSAGES and CONTACTS screens, compiled into the tier 4 UI
# (see its CMakeLists.txt).
target_sources(blackhand-ui PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/phone.c
  ${CMAKE_CURRENT_LIST_DIR}/screen_phone.c
  ${CMAKE_CURRENT_LIST_DIR}/screen_messages.c
  ${CMAKE_CURRENT_LIST_DIR}/screen_contacts.c)
target_include_directories(blackhand-ui PRIVATE ${CMAKE_CURRENT_LIST_DIR})
