# ---------------------------------------------------------------------------
# The Shield app (apps/demos/android) is a full Gradle/NDK project outside the
# iclforge CMake configure entirely, reached from the other direction (its own
# CMakeLists.txt add_subdirectory()s the repo root). This platform doesn't
# need that indirection - there's no non-CMake build system in the way, so
# it's a normal add_subdirectory() from root CMakeLists.txt, gated on
# EMSCRIPTEN there rather than needing a whole separate entry point.
#
# WASM browser demo: a browser demo that decodes a real E-AC-3/Atmos-in-DD+
# elementary stream via iclforge::ac3 compiled to WASM, plays the decoded bed
# audio through the Web Audio API, and visualizes real per-channel energy in
# time with playback. See docs/platforms/wasm.md.
#
# Produces a self-contained, servable directory at
# ${CMAKE_BINARY_DIR}/bin/wasm_decode_demo/: the compiled .js/.wasm, the
# static page and its JS, and the bundled demo bitstream. `python3 -m
# http.server` from that directory (or any static file server - ES modules
# and fetch() need http(s), not file://) is the entire "run the demo" story.
# ---------------------------------------------------------------------------

# lyrics_bindings.cpp is the timed-lyrics reader (libs/lyrics, the one Hearth and Crucible use) as
# an Embind function and class, so that the page shows the words of a karaoke stream with the C++
# reader and not a second one in JavaScript. It is in this module and not a module of its own
# because the page already loads this one.
#
# pitch_bindings.cpp is the same for a singer's voice (libs/pitch, the tracker, reference melody and
# scorer Hearth uses): the page's microphone card follows a microphone with the library's
# arithmetic and not a second implementation in JavaScript.
add_executable(iclforge_wasm_decode decoder_bindings.cpp lyrics_bindings.cpp pitch_bindings.cpp)
target_link_libraries(iclforge_wasm_decode PRIVATE iclforge::ac3 iclforge::lyrics iclforge::pitch
                      iclforge::warnings)

# --bind: Embind, the JS<->C++ binding generator decoder_bindings.cpp's
# EMSCRIPTEN_BINDINGS macro uses. MODULARIZE+EXPORT_NAME: the loader becomes a
# plain factory function (createIclForgeModule()) rather than a global that
# would collide with a second WASM module on the same page - see index.html's
# import. ALLOW_MEMORY_GROWTH: an uploaded stream's decoded PCM size is not
# known ahead of time, unlike the bundled demo fixture. ENVIRONMENT=web: this
# is a browser page, not also a Node/worker target, so the smaller web-only
# runtime is enough. -fexceptions (compile AND link): iclforge::ac3 itself never
# throws (std::expected throughout, matching every other target in this
# project), but transitively-called std library paths (bad_alloc, vector::at)
# still can - and Emscripten's default of exceptions compiled out turns any
# such throw into an immediate hard abort rather than the ordinary unwind a
# desktop build gets, which is a worse failure mode for a page a stranger's
# browser is running than the modest code-size/perf cost of leaving them on.
target_compile_options(iclforge_wasm_decode PRIVATE "-fexceptions")
target_link_options(iclforge_wasm_decode PRIVATE
    "-fexceptions"
    "--bind"
    "-sMODULARIZE=1"
    "-sEXPORT_NAME=createIclForgeModule"
    "-sALLOW_MEMORY_GROWTH=1"
    # Growth needs a ceiling: without MAXIMUM_MEMORY the heap can climb to
    # wasm32's ~2 GB limit and the failure mode is the browser killing the
    # tab. With one, exhaustion is a std::bad_alloc (-fexceptions above)
    # that decoder_bindings.cpp turns into the demo's normal error path.
    # 1 GB comfortably holds the largest input demo.js accepts (see its
    # MAX_UPLOAD_BYTES); 64 MB up front covers the module and small clips
    # without a resize.
    "-sINITIAL_MEMORY=67108864"
    "-sMAXIMUM_MEMORY=1073741824"
    "-sENVIRONMENT=web"
    "-sNO_EXIT_RUNTIME=1")

set_target_properties(iclforge_wasm_decode PROPERTIES
    OUTPUT_NAME "iclforge_decode"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/wasm_decode_demo")

add_custom_command(TARGET iclforge_wasm_decode POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/index.html"
        "${CMAKE_CURRENT_SOURCE_DIR}/demo.js"
        "${CMAKE_CURRENT_SOURCE_DIR}/mic.js"
        "${CMAKE_CURRENT_SOURCE_DIR}/favicon.svg"
        "${CMAKE_CURRENT_SOURCE_DIR}/favicon-32.png"
        "${CMAKE_BINARY_DIR}/bin/wasm_decode_demo"
    COMMAND "${CMAKE_COMMAND}" -E make_directory
        "${CMAKE_BINARY_DIR}/bin/wasm_decode_demo/assets"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/demo.ec3"
        "${CMAKE_BINARY_DIR}/bin/wasm_decode_demo/assets"
    COMMENT "Assembling the servable wasm_decode_demo/ directory")

# ---------------------------------------------------------------------------
# in-browser encoding: the browser ENCODE page - a sibling module to the decode
# target above, not a bigger version of it. Kept as a second .wasm/.js
# rather than folded into iclforge_wasm_decode so a page that only needs one
# direction never pays for the other; see docs/platforms/wasm.md's "Encode
# module" section for the measured size/real-time numbers that motivated
# this split (a combined AC-3 + E-AC-3 + Atmos/JOC + QC module measured
# smaller raw, and about the same gzip, as the decode-only module alone).
#
# Produces ${CMAKE_BINARY_DIR}/bin/wasm_encode_demo/, the same
# "any static file server" story as wasm_decode_demo/.
# ---------------------------------------------------------------------------

add_executable(iclforge_wasm_encode encoder_bindings.cpp)
target_link_libraries(iclforge_wasm_encode PRIVATE iclforge::ac3 iclforge::warnings)

# Same reasoning as iclforge_wasm_decode's own comment on every flag below -
# -fexceptions, MODULARIZE+EXPORT_NAME (a distinct name so this module and
# the decode one can load on the same page without colliding), a memory
# ceiling turning exhaustion into an ordinary error path instead of a dead
# tab. A dropped WAV's decoded PCM (via the browser's own
# AudioContext.decodeAudioData - see encode/app.js) is bounded client-side
# before it ever reaches this module, the same way an uploaded stream is
# bounded before reaching the decode module.
target_compile_options(iclforge_wasm_encode PRIVATE "-fexceptions")
target_link_options(iclforge_wasm_encode PRIVATE
    "-fexceptions"
    "--bind"
    "-sMODULARIZE=1"
    "-sEXPORT_NAME=createIclForgeEncodeModule"
    "-sALLOW_MEMORY_GROWTH=1"
    "-sINITIAL_MEMORY=67108864"
    "-sMAXIMUM_MEMORY=1073741824"
    "-sENVIRONMENT=web"
    "-sNO_EXIT_RUNTIME=1")

set_target_properties(iclforge_wasm_encode PROPERTIES
    OUTPUT_NAME "iclforge_encode"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/wasm_encode_demo")

# The round-trip preview (encode/app.js) loads the DECODE module too, and
# wasm_encode_demo/ has to be independently servable ("cd .../wasm_encode_demo
# && python3 -m http.server", the same story wasm_decode_demo/ has) rather
# than assuming a sibling directory exists - so iclforge_decode.js/.wasm are
# copied in here as well, not referenced across directories. That means this
# target's POST_BUILD step depends on iclforge_wasm_decode's own output
# already existing, hence the explicit add_dependencies: Ninja would
# otherwise happily run both targets' link steps in parallel with no
# ordering guarantee.
add_dependencies(iclforge_wasm_encode iclforge_wasm_decode)

add_custom_command(TARGET iclforge_wasm_encode POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/encode/index.html"
        "${CMAKE_CURRENT_SOURCE_DIR}/encode/app.js"
        "${CMAKE_CURRENT_SOURCE_DIR}/favicon.svg"
        "${CMAKE_CURRENT_SOURCE_DIR}/favicon-32.png"
        "${CMAKE_BINARY_DIR}/bin/wasm_decode_demo/iclforge_decode.js"
        "${CMAKE_BINARY_DIR}/bin/wasm_decode_demo/iclforge_decode.wasm"
        "${CMAKE_BINARY_DIR}/bin/wasm_encode_demo"
    COMMENT "Assembling the servable wasm_encode_demo/ directory")

# The Atmos object-authoring page (apps/demos/wasm/atmos/) ships as a SUBDIRECTORY
# of the encode demo rather than a third top-level demo: it loads the very
# same iclforge_encode.js/.wasm via "../", so wasm_encode_demo/ stays the one
# directory that is copied around (docs site, local serving) with the
# authoring page inside it for free.
add_custom_command(TARGET iclforge_wasm_encode POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory
        "${CMAKE_BINARY_DIR}/bin/wasm_encode_demo/atmos"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/atmos/index.html"
        "${CMAKE_CURRENT_SOURCE_DIR}/atmos/app.js"
        "${CMAKE_CURRENT_SOURCE_DIR}/favicon.svg"
        "${CMAKE_CURRENT_SOURCE_DIR}/favicon-32.png"
        "${CMAKE_BINARY_DIR}/bin/wasm_encode_demo/atmos"
    COMMENT "Assembling the wasm_encode_demo/atmos/ authoring page")

# ---------------------------------------------------------------------------
# AC-4 (libs/ac4): one combined decode+encode embind
# module, unlike the AC-3 decode/encode split above - see ac4_bindings.cpp's
# own header comment for why one module suits AC-4 here. Guarded on
# ICLFORGE_BUILD_AC4 (root CMakeLists.txt option(), default ON; the
# wasm-emscripten preset no longer forces it OFF - CMakePresets.json) so a
# future minimal-footprint WASM variant that turns AC-4 back off still
# configures cleanly.
#
# wasm_ac4_demo/ is a servable directory once bindings/js/dist/ is copied into
# it as package/ (docs/platforms/wasm.md, "Build and run"), as
# wasm_decode_demo/ is. ENVIRONMENT is web AND node: bindings/js's tests run
# the compiled module in Node.
# ---------------------------------------------------------------------------

if(ICLFORGE_BUILD_AC4)
    add_executable(iclforge_wasm_ac4 ac4_bindings.cpp)
    target_link_libraries(iclforge_wasm_ac4 PRIVATE iclforge::ac4 iclforge::warnings)

    # Same reasoning as iclforge_wasm_decode's own comment on every flag
    # below - -fexceptions, MODULARIZE+EXPORT_NAME (a third distinct name so
    # this module and the two AC-3 ones can all load on the same page
    # without colliding), a memory ceiling turning exhaustion into an
    # ordinary error path instead of a dead tab.
    target_compile_options(iclforge_wasm_ac4 PRIVATE "-fexceptions")
    target_link_options(iclforge_wasm_ac4 PRIVATE
        "-fexceptions"
        "--bind"
        "-sMODULARIZE=1"
        "-sEXPORT_NAME=createIclForgeAc4Module"
        "-sALLOW_MEMORY_GROWTH=1"
        "-sINITIAL_MEMORY=67108864"
        "-sMAXIMUM_MEMORY=1073741824"
        "-sENVIRONMENT=web,node"
        "-sNO_EXIT_RUNTIME=1")

    set_target_properties(iclforge_wasm_ac4 PROPERTIES
        OUTPUT_NAME "iclforge_ac4"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/wasm_ac4_demo")

    add_custom_command(TARGET iclforge_wasm_ac4 POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/ac4/index.html"
            "${CMAKE_CURRENT_SOURCE_DIR}/ac4/app.js"
            "${CMAKE_CURRENT_SOURCE_DIR}/common/page.css"
            "${CMAKE_CURRENT_SOURCE_DIR}/common/page.js"
            "${CMAKE_CURRENT_SOURCE_DIR}/favicon.svg"
            "${CMAKE_CURRENT_SOURCE_DIR}/favicon-32.png"
            "${CMAKE_BINARY_DIR}/bin/wasm_ac4_demo"
        COMMENT "Assembling the servable wasm_ac4_demo/ directory")
endif()

# ---------------------------------------------------------------------------
# The AC-3 and E-AC-3 encoders with their metadata, and the edits of a finished stream's metadata, for
# the package (bindings/js/src/ac3.ts). A module of its own, and not a part of the encode demo's: that
# one has the wide layouts and the loudness meter behind an interface made for its page. It has no
# page, so the directory holds the module alone. The flags are the TrueHD module's, below.
# ---------------------------------------------------------------------------

add_executable(iclforge_wasm_ac3 ac3_bindings.cpp)
target_link_libraries(iclforge_wasm_ac3 PRIVATE iclforge::ac3 iclforge::warnings)

target_compile_options(iclforge_wasm_ac3 PRIVATE "-fexceptions")
target_link_options(iclforge_wasm_ac3 PRIVATE
    "-fexceptions"
    "--bind"
    "-sMODULARIZE=1"
    "-sEXPORT_NAME=createIclForgeAc3Module"
    "-sALLOW_MEMORY_GROWTH=1"
    "-sINITIAL_MEMORY=67108864"
    "-sMAXIMUM_MEMORY=1073741824"
    "-sENVIRONMENT=web,node"
    "-sNO_EXIT_RUNTIME=1")

set_target_properties(iclforge_wasm_ac3 PROPERTIES
    OUTPUT_NAME "iclforge_ac3"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/wasm_ac3_module")

# ---------------------------------------------------------------------------
# TrueHD and MLP (libs/truehd): probe, the scan into access units, the scan of a whole stream for its
# length and its joining points, the decoder, the encoder with the object layer of Atmos, and the
# edit of the metadata, as a module of its own
# (truehd_bindings.cpp), because a page that plays AC-3 or AC-4 has no use for the codec's size and
# nothing in the other modules shares code with it. Guarded on ICLFORGE_BUILD_TRUEHD (default ON).
#
# The flags are the other modules' (-fexceptions, MODULARIZE with a name of its own so the four can
# load on one page, a memory ceiling that turns exhaustion into an ordinary error path). ENVIRONMENT
# is web AND node, as the AC-4 module's is: bindings/js's tests run it in Node over the committed
# fixtures of testdata/truehd, the only place the arithmetic of the wrapper and of the library meet;
# the web runtime is the same code with the Node file access added.
#
# wasm_truehd_demo/ is a servable directory once bindings/js/dist/ is copied into it as package/, as
# wasm_ac4_demo/ is.
# ---------------------------------------------------------------------------

if(ICLFORGE_BUILD_TRUEHD)
    add_executable(iclforge_wasm_truehd truehd_bindings.cpp)
    target_link_libraries(iclforge_wasm_truehd PRIVATE iclforge::truehd iclforge::objects iclforge::warnings)
    # truehd_atmos.hpp: the object layer, which the C API and the Python module also compile in.
    target_include_directories(iclforge_wasm_truehd PRIVATE "${PROJECT_SOURCE_DIR}/libs/capi/shared")

    target_compile_options(iclforge_wasm_truehd PRIVATE "-fexceptions")
    target_link_options(iclforge_wasm_truehd PRIVATE
        "-fexceptions"
        "--bind"
        "-sMODULARIZE=1"
        "-sEXPORT_NAME=createIclForgeTruehdModule"
        "-sALLOW_MEMORY_GROWTH=1"
        "-sINITIAL_MEMORY=67108864"
        "-sMAXIMUM_MEMORY=1073741824"
        "-sENVIRONMENT=web,node"
        "-sNO_EXIT_RUNTIME=1")

    set_target_properties(iclforge_wasm_truehd PROPERTIES
        OUTPUT_NAME "iclforge_truehd"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/wasm_truehd_demo")

    add_custom_command(TARGET iclforge_wasm_truehd POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/truehd/index.html"
            "${CMAKE_CURRENT_SOURCE_DIR}/truehd/app.js"
            "${CMAKE_CURRENT_SOURCE_DIR}/common/page.css"
            "${CMAKE_CURRENT_SOURCE_DIR}/common/page.js"
            "${CMAKE_CURRENT_SOURCE_DIR}/favicon.svg"
            "${CMAKE_CURRENT_SOURCE_DIR}/favicon-32.png"
            "${CMAKE_BINARY_DIR}/bin/wasm_truehd_demo"
        COMMENT "Assembling the servable wasm_truehd_demo/ directory")
endif()

# ---------------------------------------------------------------------------
# iclforge_wasm_bench - iclforge-bench (tests/performance/bench_encoder.cpp) as a module for Node, so
# that docs/platforms/wasm.md's speed figures come from the workloads that the native series times.
# Not part of a build: `cmake --build <dir> --target iclforge_wasm_bench`, then
# `node <dir>/bin/wasm_bench/iclforge_bench.js`. Node and Chromium share V8. NODERAWFS lets it read
# testdata/audio's fixture from the disk.
# ---------------------------------------------------------------------------
if(ICLFORGE_BUILD_AC4 AND ICLFORGE_BUILD_TRUEHD)
    add_executable(iclforge_wasm_bench EXCLUDE_FROM_ALL
        "${CMAKE_SOURCE_DIR}/tests/performance/bench_encoder.cpp"
        "${CMAKE_SOURCE_DIR}/tests/performance/bench_encoder_truehd.cpp")
    target_link_libraries(iclforge_wasm_bench PRIVATE
        iclforge::ac3 iclforge::ac4 iclforge::truehd iclforge::warnings iclforge::fmt)
    target_include_directories(iclforge_wasm_bench PRIVATE "${CMAKE_SOURCE_DIR}/tests/performance")
    target_compile_definitions(iclforge_wasm_bench PRIVATE
        "ICLFORGE_SOURCE_DIR=\"${CMAKE_SOURCE_DIR}\"")
    target_compile_options(iclforge_wasm_bench PRIVATE "-fexceptions")
    target_link_options(iclforge_wasm_bench PRIVATE
        "-fexceptions"
        "-sENVIRONMENT=node"
        "-sNODERAWFS=1"
        "-sEXIT_RUNTIME=1"
        "-sALLOW_MEMORY_GROWTH=1"
        "-sSTACK_SIZE=4194304")
    set_target_properties(iclforge_wasm_bench PROPERTIES
        OUTPUT_NAME "iclforge_bench"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/wasm_bench")
endif()
