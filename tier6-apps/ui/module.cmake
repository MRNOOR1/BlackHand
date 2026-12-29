# Tier 6's NOTES, MUSIC and MEMOS screens, compiled into the tier 4 UI (see its CMakeLists.txt).
target_sources(blackhand-ui PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/audio.c
  ${CMAKE_CURRENT_LIST_DIR}/screen_notes.c
  ${CMAKE_CURRENT_LIST_DIR}/screen_music.c
  ${CMAKE_CURRENT_LIST_DIR}/screen_memos.c)
target_include_directories(blackhand-ui PRIVATE ${CMAKE_CURRENT_LIST_DIR})
