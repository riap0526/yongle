# Emperor: Rise of the Middle Kingdom -- the game's part of the build (included by the root CMakeLists.txt when
# ENGINE_GAME is emperor). Everything here is about this game only: its public name and version, its settings file,
# its game layer and the offline tests of that layer.

# The public name and version: shown in the log, the panel and the DLL's properties (version.rc.in). Test builds
# carry a suffix (e.g. "-dev") so their logs are not taken for a release; empty for a release.
set(GAME_PROJECT emperor_engine)
set(GAME_VERSION 0.4.0)
set(GAME_VERSION_SUFFIX "")
set(GAME_PRODUCT "Yongle")
set(GAME_DESCRIPTION "Yongle: modern display and quality-of-life layer for Emperor: Rise of the Middle Kingdom")

# The settings file this version ships (copied next to the DLL and embedded in it), and the namespace of the
# generated header that holds it (games/emperor/emperor.cpp: core::settings::SetTemplate).
set(GAME_INI_SOURCE src/games/emperor/emperor_engine.ini)
set(GAME_NAMESPACE emperor)

# The game layer, linked into ddraw.dll after the core.
set(GAME_SOURCES
    src/games/emperor/game.cpp
    src/games/emperor/emperor.cpp
    src/games/emperor/scroll.cpp
    src/games/emperor/resolution.cpp
    src/games/emperor/low_sidebar.cpp
    src/games/emperor/fullscreen.cpp
    src/games/emperor/text.cpp
    src/games/emperor/ui_fixes.cpp
    src/games/emperor/scroll_arrows.cpp
    src/games/emperor/message_box.cpp
    src/games/emperor/side_extras.cpp
    src/games/emperor/side_info.cpp
    src/games/emperor/china_map.cpp
    src/games/emperor/display_options.cpp
    src/games/emperor/options_window.cpp
    src/games/emperor/options_text.cpp
    src/games/emperor/options_original.cpp
    src/games/emperor/message_list.cpp
    src/games/emperor/people_room.cpp
    src/games/emperor/house_plots.cpp
    src/games/emperor/autosave.cpp
    src/games/emperor/save_at.cpp
    src/games/emperor/uptime.cpp
    src/games/emperor/box_close.cpp
    src/games/emperor/deterministic.cpp
    src/games/emperor/deterministic_trace.cpp
    src/games/emperor/preview_colors.cpp
    src/games/emperor/options_entry.cpp
    src/games/emperor/sound.cpp
    src/games/emperor/intro.cpp
    src/games/emperor/zoom.cpp
    src/games/emperor/player_city.cpp
    src/games/emperor/player_file.cpp
    src/games/emperor/game_load.cpp
    src/games/emperor/city_picture.cpp
    src/games/emperor/notice.cpp
    src/games/emperor/keys.cpp
    src/games/emperor/language.cpp
    src/games/emperor/language_texts.cpp
    src/games/emperor/language_change.cpp
    src/games/emperor/text_layout.cpp
    src/games/emperor/game_menu.cpp
    src/games/emperor/mp_entry.cpp
    src/games/emperor/save_window.cpp
    src/games/emperor/save_preview.cpp
    src/games/emperor/save_walk.cpp
    src/games/emperor/save_preview_host.cpp
    src/games/emperor/smoke.cpp
    src/games/emperor/relocation.cpp
    src/games/emperor/larger_tables.cpp
    src/games/emperor/save_svx.cpp
    src/games/emperor/campaign_file.cpp
    src/games/emperor/open_play.cpp
    src/games/emperor/replay.cpp
    src/games/emperor/before_read.cpp
)

# The offline tests of this game layer (run by src/games/emperor/tests.ps1 through proxy/ddraw/run_tests.ps1).
# They are defined by game_add_tests() below, called from the root after the shared libraries exist.
macro(game_add_tests)
    # games/emperor/save_preview: a save's preview read from the file (a save made in the game's container; cut short,
    # wrong headers, versions and sizes refused) (no game, no DLL). --dump writes real saves' previews as text.
    add_executable(test_save_preview src/games/emperor/test_save_preview.cpp src/games/emperor/save_preview.cpp
        src/games/emperor/save_walk.cpp src/core/save/svx.cpp
        src/core/options/save_minimap.cpp src/core/options/save_minimap_sg3.cpp
        src/core/assets/sg3.cpp src/core/log.cpp)
    target_include_directories(test_save_preview PRIVATE src)
    target_link_libraries(test_save_preview PRIVATE julius_zip zlib_inflate)
    target_link_options(test_save_preview PRIVATE -static)
    # games/emperor/fullscreen: when the loading screens' status line is cleared, with a fake framing (no game, no DLL).
    # Fixed at the game's image base: a buffer in the test takes the place of the game's code there.
    add_executable(test_loading_status src/games/emperor/test_loading_status.cpp src/games/emperor/fullscreen.cpp
        src/core/assets/sg3.cpp src/core/log.cpp)
    target_include_directories(test_loading_status PRIVATE src)
    target_link_options(test_loading_status PRIVATE -static -Wl,--image-base=0x400000 -Wl,--disable-dynamicbase)
    # games/emperor/relocation and larger_tables: the larger tables' list and hooks on a copy of your own Emperor.exe's
    # image (--exe; no game, no DLL). games/emperor/save_svx and game_load on the same copy, with a model of the game's
    # saving and loading and the game's own file functions. games/emperor/player_file: the player's record in use.
    add_executable(test_relocation src/games/emperor/test_relocation.cpp src/games/emperor/test_save_svx.cpp
        src/games/emperor/player_file.cpp src/games/emperor/test_player_file.cpp
        src/games/emperor/relocation.cpp src/games/emperor/larger_tables.cpp src/core/ui/notice_text.cpp
        src/games/emperor/save_svx.cpp src/games/emperor/campaign_file.cpp src/games/emperor/game_load.cpp
        src/games/emperor/save_preview.cpp src/games/emperor/save_walk.cpp
        src/core/options/save_minimap.cpp src/core/options/save_minimap_sg3.cpp src/core/assets/sg3.cpp
        src/core/save/svx.cpp src/core/save/svx_files.cpp src/core/save/replace.cpp src/core/save/autosave.cpp
        src/core/options/save_files.cpp src/core/options/save_window.cpp src/core/options/window.cpp
        src/core/settings/settings.cpp src/core/settings/ini_text.cpp
        src/core/config.cpp src/core/ui/hotkey.cpp src/core/platform/files.cpp
        src/core/hook/relocate.cpp src/core/hook/hook.cpp src/core/diag/guard.cpp src/core/platform/exe_identity.cpp
        src/core/log.cpp src/core/game.cpp)
    target_include_directories(test_relocation PRIVATE src)
    # Entry points that only this test needs (the shift test's start), left out of the DLL so that it stays the same
    target_compile_definitions(test_relocation PRIVATE LARGER_TABLES_TEST_ENTRIES)
    target_link_options(test_relocation PRIVATE -static)
    target_link_libraries(test_relocation PRIVATE minhook julius_zip zlib_inflate)
    # games/emperor/replay, open_play and campaign_file: every kind of game, the start looked for in both save formats, the
    # city kept for a later mission, Open Play started again, what is missing said, faults (no game, no DLL).
    add_executable(test_replay src/games/emperor/test_replay.cpp
        src/games/emperor/replay.cpp src/games/emperor/options_text.cpp src/core/options/option_text.cpp src/games/emperor/open_play.cpp src/games/emperor/campaign_file.cpp
        src/games/emperor/before_read.cpp src/games/emperor/autosave.cpp
        src/games/emperor/save_svx.cpp src/games/emperor/game_load.cpp src/games/emperor/save_preview.cpp
        src/core/options/save_minimap.cpp src/core/options/save_minimap_sg3.cpp src/core/assets/sg3.cpp
        src/core/options/replay.cpp src/core/options/menu_text.cpp src/core/options/save_files.cpp src/core/ui/notice_text.cpp
        src/core/save/mission_start.cpp src/core/save/svx.cpp src/core/save/svx_files.cpp src/core/save/replace.cpp
        src/core/save/autosave.cpp src/core/settings/settings.cpp src/core/settings/ini_text.cpp src/core/config.cpp
        src/core/ui/hotkey.cpp src/core/platform/files.cpp src/core/hook/hook.cpp src/core/diag/guard.cpp src/core/log.cpp
        src/core/game.cpp)
    target_include_directories(test_replay PRIVATE src)
    target_compile_options(test_replay PRIVATE -fno-exceptions)
    target_link_options(test_replay PRIVATE -static)
    target_link_libraries(test_replay PRIVATE minhook julius_zip zlib_inflate)
    # games/emperor/text_layout: the numbers of the windows' texts for a language with fonts of its own, on your own
    # Emperor.exe's image at its own address (this program lies elsewhere; no game, no DLL).
    add_executable(test_text_layout src/games/emperor/test_text_layout.cpp src/games/emperor/text_layout.cpp
        src/core/lang/date_order.cpp
        src/core/hook/layout_table.cpp src/core/hook/hook.cpp src/core/diag/guard.cpp src/core/platform/files.cpp
        src/core/platform/exe_identity.cpp src/games/emperor/relocation.cpp
        src/core/log.cpp src/core/game.cpp)
    target_include_directories(test_text_layout PRIVATE src)
    target_link_options(test_text_layout PRIVATE -static -Wl,--image-base=0x60000000 -Wl,--disable-dynamicbase)
    target_link_libraries(test_text_layout PRIVATE minhook)
    # The texts in a language's own font next to the game's own code (games/emperor/language, core/lang), the same way.
    add_executable(test_game_text src/games/emperor/test_game_text.cpp src/games/emperor/language.cpp
        src/core/lang/glyphs.cpp src/core/lang/made_letters.cpp src/core/assets/sg3.cpp src/core/hook/hook.cpp src/core/diag/guard.cpp src/core/platform/files.cpp
        src/core/platform/exe_identity.cpp src/core/log.cpp src/core/game.cpp)
    target_include_directories(test_game_text PRIVATE src)
    target_link_options(test_game_text PRIVATE -static -Wl,--image-base=0x60000000 -Wl,--disable-dynamicbase)
    target_link_libraries(test_game_text PRIVATE minhook)
    # The failure fallbacks of scrolling, resolution and panel pause: the real detours of games/emperor on a copy of the game's address
    # range with fake game functions. The parts of the DLL they call that are not under test (output, panel,
    # virtual display) are stubbed in the test.
    add_executable(test_restore src/games/emperor/test_restore.cpp
        src/games/emperor/scroll.cpp src/games/emperor/resolution.cpp src/games/emperor/low_sidebar.cpp
        src/games/emperor/emperor.cpp
        src/games/emperor/ui_fixes.cpp src/games/emperor/china_map.cpp src/games/emperor/display_options.cpp
        src/games/emperor/scroll_arrows.cpp src/core/ui/scroll_repeat.cpp
        src/games/emperor/message_box.cpp src/core/ui/message_rows.cpp
        src/games/emperor/side_extras.cpp src/games/emperor/side_info.cpp src/core/ui/side_extras.cpp src/core/ui/side_rows.cpp
        src/games/emperor/options_window.cpp src/games/emperor/options_text.cpp
        src/games/emperor/options_original.cpp src/games/emperor/options_entry.cpp src/core/ui/dropdown_hit.cpp
        src/core/options/window.cpp
        src/core/options/menu.cpp src/core/options/pause_menu.cpp src/core/options/menu_text.cpp src/core/options/option_text.cpp
        src/core/options/game_options.cpp src/core/options/display_dialog.cpp
        src/core/options/updates.cpp src/core/platform/shell_open.cpp
        src/core/options/setting_rows.cpp src/core/options/hotkeys_page.cpp src/core/options/options_host.cpp
        ${SAVE_HOST_SOURCES}
        src/games/emperor/game_menu.cpp src/games/emperor/mp_entry.cpp src/games/emperor/save_window.cpp
        src/games/emperor/save_preview_host.cpp src/games/emperor/campaign_file.cpp src/games/emperor/before_read.cpp
        src/games/emperor/replay.cpp src/games/emperor/open_play.cpp src/core/save/mission_start.cpp
        src/core/options/replay.cpp
        src/games/emperor/save_preview.cpp src/games/emperor/save_walk.cpp
        src/core/display/common_sizes.cpp src/core/display/framing.cpp
        src/games/emperor/sound.cpp src/core/sound/sound.cpp src/core/sound/master_volume.cpp src/core/diag/background.cpp
        src/core/sound/ambient_rate.cpp src/core/sound/layer1.cpp
        src/games/emperor/intro.cpp src/core/settings/intro_movie.cpp src/games/emperor/smoke.cpp
        src/games/emperor/message_list.cpp src/core/sim/message_list.cpp
        src/games/emperor/people_room.cpp src/games/emperor/house_plots.cpp src/core/sim/people_room.cpp
        src/games/emperor/autosave.cpp src/games/emperor/save_at.cpp src/games/emperor/deterministic.cpp
        src/games/emperor/deterministic_trace.cpp src/games/emperor/uptime.cpp src/games/emperor/box_close.cpp src/core/ui/box_close.cpp
        src/games/emperor/larger_tables.cpp src/games/emperor/save_svx.cpp src/core/save/svx.cpp src/core/save/svx_files.cpp
        src/core/save/autosave.cpp
        src/games/emperor/preview_colors.cpp src/core/display/preview_colors.cpp
        src/games/emperor/zoom.cpp src/games/emperor/player_city.cpp src/games/emperor/game_load.cpp
        src/games/emperor/player_file.cpp src/core/display/city_zoom.cpp
        src/games/emperor/city_picture.cpp src/games/emperor/notice.cpp src/games/emperor/keys.cpp src/core/input/keys.cpp
        src/games/emperor/language.cpp src/games/emperor/language_change.cpp src/games/emperor/language_texts.cpp src/core/options/language_check.cpp src/core/lang/check.cpp src/core/lang/change.cpp src/core/lang/originals.cpp src/core/lang/hooks.cpp src/core/lang/setting.cpp src/core/options/language_row.cpp src/core/options/credits_page.cpp src/core/lang/pack.cpp src/core/lang/game_texts.cpp src/core/lang/eng_check.cpp src/core/lang/text_room.cpp src/core/lang/glyphs.cpp src/core/lang/made_letters.cpp
        src/core/ui/notice.cpp src/core/ui/notice_text.cpp src/core/diag/state_line.cpp
        src/core/display/city_strips.cpp
        src/core/capture/big_picture.cpp
        src/core/capture/png_stream.cpp
        src/core/capture/city_picture.cpp
        src/core/scroll/smooth_scroll.cpp src/core/scroll/camera.cpp src/core/scroll/picture.cpp
        src/core/scroll/drag.cpp src/core/scroll/drag_system.cpp
        src/core/scroll/zoom.cpp
        src/core/diag/guard.cpp src/core/diag/report.cpp
        src/core/diag/perf.cpp
        src/core/diag/rate_log.cpp src/core/sim/pace.cpp
        src/core/diag/environment.cpp src/core/diag/stall.cpp src/core/platform/affinity.cpp src/core/log.cpp
        src/core/diag/present_mode.cpp src/core/diag/present_mode_tracker.cpp src/core/diag/screen_programs.cpp
        src/core/platform/parallel.cpp src/core/display/logical_size.cpp src/core/display/resolution_switch.cpp
        src/core/sim/panel_pause.cpp
        src/core/display/moved_rect.cpp src/core/display/scaled_rect.cpp src/core/display/map_screen.cpp
        src/core/ui/map_right_click.cpp
        src/core/ddraw/surface_memory.cpp
        src/core/display/city_layout.cpp src/core/display/window_move.cpp src/core/ui/info_window.cpp
        src/core/assets/sg3.cpp src/core/config.cpp src/core/settings/settings.cpp src/core/settings/ini_text.cpp
        src/core/ui/hotkey.cpp src/core/hook/hook.cpp src/core/platform/files.cpp src/core/game.cpp)
    target_include_directories(test_restore PRIVATE src ${CMAKE_CURRENT_BINARY_DIR}/generated)
    target_compile_options(test_restore PRIVATE -fno-exceptions)
    target_link_options(test_restore PRIVATE -static)
    target_link_libraries(test_restore PRIVATE minhook augustus_core imgui png_encode zlib_inflate julius_zip SDL3::SDL3-static winmm)
endmacro()
