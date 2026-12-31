# hearth_web_player: the player page (page/) and the Sendspin player it runs, compiled in, for the
# programs that serve it: Hearth's engine and hearth-testserver.
set(files
    "kIndexHtml=${CMAKE_CURRENT_SOURCE_DIR}/page/index.html"
    "kPlayerCss=${CMAKE_CURRENT_SOURCE_DIR}/page/player.css"
    "kLanguagesJs=${CMAKE_CURRENT_SOURCE_DIR}/page/languages.js"
    "kPlayerJs=${CMAKE_CURRENT_SOURCE_DIR}/page/player.js"
    "kSpeakersJs=${CMAKE_CURRENT_SOURCE_DIR}/page/speakers.js"
    "kSendspinJs=${PROJECT_SOURCE_DIR}/external/sendspin-js/sendspin.js")
list(TRANSFORM files REPLACE "^[^=]+=" "" OUTPUT_VARIABLE paths)
set(header "${CMAKE_CURRENT_BINARY_DIR}/generated/web_player_files.hpp")
add_custom_command(
    OUTPUT "${header}"
    COMMAND "${CMAKE_COMMAND}" "-DOUTPUT=${header}" "-DFILES=${files}" -P
            "${CMAKE_CURRENT_SOURCE_DIR}/embed_page.cmake"
    DEPENDS ${paths} "${CMAKE_CURRENT_SOURCE_DIR}/embed_page.cmake"
    VERBATIM)

add_library(hearth_web_player STATIC src/web_player.cpp "${header}")
target_include_directories(hearth_web_player PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src"
                                             PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_features(hearth_web_player PUBLIC cxx_std_23)
target_link_libraries(hearth_web_player PUBLIC iclforge::sendspin PRIVATE iclforge::warnings iclforge::coverage)
