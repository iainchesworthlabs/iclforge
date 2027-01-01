# ---------------------------------------------------------------------------
# iclforge-forge-cli-tests - Forge's command line (cmake/IclforgeTests.cmake). main.cpp compiles
# straight into the forge executable with everything in an anonymous namespace, so there
# is no library surface for parse_options/gather_frame/run_atmos_encode's own
# logic to link against directly - these tests instead run the real, built
# forge binary as a subprocess and inspect what it actually wrote.
#
# Only added when forge itself is being built (ICLFORGE_BUILD_CLI): the
# top-level CMakeLists.txt processes apps/forge/cli before its tests, so the target
# already exists here whenever it is going to.
# ---------------------------------------------------------------------------
# test_cli_live.cpp rides the same gate and the same ICLFORGE_CLI_EXE: it covers
# the device-facing commands (devices/outputs/record/live/monitor), which no
# test touched at all until coverage floors measured commands/audio_io.cpp and
# commands/live_audio.cpp at 0.0% line coverage. Its cases assert what holds
# with or without an endpoint present - see that file's own header - and carry
# the [concurrency] tag, so the ThreadSanitizer leg reaches them through
# `ctest -L concurrency` (ThreadSanitizer leg).
#
# ICLFORGE_PROFILE=0: in a Debug build forge starts Tracy's client, which measures the clock for a
# quarter of a second, and these tests start forge some thousands of times. That made them ten
# times slower.
iclforge_add_test_binary(iclforge-forge-cli-tests PROJECT forge-cli
    ENVIRONMENT "ICLFORGE_PROFILE=0" SOURCES
    test_cli.cpp test_cli_ac4.cpp test_cli_ac4_decode.cpp test_cli_ac4_encode.cpp
    test_cli_atmos_cbi.cpp test_cli_atmos_encode_ac4.cpp
    test_cli_containers.cpp test_cli_decryption_keys.cpp
    test_cli_live.cpp test_cli_probe.cpp test_cli_stream_tools.cpp
    test_cli_options.cpp test_cli_synth.cpp test_cli_analysis.cpp
    test_cli_encode_paths.cpp test_cli_stream_edges.cpp
    test_cli_inspect_edges.cpp test_cli_atmos_edges.cpp test_cli_karaoke_example.cpp
    test_cli_karaoke_duet_example.cpp test_cli_project.cpp test_cli_lyrics.cpp
    test_cli_truehd.cpp test_cli_truehd_meta.cpp test_cli_truehd_cut.cpp test_cli_truehd_probe.cpp
    test_cli_truehd_objects.cpp test_cli_truehd_rate.cpp test_cli_decode_strict.cpp
    test_cli_content_signature.cpp test_cli_truehd_signing.cpp test_cli_ac4_stream_tools.cpp)
# The same device-facing commands with a device to find: software ALSA
# devices (tests/support/alsa_null_device.hpp), so only in the ALSA configuration.
if(ICLFORGE_AUDIO_BACKEND STREQUAL "alsa")
    target_sources(iclforge-forge-cli-tests PRIVATE test_cli_live_alsa.cpp)
endif()
target_compile_definitions(iclforge-forge-cli-tests PRIVATE "ICLFORGE_CLI_EXE=\"$<TARGET_FILE:forge>\"")
# test_cli_probe.cpp probes the committed FFmpeg/DEE-encoded fixtures as
# well as this encoder's own output - they exercise syntax iclforge never
# emits (AHT, spectral extension, and frames this decoder declines
# outright), which is the only way to check that `probe` describes a FORMAT
# rather than this project's dialect of it. Passed as a path for the same
# reason ICLFORGE_GOLDEN_AUDIO_DIR is: ctest runs the binary from the build
# tree, nowhere near the fixtures.
target_compile_definitions(iclforge-forge-cli-tests PRIVATE
    "ICLFORGE_EXTERNAL_BASELINE_DIR=\"${CMAKE_SOURCE_DIR}/testdata/external-baseline\"")
# test_cli.cpp decodes one fuzz seed under `quiet`: the DEE-encoded
# E-AC-3 stream a quiet decode was first seen failing on, whose report
# carries infomdat lines that FFmpeg's encode of the same programme does
# not. A path for the same reason ICLFORGE_EXTERNAL_BASELINE_DIR is one.
target_compile_definitions(iclforge-forge-cli-tests PRIVATE
    "ICLFORGE_FUZZ_SEED_DIR=\"${CMAKE_SOURCE_DIR}/libs/ac3/fuzz/seeds\"")
# test_cli_containers.cpp refuses the protected MP4s that are also the MP4 fuzz harness's seeds
# (tools/generators/gen_cenc_reader_fixtures.py makes them), read in place and named by path for the
# same reason ICLFORGE_FUZZ_SEED_DIR is.
target_compile_definitions(iclforge-forge-cli-tests PRIVATE
    "ICLFORGE_MP4_SEED_DIR=\"${CMAKE_SOURCE_DIR}/libs/containers/fuzz/seeds/fuzz_mp4_demux\"")
# test_cli_decryption_keys.cpp reads the protected files with their keys, which the container
# library's tests read as well.
target_compile_definitions(iclforge-forge-cli-tests PRIVATE
    "ICLFORGE_PROTECTED_DIR=\"${CMAKE_SOURCE_DIR}/testdata/protected\"")
# test_cli_karaoke_example.cpp probes the karaoke example's committed stream and encodes its
# committed parts, which it reads from the example's own folder: the folder is what the example
# ships, so it is read in place and not copied to testdata/.
target_compile_definitions(iclforge-forge-cli-tests PRIVATE
    "ICLFORGE_KARAOKE_EXAMPLE_DIR=\"${CMAKE_SOURCE_DIR}/examples/karaoke/auld-lang-syne\"")
# test_cli_karaoke_duet_example.cpp does the same for the duet example, whose project names its
# parts and nothing of how they are laid out.
target_compile_definitions(iclforge-forge-cli-tests PRIVATE
    "ICLFORGE_KARAOKE_DUET_EXAMPLE_DIR=\"${CMAKE_SOURCE_DIR}/examples/karaoke/leave-her-johnny\"")
# test_cli_atmos_encode_ac4.cpp calls the steps of the AC-4 encode that Forge's front ends share
# (apps/shared/media), which compile straight into this binary as they do into forge.
target_sources(iclforge-forge-cli-tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../shared/media/src/ac4_encode_core.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../shared/media/src/ac4_objects_core.cpp")
target_include_directories(iclforge-forge-cli-tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../shared/media/src")

# test_cli_atmos_adm.cpp (ADM BWF reader phase 3, forge's 'atmos-adm' command) needs the ADM option
# on top of the forge binary this directory is only added for: it runs the real, built forge binary
# as a subprocess (ICLFORGE_CLI_EXE) against an ADM fixture, so the command it exercises only exists
# in that binary at all when ICLFORGE_BUILD_ADM was ALSO on for this same configure
# (apps/forge/cli/CMakeLists.txt's own ICLFORGE_BUILD_ADM guard).
if(ICLFORGE_BUILD_ADM)
    target_sources(iclforge-forge-cli-tests PRIVATE test_cli_atmos_adm.cpp test_cli_atmos_iab.cpp
                                                    test_cli_decode_adm.cpp test_cli_atmos_adm_ac4.cpp
                                                    test_cli_truehd_adm.cpp)
    # These four build ADM and IAB fixtures with the libraries' own headers.
    target_link_libraries(iclforge-forge-cli-tests PRIVATE iclforge::adm)
    if(TARGET iclforge::iab)
        target_link_libraries(iclforge-forge-cli-tests PRIVATE iclforge::iab)
    endif()
endif()

# test_cli_imf_package.cpp makes its IAB files with the library, and the command is in forge only when
# that library is.
if(ICLFORGE_BUILD_IAB)
    target_sources(iclforge-forge-cli-tests PRIVATE test_cli_imf_package.cpp)
    target_link_libraries(iclforge-forge-cli-tests PRIVATE iclforge::iab)
endif()

target_link_libraries(iclforge-forge-cli-tests
    PRIVATE
        iclforge::ac3
        iclforge::audio
        iclforge::containers
        iclforge::ac4
        iclforge::truehd
        iclforge::objects
        iclforge::render
        iclforge::json)
# test_cli_truehd.cpp decodes and probes the FFmpeg fixtures of testdata/truehd, and holds the WAV to the
# manifest's digests.
target_compile_definitions(iclforge-forge-cli-tests PRIVATE
    "ICLFORGE_TRUEHD_FIXTURE_DIR=\"${CMAKE_SOURCE_DIR}/testdata/truehd\"")
