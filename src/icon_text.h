/*
 * Icon names in the game's language, read from the live message table.
 *
 * icon_text_table.h lists the icon tokens the game names itself and where
 * (a GMD index, the whole message or the text after the token in a legend).
 * icon_text_step() reads them whenever the table changes and hands them to
 * gui_markup (gm_icon_game_name_set). No English is shipped for these tokens:
 * an unread name is spoken as [TOKEN] and logged once per table.
 *
 * Worker thread only.
 */
#ifndef CFC2_ICON_TEXT_H
#define CFC2_ICON_TEXT_H

#include <windows.h>

/* Read the names for the current table if not yet done. Returns TRUE when
 * every listed token has its game name. */
BOOL icon_text_step(void);

#endif
