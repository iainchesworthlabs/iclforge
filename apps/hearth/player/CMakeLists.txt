# hearth-player (docs/hearth/player.md): libs/sink's sink as a program that plays through the
# computer's output device, on Windows, Linux and macOS. The library is what iclforge-hearth-tests
# links, so the loopback test runs without a device; the executable adds the command line.
# cmake/Packaging.cmake ships it.
add_library(hearth_player STATIC src/lyric_console.cpp src/player.cpp)
target_include_directories(hearth_player PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(hearth_player PUBLIC cxx_std_23)
target_link_libraries(hearth_player PUBLIC iclforge::sink iclforge::sink_play iclforge::sendspin
                                          iclforge::render iclforge::lyrics fmt::fmt)
# src/platform/computer.hpp's functions, one platform/<os>/ each: the computer's name, where a user's
# programs keep their data, and what a console needs to be told.
if(WIN32)
    target_sources(hearth_player PRIVATE src/platform/windows/computer.cpp)
    target_compile_definitions(hearth_player PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    # It reads the environment with std::getenv - the C4996 reasoning of
    # apps/hearth/engine/tests/CMakeLists.txt's.
    if(ICLFORGE_IS_MSVC_LIKE)
        set_source_files_properties(src/platform/windows/computer.cpp PROPERTIES COMPILE_OPTIONS "/wd4996")
    endif()
elseif(APPLE)
    target_sources(hearth_player PRIVATE src/platform/macos/computer.cpp)
else()
    target_sources(hearth_player PRIVATE src/platform/posix/computer.cpp)
endif()
# iclforge::coverage: these sources are also linked straight into iclforge-hearth-tests, for the
# reason apps/hearth/testsink/CMakeLists.txt gives.
target_link_libraries(hearth_player PRIVATE iclforge::warnings iclforge::coverage)

add_executable(hearth-player src/main.cpp)
target_link_libraries(hearth-player PRIVATE hearth_player iclforge::base iclforge::app_profiling iclforge::warnings)

# Its own package on each platform (cmake/Packaging.cmake), with no Qt in it: a computer that is only a
# sink needs no window. The notices and the licence are under share/doc on all three, so that the
# monolithic installers, which hold Hearth's own at their root, keep both.
install(TARGETS hearth-player RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT hearth_player)
install(FILES "${ICLFORGE_HEARTH_PLAYER_NOTICES_FILE}"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/iclforge-hearth-player" COMPONENT hearth_player)
install(FILES "${CMAKE_SOURCE_DIR}/LICENSE"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/iclforge-hearth-player" RENAME "LICENSE.txt" COMPONENT hearth_player)
if(LINUX)
    # The name dpkg and lintian look for, which CPack's DEB generator never writes.
    install(FILES "${ICLFORGE_HEARTH_PLAYER_NOTICES_FILE}"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/iclforge-hearth-player" RENAME "copyright" COMPONENT hearth_player)
endif()
