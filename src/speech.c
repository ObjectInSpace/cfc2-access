#include "speech.h"
#include "log.h"
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "prism.h"

/* Prism is loaded dynamically rather than link-time imported: if the DLL is
 * missing or the wrong version we want the mod to keep running (and say so in
 * the log), not to fail process startup and take the game down with it.
 * prism.h is included for its types only (PrismConfig is passed by value), so
 * only the release it came from is accepted. Pinned in libs/prism/SOURCE.md. */
typedef PrismConfig (PRISM_CALL *config_init_t)(void);
typedef PrismContext *(PRISM_CALL *init_t)(PrismConfig *);
typedef PrismBackend *(PRISM_CALL *create_best_t)(PrismContext *);
typedef void (PRISM_CALL *backend_free_t)(PrismBackend *);
typedef const char *(PRISM_CALL *backend_name_t)(PrismBackend *);
typedef PrismError (PRISM_CALL *backend_output_t)(PrismBackend *, const char *, bool);
typedef PrismError (PRISM_CALL *backend_stop_t)(PrismBackend *);
typedef const char *(PRISM_CALL *error_string_t)(PrismError);
typedef const char *(PRISM_CALL *version_string_t)(void);

static config_init_t p_config_init;
static init_t p_init;
static create_best_t p_create_best;
static backend_free_t p_backend_free;
static backend_name_t p_backend_name;
static backend_output_t p_backend_output;
static backend_stop_t p_backend_stop;
static error_string_t p_error_string;
static version_string_t p_version_string;

/* Every use of the context and backend below holds g_lock: speech comes from
 * the worker thread today, but a second caller must not race a reselection. */
static CRITICAL_SECTION g_lock;
static volatile LONG g_ready;      /* lock initialised and Prism usable */
static volatile LONG g_closed;     /* speech_shutdown ran */
static volatile LONG g_reselect = 1; /* set from Prism's poll thread */
static HMODULE g_prism;
static PrismContext *g_ctx;
static PrismBackend *g_backend;
static wchar_t g_name[64];          /* the current backend's name, or empty */

static const char *error_text(PrismError rc)
{
    const char *s = p_error_string ? p_error_string(rc) : NULL;
    return s ? s : "unknown error";
}

/* Prism's poll thread: must not block, must not touch the backend. */
static void PRISM_CALL on_availability(void *user, PrismBackendId id,
                                       const char *name, bool available)
{
    (void)user; (void)id;
    InterlockedExchange(&g_reselect, 1);
    log_line("speech: %s became %s; the backend will be reselected",
             name ? name : "a backend", available ? "available" : "unavailable");
}

/* The first availability scan finished: a choice made before it may not be
 * the best one (it can pick a Windows voice before NVDA has been seen). */
static void PRISM_CALL on_baseline(void *user)
{
    (void)user;
    InterlockedExchange(&g_reselect, 1);
}

/* Holds g_lock. */
static void select_backend(void)
{
    if (g_backend) {
        p_backend_free(g_backend);
        g_backend = NULL;
    }
    g_name[0] = 0;
    g_backend = p_create_best(g_ctx);
    if (!g_backend) {
        log_line("speech: Prism found no screen reader or voice");
        return;
    }
    const char *name = p_backend_name(g_backend);
    if (!name || !*name) name = "unnamed backend";
    if (!MultiByteToWideChar(CP_UTF8, 0, name, -1, g_name, 64))
        g_name[0] = 0;
    g_name[63] = 0;
    log_line("speech: using %s", name);

    /* A Windows voice while NVDA is running is a BUG, not a degraded-but-fine
     * state: it ignores the user's configured voice, rate, punctuation level
     * and braille display. Make it loud in the log instead of letting it pass. */
    if (!strcmp(name, "SAPI") || !strcmp(name, "OneCore")) {
        HWND nvda = FindWindowW(L"wxWindowClassNR", L"NVDA");
        if (nvda)
            log_line("speech: WARNING -- NVDA appears to be running but the "
                     "backend is %s. Prism could not reach NVDA.", name);
    }
}

#define RESOLVE(var, sym)                                                  \
    do {                                                                   \
        FARPROC fp_ = GetProcAddress(g_prism, sym);                        \
        memcpy(&(var), &fp_, sizeof fp_);                                  \
        if (!(var)) {                                                      \
            log_line("speech: prism.dll lacks %s", sym);                   \
            return FALSE;                                                  \
        }                                                                  \
    } while (0)

BOOL speech_init(void)
{
    if (g_ready)
        return TRUE;

    /* Load from the game directory (next to the exe), not the system path. */
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH)
        return FALSE;
    wchar_t *slash = wcsrchr(path, L'\\');
    if (!slash)
        return FALSE;
    slash[1] = L'\0';
    if (wcslen(path) + 10 >= MAX_PATH)
        return FALSE;
    lstrcatW(path, L"prism.dll");

    g_prism = LoadLibraryExW(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!g_prism) {
        log_line("speech: LoadLibrary prism.dll failed (err %lu) -- copy "
                 "prism.dll next to the game's exe", GetLastError());
        return FALSE;
    }
    /* prism.dll stays loaded from here on, even on failure: unloading a
     * library that may have started threads is never safe. */
    RESOLVE(p_version_string, "prism_version_string");
    RESOLVE(p_config_init, "prism_config_init");
    RESOLVE(p_init, "prism_init");
    RESOLVE(p_create_best, "prism_registry_create_best");
    RESOLVE(p_backend_free, "prism_backend_free");
    RESOLVE(p_backend_name, "prism_backend_name");
    RESOLVE(p_backend_output, "prism_backend_output");
    RESOLVE(p_backend_stop, "prism_backend_stop");
    RESOLVE(p_error_string, "prism_error_string");

    const char *version = p_version_string();
    char want[32];
    snprintf(want, sizeof want, "%d.%d.", PRISM_VERSION_MAJOR, PRISM_VERSION_MINOR);
    if (!version || strncmp(version, want, strlen(want)) != 0) {
        log_line("speech: prism.dll is version %s; this build needs %s%d",
                 version ? version : "(unknown)", want, PRISM_VERSION_PATCH);
        return FALSE;
    }

    PrismConfig cfg = p_config_init();
    if (cfg.version != PRISM_CONFIG_VERSION) {
        log_line("speech: Prism config version %u, expected %u",
                 (unsigned)cfg.version, (unsigned)PRISM_CONFIG_VERSION);
        return FALSE;
    }
    cfg.availability_callback = on_availability;
    cfg.availability_baseline_callback = on_baseline;
    g_ctx = p_init(&cfg);
    if (!g_ctx) {
        log_line("speech: prism_init failed");
        return FALSE;
    }

    InitializeCriticalSection(&g_lock);
    EnterCriticalSection(&g_lock);
    select_backend();
    InterlockedExchange(&g_reselect, 0);
    LeaveCriticalSection(&g_lock);
    InterlockedExchange(&g_ready, 1);
    log_line("speech: Prism %s ready", version);
    return TRUE;
}

/* ⛔ Runs in DLL_PROCESS_DETACH, under the loader lock. prism_shutdown joins
 * Prism's availability thread, and waiting for a thread under the loader lock
 * deadlocks the exiting game. The process is ending, so nothing is freed:
 * speech simply stops being used. */
void speech_shutdown(void)
{
    InterlockedExchange(&g_closed, 1);
}

static BOOL usable(void)
{
    return InterlockedCompareExchange(&g_ready, 0, 0) &&
           !InterlockedCompareExchange(&g_closed, 0, 0);
}

/* ⛔⛔ THE RETURN VALUE IS NOT OPTIONAL.
 *
 * Discarding it once made a FAILING speak indistinguishable from a working
 * one -- and the log then showed a tidy `mcspeak: "..."` line for every
 * movement while the user heard nothing at all. Those lines were evidence
 * that the function was CALLED, not that anything was heard. speech_say()
 * reports whether the backend accepted the text, and logs the FIRST failure
 * loudly so a silent mod is diagnosable from the log. */
BOOL speech_say(const wchar_t *text, BOOL interrupt)
{
    if (!usable()) {
        static BOOL warned;
        if (!warned && !g_closed) {
            warned = TRUE;
            log_line("speech: ⛔ Prism is NOT available -- nothing this mod "
                     "says will be heard. Every later 'spoke' line is a call, "
                     "not audio.");
        }
        return FALSE;
    }
    if (!text || !*text)
        return FALSE;

    int bytes = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL);
    if (bytes <= 1)
        return FALSE;
    char *utf8 = (char *)malloc((size_t)bytes);
    if (!utf8)
        return FALSE;
    WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8, bytes, NULL, NULL);

    /* ⭐ TIME THE BACKEND CALL. If it blocks, the readout waits, and that is
     * indistinguishable by ear from a slow mod. Reports the WORST and the
     * mean on a threshold, not every call: a per-call line would itself be
     * log I/O on the keypress path. */
    LARGE_INTEGER t0, t1, freq;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    /* interrupt=TRUE asks Prism to cut off what the screen reader is saying,
     * so a held arrow key cannot build a backlog that drains behind the user
     * (the UniversalSpeech era's accumulating-lag bug). Prism's interrupt was
     * heard working with NVDA in another mod; in this one it is untested.
     * Output also sends the text to the braille display where the backend
     * supports it. */
    PrismError rc = PRISM_ERROR_NOT_INITIALIZED;
    EnterCriticalSection(&g_lock);
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (InterlockedExchange(&g_reselect, 0) || !g_backend)
            select_backend();
        if (!g_backend)
            break;
        rc = p_backend_output(g_backend, utf8, interrupt ? true : false);
        if (rc == PRISM_OK)
            break;
        if (rc != PRISM_ERROR_BACKEND_NOT_AVAILABLE && rc != PRISM_ERROR_NOT_INITIALIZED)
            break;
        /* The screen reader went away or restarted: Prism does not reconnect
         * a backend, so build a new one and try once more. */
        log_line("speech: %ls stopped responding (%s); reselecting",
                 g_name, error_text(rc));
        p_backend_free(g_backend);
        g_backend = NULL;
    }
    LeaveCriticalSection(&g_lock);
    free(utf8);

    QueryPerformanceCounter(&t1);
    {
        static double worst, total;
        static long   calls;
        static double next_report = 50.0;   /* report once past 50 ms total */
        double el = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 /
                    (double)freq.QuadPart;
        calls++;
        total += el;
        if (el > worst) worst = el;
        if (worst >= 5.0 && total >= next_report) {
            next_report = total * 2.0;
            log_line("speech: ⚠ speech output is SLOW -- %ld call(s), worst "
                     "%.1f ms, mean %.1f ms. This time is added to every "
                     "keypress before you hear it.",
                     calls, worst, total / (double)calls);
        }
    }

    if (rc != PRISM_OK) {
        static BOOL warned;
        if (!warned) {
            warned = TRUE;
            log_line("speech: ⛔ Prism REFUSED the text (%s). Speech is loaded "
                     "but nothing is being heard -- check that the screen "
                     "reader is running.", error_text(rc));
        }
        return FALSE;
    }
    return TRUE;
}

void speech_stop(void)
{
    if (!usable())
        return;
    EnterCriticalSection(&g_lock);
    if (g_backend) {
        PrismError rc = p_backend_stop(g_backend);
        (void)rc;   /* a backend that cannot stop has nothing to stop */
    }
    LeaveCriticalSection(&g_lock);
}

const wchar_t *speech_backend(void)
{
    if (!usable())
        return NULL;
    /* Report what the next utterance will actually use, not a stale choice. */
    EnterCriticalSection(&g_lock);
    if (InterlockedExchange(&g_reselect, 0) || !g_backend)
        select_backend();
    LeaveCriticalSection(&g_lock);
    return g_name[0] ? g_name : NULL;
}
