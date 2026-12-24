# iclforge-lyrics-tests - the lyrics library's Catch2 tests (cmake/IclforgeTests.cmake).
iclforge_add_test_binary(iclforge-lyrics-tests PROJECT lyrics SOURCES
    test_cdg.cpp
    test_cues.cpp
    test_follower.cpp
    test_lyrics.cpp
    test_midi_melody.cpp
    test_playhead.cpp
    test_stage.cpp
    test_timing.cpp)

target_link_libraries(iclforge-lyrics-tests PRIVATE iclforge::lyrics)
