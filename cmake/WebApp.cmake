# The browser build (Emscripten, preset web-release): dualsaver.mjs + .wasm and the page from
# web/, all in <build>/site, ready for any static web server.
include(cmake/EmbedAssets.cmake)
embed_assets(${CMAKE_BINARY_DIR}/generated ${SRC})
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${SRC}/renderers/RenderSource.cpp)
set_source_files_properties(${EMBEDDED_ASSET_SOURCES} PROPERTIES OBJECT_DEPENDS "${EMBEDDED_ASSET_FILES}")
FetchContent_MakeAvailable(stb)

set(SITE_DIR ${CMAKE_BINARY_DIR}/site)
add_executable(dualsaver_web
    ${PORTABLE_CORE_SOURCES}
    ${EMBEDDED_ASSET_SOURCES}
    ${SRC}/utils/SysInfo.cpp
    ${SRC}/platform/web/HostWeb.cpp
    ${SRC}/platform/web/AssetsWeb.cpp
    ${SRC}/platform/web/DesktopWeb.cpp
    ${SRC}/platform/web/SettingsStoreWeb.cpp
    ${SRC}/platform/web/SysInfoWeb.cpp)
target_include_directories(dualsaver_web PRIVATE ${SRC} ${SRC}/core ${SRC}/gfx ${SRC}/utils ${SRC}/assets
    ${CMAKE_BINARY_DIR}/generated)
target_include_directories(dualsaver_web SYSTEM PRIVATE ${stb_SOURCE_DIR})
target_link_libraries(dualsaver_web PRIVATE dualsaver_portable)
# -msse2 maps the SSE2 paths (utils/Simd.h) to WebAssembly SIMD. RenderGraphAlgorithms uses
# HUGE_VAL, which Clang's -ffast-math would otherwise treat as undefined. The renderers' unused
# palette entries and flat array initializers warn only under Clang.
foreach(t dualsaver_portable dualsaver_web)
    target_compile_options(${t} PRIVATE -Wall -Wextra -Wno-unused-const-variable -Wno-missing-braces
        -msimd128 -msse2 $<$<CONFIG:Release>:-O2 -ffast-math -fhonor-infinities>)
endforeach()
target_link_options(dualsaver_web PRIVATE --no-entry
    -sMODULARIZE -sEXPORT_ES6 -sENVIRONMENT=web,node -sALLOW_MEMORY_GROWTH -sSTACK_SIZE=1MB
    -sEXPORTED_FUNCTIONS=_malloc -sEXPORTED_RUNTIME_METHODS=ccall,UTF8ToString,HEAPU8)
set_target_properties(dualsaver_web PROPERTIES
    OUTPUT_NAME dualsaver SUFFIX .mjs RUNTIME_OUTPUT_DIRECTORY ${SITE_DIR})

add_custom_target(dualsaver_site ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/web ${SITE_DIR}
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SRC}/assets/bad_apple.bin ${SITE_DIR}/bad_apple.bin
    COMMENT "Copying the page to ${SITE_DIR}")
add_dependencies(dualsaver_site dualsaver_web)

enable_testing()
add_test(NAME web_smoke COMMAND ${CMAKE_CROSSCOMPILING_EMULATOR} ${CMAKE_SOURCE_DIR}/tests/web_smoke.mjs ${SITE_DIR})
