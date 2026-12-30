/* Tells the player when their settings are not used or not kept (core/settings/settings.h): the file is there but could
   not be read at start-up, or a change could not be written. On the output's own line (core/output SetNotice), which is
   there on every screen, also over the options window. */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* Start-up, after the game layer's attach, which chooses the language. */
void core_settings_notices(void);

#ifdef __cplusplus
}
#endif
