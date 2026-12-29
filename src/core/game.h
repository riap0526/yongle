/* What the core needs to know about the game this DLL is built for: names, the settings file, the game's own size,
   and the game layer's entry points. The core never includes a game layer; the game layer fills a
   core_game_info and the entry point (proxy/ddraw/ddraw.c) hands it to the core with core_game_set before anything
   else, from DllMain. C interface (the entry point is C). */
#pragma once

#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct core_game_info {
    const char *name;          /* the game's folder in src/games, e.g. "emperor" */
    const char *product;       /* the public name, e.g. "Yongle": the log, the panel, the options window */
    const char *version;       /* e.g. "0.2.0" (with a test build's suffix) */
    const wchar_t *folder;     /* our files' folder when the game folder is protected: Documents\My Games\<folder> */
    const wchar_t *ini_file;   /* our settings file, e.g. L"emperor_engine.ini" (next to the game's exe) */
    const char *ini_file_utf8; /* the same name for logs and messages */
    int native_width;          /* the game's own (largest) size, e.g. 1024 x 768: the full-screen pictures' frame, */
    int native_height;         /* the fixed resolution's default and the narrowest city screen */
    /* The game layer's entry points (core/startup.h runs them):
       register_settings: from DllMain, before the settings file is read (kernel32 only);
       attach: at the exe's entry point, after the settings are read: checks the exe and installs the game's hooks;
       editor_exe: nonzero when the process is a separate editor that must run as without the DLL (may be NULL). */
    void (*register_settings)(void);
    void (*attach)(void);
    int (*editor_exe)(void);
    /* The exe this version is made and tested with (core/platform/exe_identity.h): its SHA-256 (64 lowercase hex
       digits) and how players know it, e.g. "English GOG Emperor.exe 1.0.1.0". Another exe gets a log line and a
       notice; NULL: not checked. */
    const char *exe_sha256;
    const char *exe_label;
    /* Nonzero: the game layer supports the smoke test's background mode (core/diag/background.h; it gives the
       watchdog the flags that decide whether the game's loop runs). 0: a background run is refused. */
    int background_runs;
    /* The web page of the latest version ("https://..."; ASCII), which the options window opens in the player's
       browser (core/options/updates). Built in, never read from a file; NULL: no such button. */
    const char *latest_page;
    /* Before any hook of the core or the game is installed, after the settings are read and the exe is checked
       (proxy/ddraw/ddraw.c): the work that must come before every hook, such as moving tables of the game
       (core/hook/relocate.h). at_exe_entry: nonzero when this runs at the exe's entry point, before any of the game's
       own code (0 when the start-up work runs in DllMain or from a later call). NULL: nothing. */
    void (*before_hooks)(int at_exe_entry);
    /* exe_label's key in the languages' files (core/lang/strings.h). NULL: always in English. */
    const char *exe_label_key;
    /* The lowest city screen the game layer can lay out, at most native_height. 0: native_height. */
    int min_height;
    /* What the game calls one of its missions, with the article: "a mission", "an episode" ({a_mission} in the
       settings' help, core/settings/settings.h). NULL: "a mission". */
    const char *a_mission;
} core_game_info;

/* Provided by the game layer (src/games/<game>/game.cpp); only the entry point calls it. */
const core_game_info *game_info(void);

/* The entry point hands the game's info to the core (from DllMain, first). The pointer must stay valid. */
void core_game_set(const core_game_info *info);

/* The game's info; never NULL. Before core_game_set (the offline tests that do not set one): neutral values
   ("engine", engine.ini, 1024 x 768, no entry points). */
const core_game_info *core_game(void);

/* The lowest city screen: the game's min_height, or its native_height when it gives none. */
int core_game_min_height(void);

/* From the game layer's attach, when this exe's sites for screens lower than native_height did not match:
   core_game_min_height is native_height from now on. */
void core_game_no_low_screens(void);

#ifdef __cplusplus
}
#endif
