# Generates AssetsEmbedded.h/.cpp for non-Windows builds: the same data dual-screensaver.rc
# embeds on Windows plus the bundled fonts, pulled in with the assembler's .incbin so large files compile quickly.
#   embed_assets(<out_dir> <src_dir>) sets EMBEDDED_ASSET_SOURCES and EMBEDDED_ASSET_FILES.
function(embed_assets out_dir src_dir)
    # Renderer sources in the order RenderSource.cpp lists them (RendererSourceAsset index).
    file(READ ${src_dir}/renderers/RenderSource.cpp source_cpp)
    string(REGEX MATCHALL "\"Render[A-Za-z0-9]+\\.cpp\"" names "${source_cpp}")

    if(APPLE)
        set(section ".const_data")
        set(prefix "_")
    else()
        set(section ".section .rodata")
        set(prefix "")
    endif()

    set(files ${src_dir}/assets/fonts/DejaVuSansMono.ttf
        ${src_dir}/assets/fonts/DejaVuSansMono-Bold.ttf
        ${src_dir}/assets/fonts/MPLUS1Code-Katakana.ttf
        ${src_dir}/assets/fonts/DejaVuSans-Latin.ttf
        ${src_dir}/assets/fonts/DejaVuSans-Bold-Latin.ttf)
    set(header "#pragma once\n#include <cstdint>\n\n")
    string(APPEND header "struct EmbeddedRange { const uint8_t* begin; const uint8_t* end; };\n\n")
    string(APPEND header "extern \"C\" const uint8_t ds_font_regular_begin[], ds_font_regular_end[];\n")
    string(APPEND header "extern \"C\" const uint8_t ds_font_bold_begin[], ds_font_bold_end[];\n")
    string(APPEND header "extern \"C\" const uint8_t ds_font_kana_begin[], ds_font_kana_end[];\n")
    string(APPEND header "extern \"C\" const uint8_t ds_font_ui_begin[], ds_font_ui_end[];\n")
    string(APPEND header "extern \"C\" const uint8_t ds_font_ui_bold_begin[], ds_font_ui_bold_end[];\n")
    set(asm "")
    set(table "")
    set(index 0)
    foreach(entry IN LISTS names)
        string(REPLACE "\"" "" name "${entry}")
        list(APPEND files ${src_dir}/renderers/${name})
        string(APPEND header "extern \"C\" const uint8_t ds_source${index}_begin[], ds_source${index}_end[];\n")
        string(APPEND table "    { ds_source${index}_begin, ds_source${index}_end },\n")
        math(EXPR index "${index} + 1")
    endforeach()
    string(APPEND header "\nconstexpr int kRendererSourceCount = ${index};\nextern const EmbeddedRange kRendererSources[kRendererSourceCount];\n")

    set(symbols ds_font_regular ds_font_bold ds_font_kana ds_font_ui ds_font_ui_bold)
    foreach(i RANGE 0 ${index})
        if(i LESS index)
            list(APPEND symbols ds_source${i})
        endif()
    endforeach()
    # The web page downloads this large file only when it is needed.
    if(NOT EMSCRIPTEN)
        list(APPEND files ${src_dir}/assets/bad_apple.bin)
        list(APPEND symbols ds_bad_apple)
        string(APPEND header "extern \"C\" const uint8_t ds_bad_apple_begin[], ds_bad_apple_end[];\n")
    endif()
    foreach(sym file IN ZIP_LISTS symbols files)
        if(EMSCRIPTEN)
            # WebAssembly: one data section per file, and every symbol needs a type and a size.
            string(APPEND asm "    \".section .rodata.${sym},\\\"\\\",@\\n.balign 16\\n.globl ${sym}_begin\\n.type ${sym}_begin,@object\\n${sym}_begin:\\n\"\n")
            string(APPEND asm "    \".incbin \\\"${file}\\\"\\n.size ${sym}_begin, .-${sym}_begin\\n\"\n")
            string(APPEND asm "    \".globl ${sym}_end\\n.type ${sym}_end,@object\\n${sym}_end:\\n.byte 0\\n.size ${sym}_end, 1\\n\"\n")
        else()
            string(APPEND asm "    \"${section}\\n.balign 16\\n.globl ${prefix}${sym}_begin\\n${prefix}${sym}_begin:\\n\"\n")
            string(APPEND asm "    \".incbin \\\"${file}\\\"\\n.globl ${prefix}${sym}_end\\n${prefix}${sym}_end:\\n.byte 0\\n\"\n")
        endif()
    endforeach()

    file(CONFIGURE OUTPUT ${out_dir}/AssetsEmbedded.h CONTENT "${header}" @ONLY)
    file(CONFIGURE OUTPUT ${out_dir}/AssetsEmbedded.cpp CONTENT
        "#include \"AssetsEmbedded.h\"\n\n__asm__(\n${asm}    \".text\\n\");\n\nconst EmbeddedRange kRendererSources[kRendererSourceCount] = {\n${table}};\n" @ONLY)
    set(EMBEDDED_ASSET_SOURCES ${out_dir}/AssetsEmbedded.cpp PARENT_SCOPE)
    set(EMBEDDED_ASSET_FILES ${files} PARENT_SCOPE)
endfunction()
