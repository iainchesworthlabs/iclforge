# Writes OUTPUT, a header with each of FILES (name=path) as an array of bytes. A string literal would
# be shorter, but MSVC's limit for one is less than sendspin.js.
set(header "// Made by apps/hearth/web/embed_page.cmake.\n#pragma once\n\nnamespace iclforge::hearth::web {\n")
foreach(file IN LISTS FILES)
    string(REGEX MATCH "^([^=]+)=(.+)$" _ "${file}")
    set(name "${CMAKE_MATCH_1}")
    file(READ "${CMAKE_MATCH_2}" bytes HEX)
    string(REGEX REPLACE "(..)" "0x\\1," bytes "${bytes}")
    # Lines of 32 bytes: some compilers refuse a very long one.
    string(REPEAT "....." 32 line)
    string(REGEX REPLACE "(${line})" "\\1\n" bytes "${bytes}")
    string(APPEND header "inline constexpr unsigned char ${name}[] = {\n${bytes}};\n")
endforeach()
file(WRITE "${OUTPUT}" "${header}}  // namespace iclforge::hearth::web\n")
