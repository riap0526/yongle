# The engine DLL (32-bit ddraw.dll) for one game. Configure with the llvm-mingw toolchain:
#   cmake -S . -B build/<game> -G "MinGW Makefiles" -DCMAKE_TOOLCHAIN_FILE=tools/cmake/llvm-mingw-i686.cmake
#         [-DENGINE_GAME=<game>]
# or simply run proxy/ddraw/build.ps1 [-Game <game>]. Each game is src/games/<game>/ with a game.cmake (its public
# name, version, settings file, game layer and the offline tests of that layer); the rest is shared. Without
# ENGINE_GAME the only game in src/games/ is used.
cmake_minimum_required(VERSION 3.25)

file(GLOB ENGINE_GAME_FILES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}/src/games ${CMAKE_CURRENT_SOURCE_DIR}/src/games/*/game.cmake)
list(TRANSFORM ENGINE_GAME_FILES REPLACE "/game.cmake$" "")
if(NOT ENGINE_GAME)
    list(LENGTH ENGINE_GAME_FILES ENGINE_GAME_COUNT)
    if(NOT ENGINE_GAME_COUNT EQUAL 1)
        message(FATAL_ERROR "Choose the game with -DENGINE_GAME=<game> (games here: ${ENGINE_GAME_FILES})")
    endif()
    set(ENGINE_GAME ${ENGINE_GAME_FILES})
endif()
if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/games/${ENGINE_GAME}/game.cmake)
    message(FATAL_ERROR "No game \"${ENGINE_GAME}\" (games here: ${ENGINE_GAME_FILES})")
endif()
set(ENGINE_GAME ${ENGINE_GAME} CACHE STRING "The game this build is for (src/games/<game>/)" FORCE)
include(src/games/${ENGINE_GAME}/game.cmake)

project(${GAME_PROJECT} VERSION ${GAME_VERSION} LANGUAGES C CXX RC)
set(ENGINE_VERSION_STRING "${PROJECT_VERSION}${GAME_VERSION_SUFFIX}")
message(STATUS "Building ddraw.dll for ${ENGINE_GAME}: ${GAME_PRODUCT} ${ENGINE_VERSION_STRING}")

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# SDL3 3.4.18, static (Zlib). Built once by tools/build/build_sdl3.ps1 into build/sdl3-i686-install.
set(SDL3_DIR "${CMAKE_CURRENT_SOURCE_DIR}/build/sdl3-i686-install/lib/cmake/SDL3" CACHE PATH "SDL3 CMake package")
find_package(SDL3 3.4.18 EXACT REQUIRED CONFIG COMPONENTS SDL3-static)

# MinHook 1.3.4 (third_party/minhook, BSD-2-Clause). Only the x86 sources.
add_library(minhook STATIC
    third_party/minhook/src/buffer.c
    third_party/minhook/src/hook.c
    third_party/minhook/src/trampoline.c
    third_party/minhook/src/hde/hde32.c
)
target_include_directories(minhook PUBLIC third_party/minhook/include)
target_compile_options(minhook PRIVATE -w)

# Dear ImGui v1.92.9b (third_party/imgui, MIT): the core and the SDL_Renderer3 backend only.
add_library(imgui STATIC
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_sdlrenderer3.cpp
)
target_include_directories(imgui PUBLIC third_party/imgui)
# No demo window; no default IME functions (they would link imm32 and act on the game's window).
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_DEMO_WINDOWS IMGUI_DISABLE_WIN32_DEFAULT_IME_FUNCTIONS)
target_compile_options(imgui PRIVATE -w -fno-exceptions)
target_link_libraries(imgui PRIVATE SDL3::SDL3-static)

# The core (src/core): shared by every game. ddraw.dll is the C proxy entry point (proxy/ddraw), the core and the
# chosen game's layer (GAME_SOURCES from its game.cmake), in this order.
set(CORE_SOURCES
    src/core/game.cpp
    src/core/log.cpp
    src/core/config.cpp
    src/core/startup.cpp
    src/core/hook/hook.cpp
    src/core/hook/relocate.cpp
    src/core/hook/layout_table.cpp
    src/core/platform/dpi.cpp
    src/core/platform/timing.cpp
    src/core/platform/files.cpp
    src/core/platform/shell_open.cpp
    src/core/platform/affinity.cpp
    src/core/platform/parallel.cpp
    src/core/platform/exe_identity.cpp
    src/core/settings/not_saved.cpp
    src/core/diag/rate_log.cpp
    src/core/sim/pace.cpp
    src/core/sim/message_list.cpp
    src/core/sim/people_room.cpp
    src/core/save/autosave.cpp
    src/core/display/virtual_display.cpp
    src/core/display/logical_size.cpp
    src/core/display/resolution_switch.cpp
    src/core/sim/panel_pause.cpp
    src/core/display/framed_screens.cpp
    src/core/display/framing.cpp
    src/core/display/map_screen.cpp
    src/core/display/city_layout.cpp
    src/core/display/window_move.cpp
    src/core/ui/info_window.cpp
    src/core/ui/notice.cpp
    src/core/ui/notice_text.cpp
    src/core/display/moved_rect.cpp
    src/core/display/scaled_rect.cpp
    src/core/display/city_zoom.cpp
    src/core/display/preview_colors.cpp
    src/core/display/city_strips.cpp
    src/core/display/common_sizes.cpp
    src/core/capture/screenshot.cpp
    src/core/capture/big_picture.cpp
    src/core/capture/png_stream.cpp
    src/core/capture/city_picture.cpp
    src/core/diag/guard.cpp
    src/core/diag/report.cpp
    src/core/diag/state_line.cpp
    src/core/diag/perf.cpp
    src/core/diag/environment.cpp
    src/core/diag/stall.cpp
    src/core/diag/autorun.cpp
    src/core/diag/trace.cpp
    src/core/diag/background.cpp
    src/core/reimpl/reimpl.cpp
    src/core/diag/present_mode.cpp
    src/core/diag/present_mode_tracker.cpp
    src/core/diag/screen_programs.cpp
    src/core/diag/window_background.cpp
    src/core/assets/sg3.cpp
    src/core/assets/image_file.cpp
    src/core/output/sdl_output.cpp
    src/core/ddraw/ddraw_log.cpp
    src/core/ddraw/ddraw_wrap.cpp
    src/core/ddraw/ddraw_emu.cpp
    src/core/ddraw/surface_memory.cpp
    src/core/scroll/smooth_scroll.cpp
    src/core/scroll/camera.cpp
    src/core/scroll/drag.cpp
    src/core/scroll/drag_system.cpp
    src/core/scroll/picture.cpp
    src/core/scroll/zoom.cpp
    src/core/sound/master_volume.cpp
    src/core/sound/sound.cpp
    src/core/sound/ambient_rate.cpp
    src/core/sound/layer1.cpp
    src/core/ui/panel.cpp
    src/core/ui/hotkey.cpp
    src/core/input/ime.cpp
    src/core/input/keys.cpp
    src/core/options/window.cpp
    src/core/options/menu.cpp
    src/core/options/pause_menu.cpp
    src/core/options/replay.cpp
    src/core/options/menu_text.cpp
    src/core/options/option_text.cpp
    src/core/options/language_row.cpp
    src/core/options/credits_page.cpp
    src/core/options/language_check.cpp
    src/core/options/game_options.cpp
    src/core/options/display_dialog.cpp
    src/core/options/setting_rows.cpp
    src/core/options/updates.cpp
    src/core/options/hotkeys_page.cpp
    src/core/options/options_host.cpp
    src/core/options/save_files.cpp
    src/core/options/save_window.cpp
    src/core/options/save_host.cpp
    src/core/options/save_minimap.cpp
    src/core/options/save_minimap_sg3.cpp
    src/core/options/save_preview_loader.cpp
    src/core/save/svx.cpp
    src/core/save/svx_files.cpp
    src/core/save/replace.cpp
    src/core/save/file_names.cpp
    src/core/save/plain_name.cpp
    src/core/save/mission_start.cpp
    src/core/ui/scroll_repeat.cpp
    src/core/ui/map_right_click.cpp
    src/core/ui/dropdown_hit.cpp
    src/core/ui/message_rows.cpp
    src/core/ui/box_close.cpp
    src/core/ui/side_extras.cpp
    src/core/ui/side_rows.cpp
    src/core/ui/settings_view.cpp
    src/core/ui/perf_view.cpp
    src/core/settings/settings.cpp
    src/core/settings/ini_text.cpp
    src/core/settings/intro_movie.cpp
    src/core/lang/eng_check.cpp
    src/core/lang/text_room.cpp
    src/core/lang/check.cpp
    src/core/lang/pack.cpp
    src/core/lang/originals.cpp
    src/core/lang/player_names.cpp
    src/core/lang/game_texts.cpp
    src/core/lang/names.cpp
    src/core/lang/strings.cpp
    src/core/lang/convert.cpp
    src/core/lang/hooks.cpp
    src/core/lang/change.cpp
    src/core/lang/setting.cpp
    src/core/lang/glyphs.cpp
    src/core/lang/made_letters.cpp
    src/core/lang/font_text.cpp
    src/core/lang/name_text.cpp
    src/core/lang/text_lines.cpp
    src/core/lang/text_cut.cpp
    src/core/lang/message_text.cpp
    src/core/lang/date_order.cpp
    src/core/lang/text_record.cpp
    src/core/lang/cjk/utf8.cpp
    src/core/lang/cjk/font_file.cpp
    src/core/lang/cjk/face.cpp
    src/core/lang/cjk/font_set.cpp
    src/core/lang/cjk/text.cpp
    src/core/lang/cjk/draw.cpp
)
# core/options/save_host and what it needs, for the offline tests that build it (with a game layer or a fake one).
set(SAVE_HOST_SOURCES src/core/options/save_host.cpp src/core/options/save_window.cpp src/core/options/save_files.cpp
    src/core/options/save_preview_loader.cpp src/core/options/save_minimap.cpp src/core/options/save_minimap_sg3.cpp
    src/core/assets/sg3.cpp src/core/platform/affinity.cpp src/core/save/replace.cpp)
add_library(ddraw SHARED proxy/ddraw/ddraw.c proxy/ddraw/ddraw.def ${CORE_SOURCES} ${GAME_SOURCES})
# Augustus code (AGPL-3.0): third_party/augustus/README.md. Compiled as part of the DLL.
add_library(augustus_core STATIC third_party/augustus/src/core/speed.c)
target_include_directories(augustus_core PUBLIC third_party/augustus/src)
# Julius code (AGPL-3.0): third_party/julius/README.md. PKWARE DCL decompression (Zeus's saves, the save preview) and
# the autosave's faster compression. zip_fast.c includes zip.c (it uses zip.c's static bit writer), so it is the one
# compiled.
add_library(julius_zip STATIC third_party/julius/src/core/zip_fast.c)
target_include_directories(julius_zip PRIVATE third_party/julius/shim PUBLIC third_party/julius/src)
# zlib decompression: stb_image's decoder from SDL 3.4.18's source (third_party/stb, public domain / MIT; Emperor's
# saves, the save preview). Only SDL's headers are used (its integer types).
add_library(zlib_inflate STATIC src/core/options/zlib_inflate.c)
target_include_directories(zlib_inflate PRIVATE src third_party/stb)
target_link_libraries(zlib_inflate PRIVATE SDL3::SDL3-static)
# PNG encoding with a chosen level: miniz from SDL 3.4.18 (third_party/miniz, public domain).
add_library(png_encode STATIC src/core/capture/png_encode.c)
target_include_directories(png_encode PRIVATE src third_party/miniz)
target_link_libraries(png_encode PRIVATE SDL3::SDL3-static)
set_target_properties(ddraw PROPERTIES PREFIX "" OUTPUT_NAME "ddraw")
target_include_directories(ddraw PRIVATE src)
target_compile_options(ddraw PRIVATE
    -Wall -Wextra
    # DWARF for our own sources (does not change the generated code): ddraw.dbg.dll keeps it, ddraw.syms is made
    # from it (tools/build/make_syms.py), and ddraw.dll is stripped.
    -g
    # No C++ exception may cross into the game.
    $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>
)
# Static C++ runtime: the DLL depends only on system DLLs (and the UCRT API set).
target_link_options(ddraw PRIVATE -static -Wl,--subsystem,windows)
target_link_libraries(ddraw PRIVATE minhook augustus_core julius_zip zlib_inflate png_encode imgui SDL3::SDL3-static
                      dxguid user32 gdi32 winmm)
# Debug information: ddraw.dbg.dll keeps the DWARF (for llvm-symbolizer), ddraw.syms is the table the
# exception log reads (function and source line for addresses in our DLL; tools/build/make_syms.py), and ddraw.dll
# itself is stripped of the debug sections (the code is the same).
find_program(PYTHON_EXE python REQUIRED)
set(LLVM_BIN "${LLVM_MINGW_ROOT}/bin")
add_custom_command(TARGET ddraw POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:ddraw> ${CMAKE_CURRENT_BINARY_DIR}/ddraw.dbg.dll
    COMMAND ${PYTHON_EXE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/build/make_syms.py ${LLVM_BIN}/llvm-objdump.exe
            ${CMAKE_CURRENT_BINARY_DIR}/ddraw.dbg.dll ${CMAKE_CURRENT_BINARY_DIR}/ddraw.syms
    COMMAND ${LLVM_BIN}/llvm-strip.exe --strip-debug $<TARGET_FILE:ddraw>
    VERBATIM)
# The version: in the code (log, panel) and as the DLL's version resource.
target_compile_definitions(ddraw PRIVATE ENGINE_VERSION="${ENGINE_VERSION_STRING}")
configure_file(proxy/ddraw/version.rc.in ${CMAKE_CURRENT_BINARY_DIR}/version.rc @ONLY)
target_sources(ddraw PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/version.rc)
# The game's settings file (GAME_INI_SOURCE), copied next to the DLL (copy both into the game's folder)
# and embedded in the DLL (core::settings::SetTemplate), so an older file's descriptions are brought up to date at
# start-up; editing the file re-runs this (configure_file makes it a configure input).
get_filename_component(GAME_INI_NAME ${GAME_INI_SOURCE} NAME)
configure_file(${GAME_INI_SOURCE} ${CMAKE_CURRENT_BINARY_DIR}/${GAME_INI_NAME} COPYONLY)
file(READ ${GAME_INI_SOURCE} GAME_INI_TEMPLATE)
string(FIND "${GAME_INI_TEMPLATE}" ")engine_ini\"" GAME_INI_DELIM)
if(NOT GAME_INI_DELIM EQUAL -1)
    message(FATAL_ERROR "${GAME_INI_NAME} contains the raw string delimiter )engine_ini\"")
endif()
configure_file(tools/cmake/ini_template.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/ini_template.h @ONLY)
target_include_directories(ddraw PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)

# Our own texts and their translations, for the offline tests below: a test that shows none takes nothing from it.
# With a language's own fonts (stb_truetype is the copy Dear ImGui brings, the header only).
add_library(language_texts STATIC src/core/lang/strings.cpp src/core/lang/convert.cpp src/core/lang/cjk/utf8.cpp
    src/core/lang/cjk/font_file.cpp src/core/lang/cjk/face.cpp src/core/lang/cjk/font_set.cpp src/core/lang/cjk/text.cpp
    src/core/lang/cjk/draw.cpp src/core/lang/font_text.cpp src/core/lang/name_text.cpp src/core/lang/text_lines.cpp src/core/lang/text_cut.cpp src/core/lang/message_text.cpp src/core/lang/text_record.cpp
    src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(language_texts PRIVATE src third_party/imgui)
link_libraries(language_texts)
# The names of save files, the same way.
add_library(save_names STATIC src/core/save/file_names.cpp src/core/save/plain_name.cpp src/core/log.cpp)
target_include_directories(save_names PRIVATE src)
target_link_libraries(save_names PRIVATE language_texts)
link_libraries(save_names)

# Smoke test that loads a ddraw.dll by path and calls DirectDrawCreate (not the game).
add_executable(test_load proxy/ddraw/test_load.c)
target_link_options(test_load PRIVATE -static)

# Offline test of the wrapper: drives a ddraw.dll the way Emperor does, in windowed (DDSCL_NORMAL) mode.
add_executable(test_wrap proxy/ddraw/test_wrap.cpp)
target_link_options(test_wrap PRIVATE -static)
target_link_libraries(test_wrap PRIVATE dxguid)

# Offline test of the start-up path: imports DirectDrawCreate statically like Emperor.exe (through the
# toolchain's libddraw.a, which names DDRAW.dll), so the ddraw.dll in its directory loads before its entry point.
add_executable(test_entry proxy/ddraw/test_entry.cpp)
target_link_options(test_entry PRIVATE -static)
target_link_libraries(test_entry PRIVATE "-l:libddraw.a")
add_dependencies(test_entry ddraw)

# Offline test of the emulated DirectDraw (not the game): drives it the way Emperor does in fullscreen mode
# (mode set, primary + 16-bit back buffer, Lock/Blt/BltFast/colorfill, the virtual display hooks).
add_executable(test_emu proxy/ddraw/test_emu.cpp)
target_link_options(test_emu PRIVATE -static)
target_link_libraries(test_emu PRIVATE dxguid minhook)

# Offline test of core/scroll (the smooth scroller on Augustus's speed easing).
add_executable(test_scroll proxy/ddraw/test_scroll.cpp src/core/scroll/smooth_scroll.cpp)
target_include_directories(test_scroll PRIVATE src)
target_link_options(test_scroll PRIVATE -static)
target_link_libraries(test_scroll PRIVATE augustus_core winmm)

# Offline test of core/scroll/camera: smooth scrolling's camera on a fake game (shared by both games).
add_executable(test_camera proxy/ddraw/test_camera.cpp src/core/scroll/camera.cpp src/core/scroll/smooth_scroll.cpp
    src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(test_camera PRIVATE src)
target_link_options(test_camera PRIVATE -static)
target_link_libraries(test_camera PRIVATE augustus_core winmm)

# Offline test of core/sim/frame_timers: the games' frame timers after a long uptime.
add_executable(test_frame_timers proxy/ddraw/test_frame_timers.cpp)
target_include_directories(test_frame_timers PRIVATE src)
target_link_options(test_frame_timers PRIVATE -static)

# Offline test of core/sound/ambient_rate: the ambient sounds' N for a rate per second (written for Yongle; in the core
# since Pericles uses it too).
add_executable(test_ambient proxy/ddraw/test_ambient.cpp src/core/sound/ambient_rate.cpp)
target_include_directories(test_ambient PRIVATE src)
target_link_options(test_ambient PRIVATE -static)

# Offline test of core/sound: the master volume and the pause while switched away on fake Miles functions and a fake
# game.
add_executable(test_sound proxy/ddraw/test_sound.cpp src/core/sound/sound.cpp src/core/sound/master_volume.cpp src/core/diag/background.cpp
    src/core/sound/ambient_rate.cpp src/core/sound/layer1.cpp src/core/config.cpp src/core/log.cpp
    src/core/diag/guard.cpp src/core/platform/files.cpp src/core/hook/hook.cpp
    src/core/settings/settings.cpp src/core/settings/ini_text.cpp src/core/ui/hotkey.cpp src/core/game.cpp)
target_include_directories(test_sound PRIVATE src)
target_link_options(test_sound PRIVATE -static)
target_link_libraries(test_sound PRIVATE minhook)

# Offline test of core/input/keys: the key bindings on a fake game and a fake system (the game's own posted F6/F7, the
# options and Esc callbacks, Alt characters, the editor's actions, a fault).
add_executable(test_keys proxy/ddraw/test_keys.cpp src/core/input/keys.cpp src/core/config.cpp src/core/log.cpp
    src/core/diag/guard.cpp src/core/platform/files.cpp src/core/hook/hook.cpp src/core/settings/settings.cpp
    src/core/settings/ini_text.cpp src/core/ui/hotkey.cpp src/core/game.cpp)
target_include_directories(test_keys PRIVATE src)
target_link_options(test_keys PRIVATE -static)
target_link_libraries(test_keys PRIVATE minhook)

# Offline test of core/sound/layer1: the layer-1 ambient sounds (the file's lines, the flight, the mix, the player on
# fake Miles functions and a fake game).
add_executable(test_layer1 proxy/ddraw/test_layer1.cpp src/core/sound/layer1.cpp src/core/sound/sound.cpp
    src/core/sound/master_volume.cpp src/core/diag/background.cpp src/core/sound/ambient_rate.cpp src/core/config.cpp src/core/log.cpp
    src/core/diag/guard.cpp src/core/platform/files.cpp src/core/hook/hook.cpp src/core/settings/settings.cpp
    src/core/settings/ini_text.cpp src/core/ui/hotkey.cpp src/core/game.cpp)
target_include_directories(test_layer1 PRIVATE src)
target_link_options(test_layer1 PRIVATE -static)
target_link_libraries(test_layer1 PRIVATE minhook)

# Offline test of core/scroll/drag: middle-button drag scrolling on a fake game and a fake system
# (shared by both games).
add_executable(test_drag proxy/ddraw/test_drag.cpp src/core/scroll/drag.cpp src/core/scroll/camera.cpp
    src/core/scroll/smooth_scroll.cpp src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(test_drag PRIVATE src)
target_link_options(test_drag PRIVATE -static)
target_link_libraries(test_drag PRIVATE augustus_core winmm)

# Offline test of core/scroll/picture: smooth scrolling's picture on a fake game.
add_executable(test_picture proxy/ddraw/test_picture.cpp src/core/scroll/picture.cpp src/core/scroll/camera.cpp
    src/core/scroll/smooth_scroll.cpp src/core/display/city_zoom.cpp src/core/diag/perf.cpp
    src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(test_picture PRIVATE src)
target_link_options(test_picture PRIVATE -static)
target_link_libraries(test_picture PRIVATE augustus_core winmm)

# Offline test of core/scroll/zoom: the city's zoom on a fake game.
add_executable(test_zoom proxy/ddraw/test_zoom.cpp src/core/scroll/zoom.cpp src/core/scroll/picture.cpp
    src/core/scroll/camera.cpp src/core/scroll/smooth_scroll.cpp src/core/display/city_zoom.cpp
    src/core/display/scaled_rect.cpp src/core/platform/parallel.cpp src/core/platform/affinity.cpp
    src/core/diag/environment.cpp src/core/platform/files.cpp src/core/game.cpp
    src/core/diag/perf.cpp src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(test_zoom PRIVATE src)
target_link_options(test_zoom PRIVATE -static)
target_link_libraries(test_zoom PRIVATE augustus_core winmm)

# Offline test of core/capture/city_picture: the city and minimap pictures on a fake game.
add_executable(test_city_picture_core proxy/ddraw/test_city_picture_core.cpp src/core/capture/city_picture.cpp
    src/core/capture/big_picture.cpp src/core/capture/png_stream.cpp src/core/display/city_strips.cpp
    src/core/ui/notice_text.cpp src/core/ui/hotkey.cpp src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(test_city_picture_core PRIVATE src)
target_link_options(test_city_picture_core PRIVATE -static)
target_link_libraries(test_city_picture_core PRIVATE png_encode)

# Offline test of core/display/logical_size (the display scale rules).
add_executable(test_logical proxy/ddraw/test_logical.cpp src/core/display/logical_size.cpp)
target_include_directories(test_logical PRIVATE src)
target_link_options(test_logical PRIVATE -static)

# Offline test of core/display/common_sizes (the panel's list of common sizes).
add_executable(test_common_sizes proxy/ddraw/test_common_sizes.cpp src/core/display/common_sizes.cpp)
target_include_directories(test_common_sizes PRIVATE src)
target_link_options(test_common_sizes PRIVATE -static)

# Offline test of core/display/framing (the framed full-screen picture geometry).
add_executable(test_framing proxy/ddraw/test_framing.cpp src/core/display/framing.cpp)
target_include_directories(test_framing PRIVATE src)
target_link_options(test_framing PRIVATE -static)

# Offline test of core/display/tile_layout: the shared tile walkers give the tiles, places and order of the copies they
# replaced (Yongle's options window painter, core/display/framed_screens).
add_executable(test_tile_layout proxy/ddraw/test_tile_layout.cpp src/core/display/framing.cpp)
target_include_directories(test_tile_layout PRIVATE src)
target_link_options(test_tile_layout PRIVATE -static)

# Offline test of core/display/moved_rect (a rectangle shown elsewhere; guard pages around every buffer).
add_executable(test_moved_rect proxy/ddraw/test_moved_rect.cpp src/core/display/moved_rect.cpp)
target_include_directories(test_moved_rect PRIVATE src)
target_link_options(test_moved_rect PRIVATE -static)

# Offline test of core/display/city_layout (spare rows, tiling, the sidebar filler's pixels).
add_executable(test_city_layout proxy/ddraw/test_city_layout.cpp src/core/display/city_layout.cpp
    src/core/ddraw/surface_memory.cpp src/core/log.cpp)
target_include_directories(test_city_layout PRIVATE src)
target_link_options(test_city_layout PRIVATE -static)

# Offline test of core/display/scaled_rect (the China map's scaling, mouse mapping and backdrop).
# Offline test of core/display/city_zoom and the shrinking in core/display/scaled_rect:
# the zoom limit for map and screen sizes, the cap, averaged and nearest shrinking.
add_executable(test_city_zoom proxy/ddraw/test_city_zoom.cpp src/core/display/city_zoom.cpp src/core/diag/environment.cpp
    src/core/platform/files.cpp
    src/core/display/scaled_rect.cpp src/core/platform/parallel.cpp src/core/platform/affinity.cpp
    src/core/diag/guard.cpp src/core/log.cpp src/core/game.cpp)
target_include_directories(test_city_zoom PRIVATE src)
target_link_options(test_city_zoom PRIVATE -static)

# Offline test of core/platform/parallel: a worker that is late, one that never finishes, a piece of the caller's own
# that fails. The test includes parallel.cpp itself.
add_executable(test_parallel proxy/ddraw/test_parallel.cpp src/core/diag/environment.cpp src/core/platform/files.cpp
    src/core/platform/affinity.cpp src/core/diag/guard.cpp src/core/log.cpp src/core/game.cpp)
target_include_directories(test_parallel PRIVATE src)
target_link_options(test_parallel PRIVATE -static)

add_executable(test_scaled_rect proxy/ddraw/test_scaled_rect.cpp src/core/display/scaled_rect.cpp)
target_include_directories(test_scaled_rect PRIVATE src)
target_link_options(test_scaled_rect PRIVATE -static)

# Offline test of core/ddraw/surface_memory (spare rows with a canary, guard pages).
add_executable(test_surface_memory proxy/ddraw/test_surface_memory.cpp src/core/ddraw/surface_memory.cpp
    src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(test_surface_memory PRIVATE src)
target_link_options(test_surface_memory PRIVATE -static)

# Offline test of core/diag/report (frame check, window events, report numbers).
add_executable(test_report proxy/ddraw/test_report.cpp src/core/diag/report.cpp src/core/log.cpp)
target_include_directories(test_report PRIVATE src)
target_link_options(test_report PRIVATE -static)

# core/platform/exe_identity: SHA-256, the exe's log line and the notice for an untested exe (no game, no DLL).
add_executable(test_exe_identity proxy/ddraw/test_exe_identity.cpp src/core/platform/exe_identity.cpp
    src/core/log.cpp src/core/game.cpp)
target_include_directories(test_exe_identity PRIVATE src)
target_link_options(test_exe_identity PRIVATE -static)

# Offline test of core/diag/perf (where the time goes).
add_executable(test_perf proxy/ddraw/test_perf.cpp src/core/diag/perf.cpp)
target_include_directories(test_perf PRIVATE src)
target_link_options(test_perf PRIVATE -static)

# Offline test of core/platform/affinity: scenarios in child processes put on
# one processor; the last one starts test_emu.exe (the DLL) on one processor.
add_executable(test_affinity proxy/ddraw/test_affinity.cpp src/core/platform/affinity.cpp src/core/diag/guard.cpp
    src/core/log.cpp)
target_include_directories(test_affinity PRIVATE src)
target_link_options(test_affinity PRIVATE -static)
add_dependencies(test_affinity ddraw test_emu)

# Offline test of core/diag/environment: start-up lines, processor time, resources.
add_executable(test_env proxy/ddraw/test_env.cpp src/core/diag/environment.cpp src/core/log.cpp src/core/platform/files.cpp
    src/core/platform/affinity.cpp src/core/diag/guard.cpp src/core/game.cpp)
target_include_directories(test_env PRIVATE src)
target_link_options(test_env PRIVATE -static)

# Offline test of core/diag/guard (exception log, feature guards).
add_executable(test_stall proxy/ddraw/test_stall.cpp src/core/diag/stall.cpp src/core/diag/guard.cpp src/core/log.cpp
    src/core/platform/affinity.cpp)
target_include_directories(test_stall PRIVATE src)
target_link_options(test_stall PRIVATE -static)

# Offline test of core/diag/background (the smoke test's background mode, the input kept from the game; the DLL in a
# child process).
add_executable(test_background proxy/ddraw/test_background.cpp src/core/diag/background.cpp src/core/log.cpp)
target_include_directories(test_background PRIVATE src)
target_link_options(test_background PRIVATE -static)

# Offline test of core/diag/autorun (the unattended smoke test's script and steps, on a fake game and clock).
add_executable(test_autorun proxy/ddraw/test_autorun.cpp src/core/diag/autorun.cpp src/core/diag/guard.cpp
    src/core/log.cpp src/core/platform/affinity.cpp src/core/diag/trace.cpp src/core/diag/background.cpp src/core/platform/exe_identity.cpp
    src/core/game.cpp)
target_include_directories(test_autorun PRIVATE src)
target_link_options(test_autorun PRIVATE -static)

# Offline test of core/diag/trace (the tick trace: the hash, the file, the records, pokes and snapshots, a fault).
add_executable(test_trace proxy/ddraw/test_trace.cpp src/core/diag/trace.cpp src/core/diag/background.cpp src/core/diag/guard.cpp
    src/core/log.cpp src/core/platform/affinity.cpp src/core/platform/exe_identity.cpp src/core/game.cpp)
target_include_directories(test_trace PRIVATE src)
target_link_options(test_trace PRIVATE -static)

# Offline test of core/hook/hook: a hook in and out, one that cannot be enabled, one that cannot be made.
add_executable(test_hook proxy/ddraw/test_hook.cpp src/core/hook/hook.cpp src/core/log.cpp)
target_include_directories(test_hook PRIVATE src)
target_link_options(test_hook PRIVATE -static)
target_link_libraries(test_hook PRIVATE minhook)

# Offline test of what is added to MinHook: which threads it stops for a hook. The test includes hook.c itself, so the
# library is not linked.
add_executable(test_hook_threads proxy/ddraw/test_hook_threads.c third_party/minhook/src/buffer.c
    third_party/minhook/src/trampoline.c third_party/minhook/src/hde/hde32.c)
target_include_directories(test_hook_threads PRIVATE third_party/minhook/include)
target_compile_options(test_hook_threads PRIVATE -w)
target_link_options(test_hook_threads PRIVATE -static)

# Offline test of core/reimpl (replaced functions: the environment, the entries, the comparison of pure and stateful
# functions, the audit, count-only, the scan, the report; fake game functions in this test).
add_executable(test_reimpl proxy/ddraw/test_reimpl.cpp src/core/reimpl/reimpl.cpp src/core/hook/hook.cpp
    src/core/diag/guard.cpp src/core/diag/trace.cpp src/core/diag/background.cpp src/core/log.cpp
    src/core/platform/affinity.cpp src/core/platform/exe_identity.cpp src/core/game.cpp src/core/ui/notice_text.cpp)
target_include_directories(test_reimpl PRIVATE src)
target_link_options(test_reimpl PRIVATE -static)
target_link_libraries(test_reimpl PRIVATE minhook)

# Offline test of core/diag/present_mode (the bookkeeping, the report; the not-Direct3D-11 path), the screen
# programs list and the window background test color.
add_executable(test_present_mode proxy/ddraw/test_present_mode.cpp src/core/diag/present_mode.cpp
    src/core/diag/present_mode_tracker.cpp src/core/diag/screen_programs.cpp src/core/diag/window_background.cpp
    src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(test_present_mode PRIVATE src)
target_link_options(test_present_mode PRIVATE -static)
target_link_libraries(test_present_mode PRIVATE dxguid user32 gdi32)

# Offline test of the screenshot writer: the queue limit and the processor time per picture.
add_executable(test_screenshot proxy/ddraw/test_screenshot.cpp src/core/capture/screenshot.cpp src/core/platform/files.cpp
    src/core/capture/big_picture.cpp src/core/capture/png_stream.cpp
    src/core/diag/environment.cpp src/core/log.cpp src/core/platform/affinity.cpp src/core/diag/guard.cpp src/core/game.cpp)
target_include_directories(test_screenshot PRIVATE src)
target_link_options(test_screenshot PRIVATE -static)
target_link_libraries(test_screenshot PRIVATE png_encode SDL3::SDL3-static)

# Offline test of the city picture's parts: the strips, the PNG written a row at a
# time (read back with SDL).
add_executable(test_city_picture proxy/ddraw/test_city_picture.cpp src/core/display/city_strips.cpp
    src/core/capture/big_picture.cpp src/core/capture/png_stream.cpp src/core/log.cpp)
target_include_directories(test_city_picture PRIVATE src)
target_link_options(test_city_picture PRIVATE -static)
target_link_libraries(test_city_picture PRIVATE png_encode SDL3::SDL3-static)

# Offline test of the log's size limit at start-up.
add_executable(test_log proxy/ddraw/test_log.cpp src/core/log.cpp)
target_include_directories(test_log PRIVATE src)
target_link_options(test_log PRIVATE -static)

add_executable(test_guard proxy/ddraw/test_guard.cpp src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(test_guard PRIVATE src)
target_link_options(test_guard PRIVATE -static)
target_compile_options(test_guard PRIVATE -g)
add_custom_command(TARGET test_guard POST_BUILD
    COMMAND ${PYTHON_EXE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/build/make_syms.py ${LLVM_BIN}/llvm-objdump.exe
            $<TARGET_FILE:test_guard> ${CMAKE_CURRENT_BINARY_DIR}/test_guard.syms
    VERBATIM)

# Offline test of core/ui/notice: the queue of our messages for the game's notice boxes on a fake game layer
# (shared by both games).
add_executable(test_notice proxy/ddraw/test_notice.cpp src/core/ui/notice.cpp src/core/ui/notice_text.cpp
    src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(test_notice PRIVATE src)
target_link_options(test_notice PRIVATE -static)

# Offline test of core/options/pause_menu: the pause menu on a fake game layer (input, drawing, the pending item,
# confirmations, a fault in the game layer's callback).
add_executable(test_pause_menu proxy/ddraw/test_pause_menu.cpp src/core/options/pause_menu.cpp
    src/core/options/replay.cpp src/core/options/menu_text.cpp
    src/core/options/menu.cpp src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(test_pause_menu PRIVATE src)
target_link_options(test_pause_menu PRIVATE -static)

# Offline test of core/options/options_host: the options window in a game on a fake game layer (opening, drawing
# where allowed, Hotkeys over the window, Apply after it, the options key, a right click, Options from the pause menu,
# an error while drawing).
add_executable(test_options_host proxy/ddraw/test_options_host.cpp src/core/options/options_host.cpp
    src/core/options/window.cpp src/core/options/menu.cpp src/core/options/pause_menu.cpp src/core/options/menu_text.cpp
    ${SAVE_HOST_SOURCES}
    src/core/ui/notice_text.cpp src/core/ui/hotkey.cpp src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(test_options_host PRIVATE src)
target_link_options(test_options_host PRIVATE -static)

# Offline test of core/options/save_host: the save window in a game on a fake game layer, through the options window's
# input slot (opening, the hand-over to the game, a declined save, a file gone, Cancel, the sort setting, an error).
add_executable(test_save_host proxy/ddraw/test_save_host.cpp src/core/options/options_host.cpp
    src/core/options/window.cpp src/core/options/menu.cpp src/core/options/pause_menu.cpp src/core/options/menu_text.cpp
    ${SAVE_HOST_SOURCES}
    src/core/ui/notice_text.cpp src/core/ui/hotkey.cpp src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(test_save_host PRIVATE src)
target_link_options(test_save_host PRIVATE -static)

# Offline test of core/options/hotkeys_page: the Hotkeys window's page from a fake action table and the debug panel's
# note on a key in use.
add_executable(test_hotkeys_page proxy/ddraw/test_hotkeys_page.cpp src/core/options/hotkeys_page.cpp
    src/core/options/setting_rows.cpp src/core/options/option_text.cpp src/core/options/menu_text.cpp
    src/core/input/keys.cpp src/core/settings/settings.cpp src/core/settings/ini_text.cpp src/core/ui/hotkey.cpp
    src/core/diag/guard.cpp src/core/log.cpp src/core/platform/files.cpp src/core/game.cpp)
target_include_directories(test_hotkeys_page PRIVATE src)
target_link_options(test_hotkeys_page PRIVATE -static)

# Offline test of core/ui/scroll_repeat: held scroll arrows at 20 lines a second on a fake of the games' buttons
# function (a click one line, two scroll bars in a pass, types put back).
add_executable(test_scroll_repeat proxy/ddraw/test_scroll_repeat.cpp src/core/ui/scroll_repeat.cpp)
target_include_directories(test_scroll_repeat PRIVATE src)
target_link_options(test_scroll_repeat PRIVATE -static)

# Offline test of core/ui/dropdown_hit: the drop-down hit test fixed in place, on executable code of our own laid out as
# the games' sites (refused sites, the redirected call, the open menu's group, a fault putting the game's bytes back).
add_executable(test_dropdown_hit proxy/ddraw/test_dropdown_hit.cpp src/core/ui/dropdown_hit.cpp
    src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(test_dropdown_hit PRIVATE src)
target_link_options(test_dropdown_hit PRIVATE -static)

# Offline test of core/ui/map_right_click's rule: every sequence of a few input passes against the rule written another
# way (no game, no DLL).
add_executable(test_map_right_click proxy/ddraw/test_map_right_click.cpp)
target_include_directories(test_map_right_click PRIVATE src)
target_link_options(test_map_right_click PRIVATE -static)

# Offline test of core/ui/message_rows: the games' wrapping of a message, whether it fits above the box's bottom, the
# message under a row (no game, no DLL).
add_executable(test_message_rows proxy/ddraw/test_message_rows.cpp src/core/ui/message_rows.cpp)
target_include_directories(test_message_rows PRIVATE src)
target_link_options(test_message_rows PRIVATE -static)

# Offline test of core/ui/box_close: a window closed while a message box is open, on a window procedure and loops written
# as the games' (no game, no DLL).
add_executable(test_box_close proxy/ddraw/test_box_close.cpp src/core/ui/box_close.cpp src/core/diag/guard.cpp
    src/core/log.cpp)
target_include_directories(test_box_close PRIVATE src)
target_link_options(test_box_close PRIVATE -static)

# Offline test of core/ui/side_extras: the speed and the pause button below the side panel on a fake game: what fits at
# every height, what is drawn is what is clicked, drawn again only on a change, automatic runs, a fault; and the rows under
# them (core/ui/side_rows) against what the approved mockups show at every height (no game, no DLL).
add_executable(test_side_extras proxy/ddraw/test_side_extras.cpp src/core/ui/side_extras.cpp src/core/ui/side_rows.cpp
    src/core/options/menu_text.cpp src/core/diag/guard.cpp src/core/diag/perf.cpp src/core/log.cpp)
target_include_directories(test_side_extras PRIVATE src)
target_link_options(test_side_extras PRIVATE -static)

# Offline test of core/ddraw/ddraw_log's counters: which calls are logged, and that none is again after very many calls
# (no game, no DLL).
add_executable(test_ddraw_log proxy/ddraw/test_ddraw_log.cpp src/core/ddraw/ddraw_log.cpp src/core/log.cpp)
target_include_directories(test_ddraw_log PRIVATE src)
target_link_options(test_ddraw_log PRIVATE -static)
target_link_libraries(test_ddraw_log PRIVATE dxguid)

# Offline test of core/sim/message_list: a full message list with the oldest message removed, on both games' layouts
# with fake game functions (shared by both games).
add_executable(test_message_list proxy/ddraw/test_message_list.cpp src/core/sim/message_list.cpp
    src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(test_message_list PRIVATE src)
target_link_options(test_message_list PRIVATE -static)

# Offline test of core/save/autosave: how often, older copies, the predicted file, the faster compression and the block
# writer on both games' rules with a fake game (shared by both games). test_autosave_zip.c compiles zip_fast.c with a
# check of every copy it writes, in place of julius_zip.
add_library(test_autosave_zip OBJECT proxy/ddraw/test_autosave_zip.c)
target_include_directories(test_autosave_zip PRIVATE third_party/julius/shim third_party/julius/src)
add_executable(test_autosave proxy/ddraw/test_autosave.cpp $<TARGET_OBJECTS:test_autosave_zip>
    src/core/save/autosave.cpp src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(test_autosave PRIVATE src third_party/julius/src)
target_link_options(test_autosave PRIVATE -static)

# Offline test of core/display/preview_colors: the colorblind mode's preview colors with fake drawing functions, hooked for
# real (shared by both games).
add_executable(test_preview_colors proxy/ddraw/test_preview_colors.cpp src/core/display/preview_colors.cpp
    src/core/hook/hook.cpp src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(test_preview_colors PRIVATE src)
target_link_options(test_preview_colors PRIVATE -static)
target_link_libraries(test_preview_colors PRIVATE minhook)

# The chosen game's own offline tests (game_add_tests in its game.cmake).
game_add_tests()

# Offline test of core/assets/sg3 on the player's own image pack (compared with a Python reader's hashes).
add_executable(test_sg3 proxy/ddraw/test_sg3.cpp src/core/assets/sg3.cpp src/core/log.cpp)
target_include_directories(test_sg3 PRIVATE src)
target_link_options(test_sg3 PRIVATE -static)

# Offline test of core/platform/files: where our files go, with fake and real probes.
add_executable(test_files proxy/ddraw/test_files.cpp src/core/platform/files.cpp src/core/log.cpp src/core/game.cpp)
target_include_directories(test_files PRIVATE src)
target_link_options(test_files PRIVATE -static)

# Offline test of core/settings/ini_text (changing values in the settings file without touching anything else).
add_executable(test_ini proxy/ddraw/test_ini.cpp src/core/settings/ini_text.cpp)
target_include_directories(test_ini PRIVATE src)
target_link_options(test_ini PRIVATE -static)

# Offline test of core/lang (the language folder: the file checks, pack.ini, the choice, the redirection; our own texts
# and their translations, the conversion to and from the game's bytes).
add_executable(test_layout_table proxy/ddraw/test_layout_table.cpp src/core/hook/layout_table.cpp src/core/hook/hook.cpp
    src/core/log.cpp)
target_include_directories(test_layout_table PRIVATE src)
target_link_options(test_layout_table PRIVATE -static)
target_link_libraries(test_layout_table PRIVATE minhook)
add_executable(test_lang proxy/ddraw/test_lang.cpp src/core/lang/eng_check.cpp src/core/lang/text_room.cpp src/core/lang/pack.cpp src/core/lang/game_texts.cpp src/core/lang/glyphs.cpp src/core/lang/made_letters.cpp src/core/assets/sg3.cpp src/core/diag/guard.cpp src/core/hook/hook.cpp
    src/core/options/menu_text.cpp src/core/ui/notice_text.cpp
    src/core/settings/ini_text.cpp src/core/log.cpp)
target_include_directories(test_lang PRIVATE src)
target_link_options(test_lang PRIVATE -static)
target_link_libraries(test_lang PRIVATE minhook)

# Offline test of core/lang/made_letters (the letters a game's font has no image of, put together from those it has).
add_executable(test_made_letters proxy/ddraw/test_made_letters.cpp src/core/lang/made_letters.cpp src/core/assets/sg3.cpp)
target_include_directories(test_made_letters PRIVATE src)
target_link_options(test_made_letters PRIVATE -static -municode)

# Offline test of core/lang/game_texts (the game's own texts out of a language folder's files in lines).
add_executable(test_game_texts proxy/ddraw/test_game_texts.cpp src/core/lang/eng_check.cpp src/core/lang/text_room.cpp src/core/lang/pack.cpp src/core/lang/game_texts.cpp
    src/core/lang/glyphs.cpp src/core/lang/made_letters.cpp src/core/assets/sg3.cpp src/core/diag/guard.cpp src/core/hook/hook.cpp src/core/settings/ini_text.cpp src/core/log.cpp)
target_include_directories(test_game_texts PRIVATE src)
target_compile_definitions(test_game_texts PRIVATE TEXT_ROOMS="games/${ENGINE_GAME}/text_rooms.h" TEXT_GAME=${ENGINE_GAME})
target_link_options(test_game_texts PRIVATE -static)
target_link_libraries(test_game_texts PRIVATE minhook)

# Offline test of core/lang/check and core/options/language_check (the check of a language for whoever makes it): what the
# report says, the files to go on with, what is measured in the windows, where it is written.
add_executable(test_lang_check proxy/ddraw/test_lang_check.cpp src/core/lang/check.cpp src/core/options/language_check.cpp
    src/core/lang/eng_check.cpp src/core/lang/text_room.cpp src/core/lang/pack.cpp src/core/lang/game_texts.cpp src/core/hook/hook.cpp
    src/core/lang/glyphs.cpp src/core/lang/made_letters.cpp src/core/assets/sg3.cpp
    src/core/options/window.cpp src/core/options/menu.cpp src/core/options/menu_text.cpp src/core/ui/notice_text.cpp
    src/core/ui/hotkey.cpp src/core/settings/ini_text.cpp src/core/platform/files.cpp src/core/game.cpp
    src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(test_lang_check PRIVATE src)
target_compile_definitions(test_lang_check PRIVATE OUR_TEXTS="games/${ENGINE_GAME}/our_texts.inc")
target_link_options(test_lang_check PRIVATE -static)
target_link_libraries(test_lang_check PRIVATE minhook)

# Offline test of core/lang/cjk (a language's own font: the file's checks, the pictures, widths, lines, drawing). stb_truetype
# is the copy Dear ImGui brings (the header only).
add_executable(test_cjk proxy/ddraw/test_cjk.cpp src/core/lang/cjk/utf8.cpp src/core/lang/cjk/font_file.cpp
    src/core/lang/cjk/face.cpp src/core/lang/cjk/font_set.cpp src/core/lang/cjk/text.cpp src/core/lang/cjk/draw.cpp
    src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(test_cjk PRIVATE src third_party/imgui)
target_link_options(test_cjk PRIVATE -static)

# Offline test of core/lang/font_text (texts in a language's own font through the game's two text functions, on a small
# game of its own; a language folder with fonts; how a text without blanks is broken and cut).
add_executable(test_font_text proxy/ddraw/test_font_text.cpp src/core/lang/pack.cpp src/core/lang/game_texts.cpp src/core/lang/eng_check.cpp src/core/lang/text_room.cpp
    src/core/lang/glyphs.cpp src/core/lang/made_letters.cpp src/core/assets/sg3.cpp src/core/diag/guard.cpp src/core/hook/hook.cpp src/core/settings/ini_text.cpp
    src/core/ui/side_rows.cpp src/core/options/menu_text.cpp src/core/log.cpp)
target_include_directories(test_font_text PRIVATE src)
target_link_options(test_font_text PRIVATE -static)
target_link_libraries(test_font_text PRIVATE minhook)

# Offline test of the settings model (core/settings + core/config): load, requests, callbacks, saving.
add_executable(test_settings proxy/ddraw/test_settings.cpp src/core/config.cpp src/core/log.cpp src/core/diag/guard.cpp
    src/core/platform/files.cpp
    src/core/settings/settings.cpp src/core/settings/ini_text.cpp src/core/ui/hotkey.cpp src/core/game.cpp)
target_include_directories(test_settings PRIVATE src)
target_link_options(test_settings PRIVATE -static)

# Offline test of core/settings/not_saved (what the player is told).
add_executable(test_not_saved proxy/ddraw/test_not_saved.cpp src/core/settings/not_saved.cpp src/core/ui/notice_text.cpp
    src/core/log.cpp src/core/game.cpp)
target_include_directories(test_not_saved PRIVATE src)
target_link_options(test_not_saved PRIVATE -static)

# Offline test of core/ui/hotkey (the panel hotkey syntax).
add_executable(test_hotkey proxy/ddraw/test_hotkey.cpp src/core/ui/hotkey.cpp)
target_include_directories(test_hotkey PRIVATE src)
target_link_options(test_hotkey PRIVATE -static)

# Offline test of core/options (the options window: drafts, widgets, layout, scrolling, tooltip) with a fake painter.
add_executable(test_options proxy/ddraw/test_options.cpp src/core/options/window.cpp src/core/options/menu.cpp
    src/core/ui/hotkey.cpp)
target_include_directories(test_options PRIVATE src)
target_link_options(test_options PRIVATE -static)

# Offline test of core/options/game_options: the game's own options as rows on a fake game (ranges, defaults, the
# message kinds, Apply writing only what changed, the volumes set again) and a new player's starting speeds.
add_executable(test_game_options proxy/ddraw/test_game_options.cpp src/core/options/game_options.cpp
    src/core/options/option_text.cpp src/core/options/menu_text.cpp src/core/options/window.cpp
    src/core/options/menu.cpp src/core/ui/hotkey.cpp src/core/ui/notice.cpp src/core/ui/notice_text.cpp
    src/core/diag/guard.cpp src/core/log.cpp src/core/platform/files.cpp src/core/game.cpp)
target_include_directories(test_game_options PRIVATE src)
target_link_options(test_game_options PRIVATE -static)

# Offline test of core/options/updates: the options window's version line and "Check for updates" with a fake opener
# (nothing is opened). Not named after "updates": Windows asks for administrator rights for such a 32-bit exe.
add_executable(test_latest_page proxy/ddraw/test_latest_page.cpp src/core/options/updates.cpp src/core/options/window.cpp
    src/core/options/setting_rows.cpp src/core/options/option_text.cpp src/core/options/menu_text.cpp
    src/core/settings/settings.cpp src/core/settings/ini_text.cpp src/core/ui/hotkey.cpp src/core/diag/guard.cpp
    src/core/log.cpp src/core/platform/files.cpp src/core/platform/shell_open.cpp src/core/diag/background.cpp src/core/game.cpp)
target_include_directories(test_latest_page PRIVATE src)
target_link_options(test_latest_page PRIVATE -static)

# Offline test of core/options/save_files: the save window's name rules, listing a folder, sorting and dates.
add_executable(test_save_files proxy/ddraw/test_save_files.cpp src/core/options/save_files.cpp src/core/diag/guard.cpp
    src/core/log.cpp)
target_include_directories(test_save_files PRIVATE src)
target_link_options(test_save_files PRIVATE -static)

# Offline test of core/save/file_names and core/save/plain_name: which names a code page has exactly, and the English
# name offered for a city.
add_executable(test_save_names proxy/ddraw/test_save_names.cpp)
target_include_directories(test_save_names PRIVATE src)
target_link_options(test_save_names PRIVATE -static)

# Offline test of core/save/svx and core/save/replace: the larger cities' save file and writing it without losing the
# old one.
add_executable(test_svx proxy/ddraw/test_svx.cpp src/core/save/svx.cpp src/core/save/svx_files.cpp src/core/save/replace.cpp
    src/core/options/save_files.cpp src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(test_svx PRIVATE src)
target_link_libraries(test_svx PRIVATE julius_zip)
target_link_options(test_svx PRIVATE -static)

# Offline test of core/options/save_window: the Load / Save / Delete window with a fake painter.
add_executable(test_save_window proxy/ddraw/test_save_window.cpp src/core/options/save_window.cpp
    src/core/options/save_files.cpp src/core/options/window.cpp src/core/ui/hotkey.cpp src/core/diag/guard.cpp
    src/core/log.cpp)
target_include_directories(test_save_window PRIVATE src)
target_link_options(test_save_window PRIVATE -static)

# Offline test of core/input/ime: an input method's messages into the save window's box, on a fake of Windows' functions.
add_executable(test_ime proxy/ddraw/test_ime.cpp src/core/input/ime.cpp src/core/options/save_window.cpp
    src/core/options/save_files.cpp src/core/options/window.cpp src/core/ui/hotkey.cpp src/core/diag/guard.cpp
    src/core/log.cpp)
target_include_directories(test_ime PRIVATE src)
target_link_options(test_ime PRIVATE -static)

# Offline test of core/options/save_minimap and save_preview_loader: the minimap with fake pictures, the painters'
# blit, and the previews read with a fake reader (the wait, the cache, the reading thread, a fault on it).
add_executable(test_save_minimap proxy/ddraw/test_save_minimap.cpp src/core/options/save_minimap.cpp
    src/core/options/save_minimap_sg3.cpp src/core/options/save_preview_loader.cpp src/core/assets/sg3.cpp
    src/core/platform/affinity.cpp src/core/diag/guard.cpp src/core/log.cpp)
target_include_directories(test_save_minimap PRIVATE src)
target_link_options(test_save_minimap PRIVATE -static)

# Offline test of core/options/display_dialog: the Display options dialog's scale steps and status lines, and on
# a fake game layer what it draws, what its buttons set and what Cancel or closing it puts back.
add_executable(test_display_dialog proxy/ddraw/test_display_dialog.cpp src/core/options/display_dialog.cpp
    src/core/options/option_text.cpp
    src/core/display/logical_size.cpp src/core/config.cpp src/core/log.cpp src/core/diag/guard.cpp
    src/core/platform/files.cpp src/core/settings/settings.cpp src/core/settings/ini_text.cpp src/core/ui/hotkey.cpp
    src/core/game.cpp)
target_include_directories(test_display_dialog PRIVATE src)
target_link_options(test_display_dialog PRIVATE -static)

# Offline test of the display scale's limit: the options window's real row for it ends at the largest scale the
# screen or the window has room for (core/display/resolution_switch gives it to the setting).
add_executable(test_scale_limit proxy/ddraw/test_scale_limit.cpp src/core/display/resolution_switch.cpp
    src/core/display/logical_size.cpp src/core/display/common_sizes.cpp src/core/options/setting_rows.cpp
    src/core/options/option_text.cpp src/core/options/menu_text.cpp src/core/options/window.cpp
    src/core/config.cpp src/core/log.cpp src/core/diag/guard.cpp src/core/platform/files.cpp
    src/core/settings/settings.cpp src/core/settings/ini_text.cpp src/core/ui/hotkey.cpp src/core/game.cpp)
target_include_directories(test_scale_limit PRIVATE src)
target_link_options(test_scale_limit PRIVATE -static)

# Targets of local development tools, kept out of the public source: built only where the file exists.
include(${CMAKE_CURRENT_SOURCE_DIR}/local_targets.cmake OPTIONAL)
