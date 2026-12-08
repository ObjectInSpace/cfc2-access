/*
 * Speech output for CFC2 Access.
 *
 * Routes through the user's own screen reader (NVDA, JAWS, ZDSR and others,
 * with braille, falling back to a Windows voice) via Prism, rather than
 * driving a TTS voice directly. A blind user has tuned their screen reader's
 * voice, rate and punctuation level; bypassing it is worse than routing
 * through it.
 */
#ifndef CFC2_SPEECH_H
#define CFC2_SPEECH_H

#include <windows.h>

/* Load prism.dll from the game directory. Returns FALSE if the library is
 * missing or the wrong version; the mod stays alive either way so the log
 * still records what happened. */
BOOL speech_init(void);
/* Called from DLL_PROCESS_DETACH, under the loader lock: it stops all further
 * speech but does not call into Prism (see speech.c). */
void speech_shutdown(void);

/* Speak and braille text. interrupt=TRUE cuts off whatever is being spoken
 * (use for round-state changes); FALSE appends (use for on-demand readouts). */
/* Returns TRUE only if the backend ACCEPTED the text. ⛔ Do not ignore this:
 * discarding it once meant the log showed a spoken line for every menu movement
 * while the user heard nothing, and the log was mistaken for evidence. */
BOOL speech_say(const wchar_t *text, BOOL interrupt);
void speech_stop(void);

/* Name of the backend the next utterance will use, e.g. "NVDA" or "SAPI".
 * Returns NULL when there is none. Announce this at startup so a fallback is
 * audible rather than silent. */
const wchar_t *speech_backend(void);

#endif /* CFC2_SPEECH_H */
