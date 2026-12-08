/*
 * cGUIObjText -- capture a live instance and find where its string lives.
 * See gui_text.h for the offline derivation this file rests on.
 */

#include "gui_text.h"
#include "log.h"
#include "memsafe.h"

#include "../libs/minhook/include/MinHook.h"

#include <stdio.h>
#include <string.h>



static volatile LONG g_faults;
/* Calls whose object was a DIFFERENT class -- expected and normal for a shared
 * helper. */
static volatile LONG g_other_class;

static volatile LONG  g_with_text;

/* ⭐ The text setter's channel. `g_settext_calls` beside `g_with_text` is what
 * makes a quiet log interpretable: calls with no text means the filter is
 * rejecting everything, which is a different fault from the hook never firing. */
static volatile LONG  g_settext_calls;
#define GT_TEXT_MAX 256
/* ⭐⭐ THE INSTANCE SET -- step 1 of the GUI-instance route
 * (docs/gui-instance-route.md).
 *
 * THE QUESTION: does the set of LIVE cGUIObjText objects contain one text per
 * menu row, and can the FOCUSED one be told apart? If yes, item names come
 * from the instance tree for ANY screen -- including Gallery, the music list
 * and the consent dialog, none of which the GMD or the caption channel can
 * reach.
 *
 * ⛔ WHY THIS IS NOT ROUTE 3 AGAIN. Route 3 anchored on the name POOL, which is
 * file data parsed out of menu.arc; everything within one hop of it was static
 * by design and it closed on a clean negative (1789 objects, 0 changes). This
 * anchors on a pointer the game hands us in setText -- an object it
 * CONSTRUCTED. Route 3's own closing note says the root must come from "the
 * GUI system's own instance list, not the layout data". This is that list.
 *
 * ⚠ LOGGED ONLY, NOTHING SPOKEN. A set of live objects is not yet a mapping
 * from row to text: 126 objects are alive in an ordinary session and only some
 * belong to the current screen. Route 3's lesson is that a reachable,
 * identifiable structure is not automatically live state, so this measures
 * before anything is built on it.
 *
 * ⚠ Pointers are NOT owned. A GUI object is freed on a screen change, so every
 * read re-validates the pointer AND the vptr -- the same discipline that caught
 * a freed-and-reallocated object during the setText hunt. */
#define GT_INST_MAX 64
typedef struct {
    void *obj;
    char  text[GT_TEXT_MAX];
    LONG  move_seq;      /* movement current when this text was last set */
    LONG  sets;          /* how many times setText hit this object */
} gt_instance;
static gt_instance   g_inst[GT_INST_MAX];
static volatile LONG g_inst_count;
static volatile LONG g_inst_busy;

/* The header promises callers this size; a mismatch would silently truncate
 * captions. Caught at COMPILE time rather than by a comment asking nicely. */
typedef char gt_caption_size_check[(GT_CAPTION_MAX == GT_TEXT_MAX) ? 1 : -1];
/* ⭐⭐⭐ THE SPEECH SLOTS -- one value each, written by the hook, that CANNOT
 * fill up.
 *
 * ⛔⛔ USER (2026-10-04): "we shouldn't be relying on a buffer that can fill up
 * to determine what's currently being spoken, it will always fill, it's
 * guaranteed to break almost immediately." The quit prompts, the hints view and
 * per-row captions were all found by SEARCHING the 48-entry focus record above.
 * Once speech and diagnostics were split, nothing emptied it in shipping play,
 * and ~48 strings into a session all three went silent ("sometimes the confirm
 * quit yes/no prompts are not reading").
 *
 * None of them needs a history. Each needs "the latest thing of my kind, and
 * whether it is new" -- so each is ONE slot plus a counter:
 *
 *   ARRIVAL   a setText whose text differs from the previous setText. The
 *             setter fires ~650/s, almost all re-sets of the same string;
 *             arrivals are the changes. (This is exactly the record's old
 *             "distinct consecutive" rule.)
 *   PROSE     the newest arrival without markup, its move stamp and a serial.
 *             gt_take_caption() and gt_newest_prose_if_new() read it.
 *
 * ⭐ CONCURRENCY. Writers (the hook) take a TRY-lock and never wait. Readers do
 * not take it: they read a sequence counter either side of their copy and retry
 * on a change. The seq-bracket that failed here before failed because it was
 * bumped on EVERY call (650/s); these slots move only on an arrival, so a
 * reader's microsecond copy virtually never collides. A reader that loses every
 * retry returns FALSE and tries again on the next poll -- the slot still holds
 * the value, so nothing is lost, unlike a lock the hook had to skip. */
static volatile LONG g_slot_wlock;      /* writer try-lock                     */
static volatile LONG g_slot_seq;        /* odd while a write is in progress    */
static char  g_prev_text[GT_TEXT_MAX];  /* previous setText, for arrivals      */

static char  g_prose_text[GT_TEXT_MAX];
static LONG  g_prose_move_seq;
static LONG  g_prose_serial;
/* The newest MARKED-UP arrival (strips, and prompts carrying an icon such as
 * the title screen's "PRESS <ICON DECIDE> TO START"), for announcers that
 * match a known message; the movement path never reads it. */
static char  g_markup_text[GT_TEXT_MAX];
static LONG  g_markup_serial;

/* Stamped by gt_note_focus_move() from the cursor hook. Never read as a
 * timestamp -- only compared for equality/order. */
static volatile LONG g_move_seq;


static BOOL              g_installed;
static gt_install_status g_why = GT_INSTALL_NOT_TRIED;

/* ⚠ Test-only, declared here because BOTH the caption path and the numbered
 * lookup below gate on it. The SHIPPING guard (`g_installed`) is load-bearing --
 * without it the mod reads a recorder no hook is filling -- so it cannot be
 * dropped, and a suite that cannot reach the code cannot test it either.
 * Defined once, near the state it guards, rather than mid-file. */
static BOOL g_focus_test_mode;

gt_install_status gt_install_why(void) { return g_why; }

/* ⭐⭐⭐ THE TEXT SETTER -- setText(this [rcx], const char *s [rdx], ...).
 *
 * This is the target the previous six runs were groping for. It does not need
 * an object to be "populated later": the TEXT ARRIVES AS AN ARGUMENT, which is
 * the shape that has worked every time on this project and that scanning has
 * failed at every time.
 *
 * ⚠⚠ SIGNATURE. The real function takes more than two arguments -- the body
 * reads r8d and r9d (`mov esi,r9d`, `mov ebp,r8d` at 0x1402f0b6a/6d) and a
 * fifth from [rsp+0x130]. menu_cursor's SFX bug was exactly this: a detour that
 * declares too few arguments makes the original read junk from stack slots our
 * frame never filled, and the user HEARD it. So declare six and pass them all
 * through untouched.
 *
 * ⚠ Slot 26 is shared with other classes, and at least one caller passes a
 * 32-BIT value in edx rather than a pointer. Reading rdx as a char* without
 * checking the vptr would dereference an integer. The filter is not optional
 * here even though the target is right. */
typedef void *(*pfn_settext)(void *self, const char *s, int a, int b,
                             int c, int d);
static pfn_settext g_real_settext_n[GT_SETTEXT_COUNT];   /* the four reals */


/* Called by the hook for every string set on one of our objects. ⚠ Runs on the
 * game's thread: no allocation, no I/O, no waiting. A busy writer lock (another
 * game thread mid-write) skips this one string -- it does not block. */
static void slots_note_text(const char *buf)
{
    if (InterlockedCompareExchange(&g_slot_wlock, 1, 0) != 0)
        return;
    /* ⭐ Only an ARRIVAL -- a change from the previous string -- does anything.
     * The common case, the same string re-set every frame, costs this one
     * compare and nothing else. */
    if (strcmp(g_prev_text, buf) != 0) {
        BOOL prose = (strchr(buf, '<') == NULL);

        InterlockedIncrement(&g_slot_seq);          /* odd: write in progress */
        memcpy(g_prev_text, buf, GT_TEXT_MAX);

        if (prose) {
            memcpy(g_prose_text, buf, GT_TEXT_MAX);
            g_prose_move_seq = g_move_seq;
            g_prose_serial++;
        } else {
            memcpy(g_markup_text, buf, GT_TEXT_MAX);
            g_markup_serial++;
        }

        InterlockedIncrement(&g_slot_seq);          /* even: write complete */
    }
    InterlockedExchange(&g_slot_wlock, 0);
}

/* Copy under the sequence bracket. Returns FALSE if every attempt collided
 * with a write -- the caller simply tries again on its next poll. */
#define SLOT_READ(body)                                                     \
    do {                                                                    \
        for (int try_ = 0; try_ < 8; try_++) {                              \
            LONG s1_ = g_slot_seq;                                          \
            if (s1_ & 1) { YieldProcessor(); continue; }                    \
            MemoryBarrier();                                                \
            body                                                            \
            MemoryBarrier();                                                \
            if (g_slot_seq == s1_) { slot_ok_ = TRUE; break; }              \
        }                                                                   \
    } while (0)


static void *settext_body(int which, pfn_settext real, void *self,
                          const char *s, int a, int b, int c, int d)
{
    InterlockedIncrement(&g_settext_calls);
    (void)which;

    /* Identify the object before trusting `s`. Two layers, as everywhere in
     * this file: ask the memory manager, then guard the read.
     *
     * ⭐ BOTH classes are accepted. cGUIObjText and cGUIObjMessage each have
     * these two overloads, and cGUIObjMessage is if anything the more likely
     * holder of menu label text. Accepting one and not the other would repeat
     * the mistake that produced "setText ran 0 times". */
    ULONGLONG vptr = 0;
    BOOL faulted = FALSE;
    BOOL ours = FALSE;
    if (self && !((ULONG_PTR)self & 7u) &&
        mem_readable_run(self, sizeof(vptr)) >= sizeof(vptr)) {
        MEM_GUARDED(faulted, vptr = *(volatile ULONGLONG *)self);
        ours = !faulted &&
               (vptr == GT_VTABLE_ADDR || vptr == GT_VTABLE_MSG);
    }

    if (ours && s) {
        /* Copy the string out on the spot -- it is the caller's buffer and may
         * not outlive this call. Bounded, guarded, and published for the
         * worker to log; NO logging on the game's thread. */
        char buf[GT_TEXT_MAX];
        SIZE_T run = mem_readable_run(s, sizeof(buf) - 1);
        if (run > 0) {
            BOOL f2 = FALSE;
            MEM_GUARDED(f2, memcpy(buf, s, run));
            if (!f2) {
                buf[run < sizeof(buf) ? run : sizeof(buf) - 1] = '\0';

                InterlockedIncrement(&g_with_text);

                /* ⭐⭐⭐ The speech slots. See their declaration. */
                slots_note_text(buf);

                /* ⭐⭐ THE INSTANCE SET: one entry per OBJECT, latest text.
                 *
                 * Distinct from the focus record below, which is an ordered
                 * TRANSCRIPT of distinct strings. This is keyed by object, so
                 * it answers "what does each live element currently say?" --
                 * the question a screen reader needs and the transcript cannot
                 * answer, because it collapses repeats and keeps no identity.
                 *
                 * ⚠ Same try-lock discipline as everything else in this hook:
                 * never block the render thread, drop rather than wait. */
                if (InterlockedCompareExchange(&g_inst_busy, 1, 0) == 0) {
                    LONG n = g_inst_count, i;
                    for (i = 0; i < n; i++) {
                        if (g_inst[i].obj == self)
                            break;
                    }
                    if (i == n && n < GT_INST_MAX) {
                        g_inst[n].obj = self;
                        g_inst[n].sets = 0;
                        InterlockedExchange(&g_inst_count, n + 1);
                        i = n;
                    } else if (i == n) {
                        /* ⛔⛔ THE TABLE MUST FORGET. The first run filled all
                         * 64 slots and then dropped 3600 objects -- and the
                         * ones dropped were the NEWEST, i.e. the screen the
                         * user is actually on. 30 of 64 entries were STALE
                         * objects from screens left long ago.
                         *
                         * ⭐⭐ PREFER A DEAD SLOT. Age alone was not enough, and
                         * the 13:43 run says why in two numbers:
                         *
                         *  - `move_seq` only advances when the CURSOR MOVES, so
                         *    entries arrive in ties -- 15 at move 16, 15 at
                         *    move 10, 12 at move 20. A minimum-by-move_seq scan
                         *    cannot order within a tie and always takes the
                         *    lowest index, so it evicted the same early slots
                         *    repeatedly.
                         *  - meanwhile every `move 0` entry was STALE (freed
                         *    title-screen and main-menu objects) and still held
                         *    a slot ~40 minutes in. The table could already SEE
                         *    they were dead -- gt_instance_report labels them --
                         *    and never acted on it.
                         *
                         * So: find a slot whose object is no longer a live
                         * cGUIObjText and take that first. Only if every entry
                         * is live does age decide. A dead entry costs nothing to
                         * lose; a live one may be the screen the user is on.
                         *
                         * ⚠ THE VALIDATION IS THE SAME ONE THE REPORT USES, and
                         * it must be: a slot this considers dead is exactly a
                         * slot the report would print STALE. Two different
                         * notions of "dead" would make the log stop describing
                         * the table's behaviour.
                         *
                         * ⚠ Cost: one guarded pointer read per entry, on a hook
                         * that already walks the table. Bounded at 64 and only
                         * on the insert path for an object not already present
                         * -- not on the common case, which is a re-set of an
                         * object the table already holds. */
                        LONG victim = -1;
                        for (LONG k = 0; k < GT_INST_MAX; k++) {
                            ULONGLONG vptr = 0;
                            volatile BOOL faulted = FALSE;
                            void *o = g_inst[k].obj;
                            if (!o || ((ULONG_PTR)o & 7u) ||
                                mem_readable_run(o, sizeof(vptr)) <
                                    sizeof(vptr)) {
                                victim = k;          /* unreadable => dead */
                                break;
                            }
                            MEM_GUARDED(faulted,
                                        vptr = *(volatile ULONGLONG *)o);
                            if (faulted || (vptr != GT_VTABLE_ADDR &&
                                            vptr != GT_VTABLE_MSG)) {
                                victim = k;          /* not ours any more */
                                break;
                            }
                        }
                        if (victim < 0) {
                            /* Every entry is still live -- fall back to age. */
                            victim = 0;
                            for (LONG k = 1; k < GT_INST_MAX; k++) {
                                if (g_inst[k].move_seq < g_inst[victim].move_seq)
                                    victim = k;
                            }
                        }
                        g_inst[victim].obj = self;
                        g_inst[victim].sets = 0;
                        g_inst[victim].text[0] = 0;
                        i = victim;
                    }
                    if (i < GT_INST_MAX && g_inst[i].obj == self) {
                        memcpy(g_inst[i].text, buf, GT_TEXT_MAX - 1);
                        g_inst[i].text[GT_TEXT_MAX - 1] = 0;
                        g_inst[i].move_seq = g_move_seq;
                        g_inst[i].sets++;
                    }
                    InterlockedExchange(&g_inst_busy, 0);
                }
            } else {
                InterlockedIncrement(&g_faults);
            }
        }
    } else if (!ours) {
        InterlockedIncrement(&g_other_class);
    }

    return real(self, s, a, b, c, d);
}

/* Four thin detours over one body. ⭐ Each passes its own index so the log can
 * name WHICH overload the shell actually uses -- the question the previous run
 * could not answer, because only one of the four was hooked. */
static void *hook_settext_0(void *self, const char *s, int a, int b, int c, int d)
{ return settext_body(0, g_real_settext_n[0], self, s, a, b, c, d); }
static void *hook_settext_1(void *self, const char *s, int a, int b, int c, int d)
{ return settext_body(1, g_real_settext_n[1], self, s, a, b, c, d); }
static void *hook_settext_2(void *self, const char *s, int a, int b, int c, int d)
{ return settext_body(2, g_real_settext_n[2], self, s, a, b, c, d); }
static void *hook_settext_3(void *self, const char *s, int a, int b, int c, int d)
{ return settext_body(3, g_real_settext_n[3], self, s, a, b, c, d); }

static void *const GT_SETTEXT_HOOKS[GT_SETTEXT_COUNT] = {
    (void *)&hook_settext_0, (void *)&hook_settext_1,
    (void *)&hook_settext_2, (void *)&hook_settext_3
};
static const ULONGLONG GT_SETTEXT_ADDRS[GT_SETTEXT_COUNT] = {
    GT_SETTEXT_A, GT_SETTEXT_B, GT_SETTEXT_C, GT_SETTEXT_D
};
static const char *const GT_SETTEXT_NAMES[GT_SETTEXT_COUNT] = {
    "cGUIObjText.25", "cGUIObjText.26",
    "cGUIObjMessage.25", "cGUIObjMessage.26"
};



void gt_note_focus_move(void)
{
    InterlockedIncrement(&g_move_seq);
}

/* See the declaration of g_focus_test_mode above for why this exists. */
void gt_test_focus_enable(void) { g_focus_test_mode = TRUE; }

/* ⭐ The CAPTION for the current movement: the newest prose the game set, if
 * it arrived after the cursor last moved.
 *
 * ⛔ Deliberately NOT "the most recent string": that is the timing join the
 * rethink note forbids. The stamp is set by the cursor hook, so "belongs to
 * this movement" is an ordering fact, not a time window. A caption stamped
 * with an earlier movement is the previous row's, and is refused.
 *
 * ⭐ Reads the PROSE slot -- one value, so nothing can fill up and nothing
 * from an earlier screen lingers to be found. */
BOOL gt_take_caption(char *out, int outlen)
{
    BOOL slot_ok_ = FALSE;
    char text[GT_TEXT_MAX];
    LONG stamp = -1;

    if (!out || outlen <= 0)
        return FALSE;
    out[0] = '\0';
    if (!g_installed && !g_focus_test_mode)
        return FALSE;
    SLOT_READ({
        memcpy(text, g_prose_text, GT_TEXT_MAX);
        stamp = g_prose_move_seq;
    });
    if (!slot_ok_ || !text[0] || stamp != g_move_seq)
        return FALSE;
    text[GT_TEXT_MAX - 1] = '\0';
    strncpy(out, text, (size_t)outlen - 1);
    out[outlen - 1] = '\0';
    return TRUE;
}

/* ⭐⭐⭐ The newest prose, but ONLY IF IT IS NEW SINCE THE LAST CALL.
 *
 * ⛔⛔ THE BUG THIS EXISTS FOR. The hints announcer once scanned a retained
 * HISTORY for an achievement description, and on the achievements grid read
 * out an unlock condition on every cursor movement with the Hints view never
 * opened. The test is ARRIVAL: each prose arrival is handed out once, and
 * re-opening the view sets the text again, which is a new arrival.
 *
 * ⭐ Keyed on the PROSE slot's serial, not on a position in a buffer -- a
 * position stops rising once a buffer is full, and the reader then calls every
 * new string "already seen".
 *
 * ⚠ Returns FALSE when nothing has arrived since the last call, which is the
 * normal case on every poll. */
static LONG g_prose_taken_serial;

BOOL gt_newest_prose_if_new(char *out, int outlen)
{
    BOOL slot_ok_ = FALSE;
    char text[GT_TEXT_MAX];
    LONG serial = 0;

    if (!out || outlen <= 0)
        return FALSE;
    out[0] = '\0';
    if (!g_installed && !g_focus_test_mode)
        return FALSE;
    SLOT_READ({
        memcpy(text, g_prose_text, GT_TEXT_MAX);
        serial = g_prose_serial;
    });
    if (!slot_ok_ || serial == 0 || serial == g_prose_taken_serial)
        return FALSE;
    g_prose_taken_serial = serial;
    text[GT_TEXT_MAX - 1] = '\0';
    strncpy(out, text, (size_t)outlen - 1);
    out[outlen - 1] = '\0';
    return TRUE;
}

/* The newest marked-up arrival, once (see g_markup_text). */
static LONG g_markup_taken_serial;

BOOL gt_newest_markup_if_new(char *out, int outlen)
{
    BOOL slot_ok_ = FALSE;
    char text[GT_TEXT_MAX];
    LONG serial = 0;

    if (!out || outlen <= 0)
        return FALSE;
    out[0] = '\0';
    if (!g_installed && !g_focus_test_mode)
        return FALSE;
    SLOT_READ({
        memcpy(text, g_markup_text, GT_TEXT_MAX);
        serial = g_markup_serial;
    });
    if (!slot_ok_ || serial == 0 || serial == g_markup_taken_serial)
        return FALSE;
    g_markup_taken_serial = serial;
    text[GT_TEXT_MAX - 1] = '\0';
    strncpy(out, text, (size_t)outlen - 1);
    out[outlen - 1] = '\0';
    return TRUE;
}

/* Does `s` begin with the decimal number `n` followed by '.'?
 *
 * ⚠ Exact-width comparison, not atoi(): atoi("0123") and atoi("12") would both
 * satisfy a numeric test for values they should not, and a prefix compare
 * against "1." would match "1." inside "11.". Formatting the expected prefix and
 * comparing the whole thing is the form with no such gap.
 *
 * ⭐ Both widths are accepted ("1." and "01.") because the padding is the
 * game's presentation choice, not part of the identity. The music list pads to
 * two digits; nothing guarantees another numbered list will. */
static BOOL text_has_number_prefix(const char *s, int n)
{
    char pad[16], bare[16];
    if (!s || n < 0) return FALSE;
    _snprintf(pad,  sizeof(pad),  "%02d.", n);
    _snprintf(bare, sizeof(bare), "%d.",   n);
    pad[sizeof(pad) - 1] = 0; bare[sizeof(bare) - 1] = 0;
    return strncmp(s, pad,  strlen(pad))  == 0 ||
           strncmp(s, bare, strlen(bare)) == 0;
}

BOOL gt_numbered_item(int n, char *out, int outlen)
{
    if (out && outlen > 0) out[0] = 0;
    if ((!g_installed && !g_focus_test_mode) || !out || outlen <= 0 || n < 0)
        return FALSE;
    /* Never block the render thread's hook; a missed lookup is silence. */
    if (InterlockedCompareExchange(&g_inst_busy, 1, 0) != 0)
        return FALSE;

    /* ⚠⚠ volatile because MEM_GUARDED is setjmp/longjmp: a fault inside the
     * loop unwinds to the guard, and a non-volatile local held in a register
     * across that jump is restored to an INDETERMINATE value. `matches` deciding
     * whether a name is spoken and `i` driving the loop are the two worst
     * variables in this function to have quietly rewound.
     *
     * ⭐ -Wclobbered caught this on the first code written after it was added to
     * build.ps1 -- the flag was kept from a reverted change for exactly this
     * reason, and it earned its place immediately. */
    volatile int matches = 0;
    LONG n_ent = g_inst_count;
    for (volatile LONG i = 0; i < n_ent; i++) {
        if (!text_has_number_prefix(g_inst[i].text, n))
            continue;
        /* ⚠ Re-validate the pointer exactly as gt_instance_report does. An
         * entry survives until eviction, so a stale object from a screen left
         * long ago can still hold matching text -- and 30 of 64 entries were
         * stale in the very run this was built from. */
        ULONGLONG vptr = 0;
        BOOL faulted = FALSE;
        void *o = g_inst[i].obj;
        if (!o || ((ULONG_PTR)o & 7u) ||
            mem_readable_run(o, sizeof(vptr)) < sizeof(vptr))
            continue;
        MEM_GUARDED(faulted, vptr = *(volatile ULONGLONG *)o);
        if (faulted || (vptr != GT_VTABLE_ADDR && vptr != GT_VTABLE_MSG))
            continue;
        matches++;
        if (matches == 1) {
            strncpy(out, g_inst[i].text, (size_t)outlen - 1);
            out[outlen - 1] = 0;
        }
    }
    InterlockedExchange(&g_inst_busy, 0);

    /* ⛔ TWO LIVE OBJECTS CLAIMING THE SAME NUMBER IS A CONTRADICTION. It means
     * the table holds another screen's numbered list as well as this one's, and
     * there is no evidence saying which is on screen. Refuse both. */
    if (matches != 1) {
        if (matches > 1)
            log_line("gt: ⚠ %d live objects claim item number %d -- ambiguous, "
                     "naming none.", matches, n);
        out[0] = 0;
        return FALSE;
    }
    return TRUE;
}

/* ⭐⭐⭐ POSITION -> LIVE OBJECT, BY THE OBJECT'S OWN SCREEN COORDINATES.
 *
 * The join two screens were blocked on. A cGUIObjText stores where it is:
 *     +0x040  float X        +0x044  float Y
 * verified in run-2026-09-11-0317 against screens whose row order was ALREADY
 * established independently (Online Play 6 of 6, Lobby 3 of 3, 0 contradictions),
 * and again in ...-0322 on the lobby-ID field itself.
 *
 * ⛔⛔ WHY NOTHING ELSE WILL DO. On the lobby field's six slots, +0x050 reads
 * 0a, 0c, 0b, 0d, 0e, 0f -- slots 2 and 3 INVERTED -- and the instance set's
 * insertion order puts the edited slot FIRST in one run and LAST in another.
 * Either key silently swaps two characters of a code the user is spelling out.
 * The coordinate is the only one that orders them correctly.
 *
 * ⭐ THE AXIS IS DERIVED, NOT ASSUMED. A menu column varies in Y at constant X;
 * a strip varies in X at constant Y. This measures the spread of both across
 * the candidates and sorts by whichever actually varies, so the same function
 * serves the vertical menus and the horizontal lobby field. Assuming Y would
 * have been right for every screen that motivated this and wrong for the one
 * it was built for.
 *
 * ⚠ Candidates are filtered by `match`, supplied by the caller, because the
 * instance set holds several screens at once (30 of 64 entries were stale in
 * the run this was built from). Coordinates order a set; they do not decide
 * membership of it.
 */
/* ⚠ Named, not anonymous: two anonymous struct declarations are DISTINCT types
 * in C, so the swap below cannot assign one to the other. */
typedef struct { float x, y; const char *text; } gt_cand;

BOOL gt_item_at_position(int position, int total, gt_cand_fn match, void *ctx,
                         char *out, int outlen)
{
    gt_cand cand[GT_INST_MAX];
    volatile int n_cand = 0;

    if (out && outlen > 0) out[0] = 0;
    if ((!g_installed && !g_focus_test_mode) || !out || outlen <= 0)
        return FALSE;
    if (position < 1 || total < 1 || position > total)
        return FALSE;
    if (InterlockedCompareExchange(&g_inst_busy, 1, 0) != 0)
        return FALSE;

    LONG n_ent = g_inst_count;
    for (volatile LONG i = 0; i < n_ent && n_cand < GT_INST_MAX; i++) {
        void *o = g_inst[i].obj;
        ULONGLONG vptr = 0;
        BOOL faulted = FALSE;
        unsigned char buf[GT_CLASS_SIZE];

        if (!o || ((ULONG_PTR)o & 7u))
            continue;
        if (!g_inst[i].text[0])
            continue;
        if (match && !match(g_inst[i].text, ctx))
            continue;
        /* ⚠ Re-validate: an entry survives until eviction, so a stale object
         * from a screen left long ago can still hold matching text. */
        if (mem_readable_run(o, sizeof(vptr)) < sizeof(vptr))
            continue;
        MEM_GUARDED(faulted, vptr = *(volatile ULONGLONG *)o);
        if (faulted || (vptr != GT_VTABLE_ADDR && vptr != GT_VTABLE_MSG))
            continue;
        /* ⛔⛔ mem_readable_run FIRST, then the guard. A guarded memcpy across
         * a bad page is NOT reliably caught -- case C of run_span_test. */
        if (mem_readable_run(o, GT_CLASS_SIZE) < GT_CLASS_SIZE)
            continue;
        if (!mem_copy(buf, o, GT_CLASS_SIZE))
            continue;

        memcpy((void *)&cand[n_cand].x, buf + 0x40, sizeof(float));
        memcpy((void *)&cand[n_cand].y, buf + 0x44, sizeof(float));
        /* ⚠ Reject NaN/inf outright: they make a comparison sort inconsistent,
         * which is undefined behaviour, not merely a wrong order. */
        if (!(cand[n_cand].x == cand[n_cand].x) ||
            !(cand[n_cand].y == cand[n_cand].y))
            continue;
        cand[n_cand].text = g_inst[i].text;
        n_cand++;
    }

    /* ⛔ THE COUNT MUST MATCH THE SCREEN. Fewer candidates than the cursor
     * reports means some rows are missing from the set and position N is not
     * the Nth candidate; more means another screen's objects are mixed in.
     * Either way the ordering is not this screen's, so refuse. */
    if (n_cand != total) {
        InterlockedExchange(&g_inst_busy, 0);
        return FALSE;
    }

    /* ⭐ Which axis is this screen laid out on? Sort by the one that VARIES. */
    {
        float xmin = cand[0].x, xmax = cand[0].x;
        float ymin = cand[0].y, ymax = cand[0].y;
        for (int i = 1; i < n_cand; i++) {
            if (cand[i].x < xmin) xmin = cand[i].x;
            if (cand[i].x > xmax) xmax = cand[i].x;
            if (cand[i].y < ymin) ymin = cand[i].y;
            if (cand[i].y > ymax) ymax = cand[i].y;
        }
        BOOL by_x = (xmax - xmin) > (ymax - ymin);

        /* Insertion sort: n is at most 64 and typically under 10. */
        for (int i = 1; i < n_cand; i++) {
            for (int j = i; j > 0; j--) {
                float a = by_x ? cand[j].x     : cand[j].y;
                float b = by_x ? cand[j - 1].x : cand[j - 1].y;
                if (a >= b) break;
                gt_cand t = cand[j];
                cand[j] = cand[j - 1];
                cand[j - 1] = t;
            }
        }

        /* ⛔ TWO OBJECTS AT THE SAME COORDINATE CANNOT BE ORDERED. Speaking
         * either would be a coin flip on which row the user is standing on. */
        for (int i = 1; i < n_cand; i++) {
            float a = by_x ? cand[i].x     : cand[i].y;
            float b = by_x ? cand[i - 1].x : cand[i - 1].y;
            if (a == b) {
                InterlockedExchange(&g_inst_busy, 0);
                return FALSE;
            }
        }

        strncpy(out, cand[position - 1].text, (size_t)outlen - 1);
        out[outlen - 1] = 0;
    }

    InterlockedExchange(&g_inst_busy, 0);
    return out[0] != 0;
}

/* --- install -------------------------------------------------------------
 *
 * The expected first bytes of 0x1402fd6d0:
 *     push rbx; sub rsp,0x30   = 40 53 48 83 ec 30
 * SIX bytes across two whole instructions, so MinHook's five-byte patch ends
 * on a clean boundary. ⭐ And find_callers.py --jmp found zero branches into
 * addr+1..+4, so nothing can land inside the patch.
 *
 * ⭐⭐ THE PROPERTY THAT MATTERS MOST is not visible in these bytes: this
 * function has ZERO direct callers, so the vtable is the only way to reach it.
 * The previous target had a perfectly good prologue and was still wrong,
 * because it was a shared helper three sites called directly. A prologue check
 * confirms WHICH CODE we patched; it says nothing about WHOSE OBJECTS arrive.
 *
 * The prologue is re-checked here at runtime because the exe is Enigma-packed
 * and these addresses hold ciphertext until unpack completes; hooking early
 * would patch encrypted bytes. */

BOOL gt_install(void)
{
    if (g_installed)
        return TRUE;

    MH_STATUS st = MH_Initialize();
    if (st != MH_OK && st != MH_ERROR_ALREADY_INITIALIZED) {
        log_line("gt: MH_Initialize failed (%d).", (int)st);
        g_why = GT_INSTALL_MINHOOK_FAILED;
        return FALSE;
    }

    /* ⭐⭐⭐ THE TEXT SETTER -- the hook this module now exists for.
     * `setText(this, const char *s, ...)`: the string arrives as an ARGUMENT,
     * so there is nothing to guess and nothing to wait for. See the header for
     * how it was derived, and why the vptr filter is still required. */
    /* ⭐⭐ ALL FOUR OVERLOADS. The previous run hooked one and reported
     * "setText ran 0 times" -- the class was right, the overload was not. All
     * four write +0xd0 and share this prologue; two belong to cGUIObjText and
     * two to cGUIObjMessage. Hooking one and guessing is what cost that run. */
    static const BYTE SETTEXT_PROLOGUE[] = { 0x48, 0x89, 0x5c, 0x24, 0x08 };
    int settext_installed = 0, bad_protect = 0, bad_prologue = 0;
    for (int i = 0; i < GT_SETTEXT_COUNT; i++) {
        void *x = (void *)(ULONG_PTR)GT_SETTEXT_ADDRS[i];
        MEMORY_BASIC_INFORMATION xmbi;
        BYTE xpro[sizeof(SETTEXT_PROLOGUE)];

        if (VirtualQuery(x, &xmbi, sizeof(xmbi)) != sizeof(xmbi) ||
            xmbi.State != MEM_COMMIT ||
            !(xmbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ |
                              PAGE_EXECUTE_READWRITE |
                              PAGE_EXECUTE_WRITECOPY))) {
            log_line("gt: ⚠ %s at 0x%llx is not committed executable memory -- "
                     "skipped.", GT_SETTEXT_NAMES[i], GT_SETTEXT_ADDRS[i]);
            bad_protect++;
            continue;
        }
        if (!mem_copy(xpro, x, sizeof(xpro)) ||
            memcmp(xpro, SETTEXT_PROLOGUE, sizeof(xpro)) != 0) {
            log_line("gt: ⚠ %s at 0x%llx carries %02x %02x %02x %02x %02x, not "
                     "the expected %02x %02x %02x %02x %02x -- skipped.",
                     GT_SETTEXT_NAMES[i], GT_SETTEXT_ADDRS[i],
                     xpro[0], xpro[1], xpro[2], xpro[3], xpro[4],
                     SETTEXT_PROLOGUE[0], SETTEXT_PROLOGUE[1],
                     SETTEXT_PROLOGUE[2], SETTEXT_PROLOGUE[3],
                     SETTEXT_PROLOGUE[4]);
            bad_prologue++;
            continue;
        }
        if (MH_CreateHook(x, GT_SETTEXT_HOOKS[i],
                          (void **)&g_real_settext_n[i]) != MH_OK ||
            MH_EnableHook(x) != MH_OK) {
            MH_RemoveHook(x);
            g_real_settext_n[i] = NULL;
            log_line("gt: ⚠ could not hook %s at 0x%llx -- skipped.",
                     GT_SETTEXT_NAMES[i], GT_SETTEXT_ADDRS[i]);
            continue;
        }
        settext_installed++;
    }

    /* ⚠ A PARTIAL install is reported, not silently accepted: if only some of
     * the four are live, a zero from the others means nothing. */
    if (settext_installed == 0) {
        log_line("gt: ⛔ none of the %d setText overloads could be hooked.",
                 GT_SETTEXT_COUNT);
        /* Name the layer that refused: nothing is written before these. */
        g_why = bad_protect == GT_SETTEXT_COUNT ? GT_INSTALL_BAD_PROTECT :
                bad_prologue ? GT_INSTALL_BAD_PROLOGUE : GT_INSTALL_MINHOOK_FAILED;
        return FALSE;
    }


    g_installed = TRUE;
    g_why = GT_INSTALL_OK;
    return TRUE;
}

void gt_remove(void)
{
    if (!g_installed)
        return;
    for (int i = 0; i < GT_SETTEXT_COUNT; i++) {
        if (!g_real_settext_n[i])
            continue;
        void *x = (void *)(ULONG_PTR)GT_SETTEXT_ADDRS[i];
        MH_DisableHook(x);
        MH_RemoveHook(x);
        g_real_settext_n[i] = NULL;
    }

    g_installed = FALSE;
}

void gt_get_stats(gt_stats *out)
{
    memset(out, 0, sizeof(*out));
    out->installed     = g_installed;
    out->faults        = InterlockedCompareExchange(&g_faults, 0, 0);
    out->other_class   = InterlockedCompareExchange(&g_other_class, 0, 0);
    out->with_text     = InterlockedCompareExchange(&g_with_text, 0, 0);
    out->settext_calls = InterlockedCompareExchange(&g_settext_calls, 0, 0);
}

/* --- test seams ----------------------------------------------------------
 *
 * ⛔⛔ The stand-in returns a value the TEST chose; it does not compute one
 * plausibly. A stand-in that re-derives what the shipping code derives makes a
 * broken mechanism and a working one indistinguishable -- this project has
 * shipped that mistake twice. */
static void *g_sim_ret;


/* The stand-in "original" ctor. ⛔ It returns a value the TEST recognises
 * rather than computing a plausible one -- a stand-in that re-derives what the
 * shipping code derives leaves a broken mechanism indistinguishable from a
 * working one. */
/* ⛔ Returns a value the TEST chose, and records nothing itself -- a stand-in
 * that re-derived what the detour derives would leave a broken detour and a
 * working one indistinguishable. */
static void *fake_settext(void *self, const char *s, int a, int b, int c, int d)
{
    (void)self; (void)s; (void)a; (void)b; (void)c; (void)d;
    return g_sim_ret;
}


void *gt_test_settext_body(void *self, const char *s, char *out, int outlen)
{
    /* ⭐ Drives the SHIPPING shared body via overload 1 (cGUIObjText slot 26).
     * All four detours are one-line wrappers over settext_body(), so exercising
     * one exercises the mechanism; the per-overload counters are what the LIVE
     * run distinguishes, and no offline test can tell which the game calls. */
    g_sim_ret = (void *)(ULONG_PTR)0xFEEDFACE00112233ULL;
    pfn_settext saved = g_real_settext_n[1];
    g_real_settext_n[1] = (pfn_settext)fake_settext;
    void *r = settext_body(1, g_real_settext_n[1], self, s, 1, 2, 3, 4);
    g_real_settext_n[1] = saved;
    if (out && outlen > 0) {
        strncpy(out, g_prev_text, (size_t)outlen - 1);
        out[outlen - 1] = 0;
    }
    return r;
}


/* Test seams for the instance set. The table is static and object-keyed, so a
 * test must be able to ask "how many objects?" and "what does THIS one say?" --
 * asserting the log text instead would test the formatter, not the table. */

int gt_test_instance_count(void)
{
    return (int)g_inst_count;
}

int gt_test_instance_text(void *obj, char *out, int outlen)
{
    if (out && outlen > 0) out[0] = 0;
    for (LONG i = 0; i < g_inst_count; i++) {
        if (g_inst[i].obj != obj)
            continue;
        if (out && outlen > 0) {
            strncpy(out, g_inst[i].text, (size_t)outlen - 1);
            out[outlen - 1] = 0;
        }
        return (int)g_inst[i].sets;
    }
    return 0;
}

/* ⭐⭐ Walk the instance set for widgets belonging to ONE screen, identified by
 * the parent pointer the game stamps at +0x088. See gui_text.h.
 *
 * ⚠ Both entry points share this so the validation sequence exists once: the
 * pointer checks, the vptr re-validation and the mem_readable_run-before-copy
 * ordering are the same five lines gt_item_at_position() uses, and a second
 * copy of them would be a second place to get them wrong. */
typedef struct { float x, y; const char *text; const void *obj; unsigned stamp; } gt_widget;

static int widgets_of(const void *screen, float want_x, gt_widget *out, int cap)
{
    volatile int n = 0;    /* survives a fault recovery (-Wclobbered) */
    LONG n_ent = g_inst_count;

    if (!screen)
        return 0;
    for (volatile LONG i = 0; i < n_ent && n < cap; i++) {
        void *o = g_inst[i].obj;
        ULONGLONG vptr = 0;
        BOOL faulted = FALSE;
        unsigned char buf[GT_CLASS_SIZE];
        void *parent = NULL;
        float x = 0.f, y = 0.f;

        if (!o || ((ULONG_PTR)o & 7u) || !g_inst[i].text[0])
            continue;
        /* ⭐⭐ A WHITESPACE-ONLY LABEL IS A POOLED SLOT, NOT A WIDGET. The game
         * keeps one object per possible row and BLANKS the unused ones to " "
         * instead of destroying them. Measured: every 7-row pause menu in five
         * runs (2026-09-11) held 8 objects at x=362, the 8th a " " at y=785 --
         * exactly where the 8-row variant draws "Quit". Counted, it made the
         * CVS2 intro's pause menu read 8 labels against 7 rows and speak bare
         * positions. Dropping blanks cannot misname a row: a real row that was
         * blank would make the count disagree, and the caller refuses. */
        {
            const char *q = g_inst[i].text;
            while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')
                q++;
            if (!*q)
                continue;
        }
        if (mem_readable_run(o, sizeof(vptr)) < sizeof(vptr))
            continue;
        MEM_GUARDED(faulted, vptr = *(volatile ULONGLONG *)o);
        if (faulted || (vptr != GT_VTABLE_ADDR && vptr != GT_VTABLE_MSG))
            continue;
        /* ⛔⛔ mem_readable_run FIRST, then the guarded copy -- case C of
         * run_span_test measured a guarded memcpy across a bad page going
         * UNCAUGHT. The guard is a net for the race, never the check. */
        if (mem_readable_run(o, GT_CLASS_SIZE) < GT_CLASS_SIZE)
            continue;
        if (!mem_copy(buf, o, GT_CLASS_SIZE))
            continue;

        memcpy(&parent, buf + 0x88, sizeof(parent));
        if (parent != screen)
            continue;
        memcpy(&x, buf + 0x40, sizeof(float));
        memcpy(&y, buf + 0x44, sizeof(float));
        if (!(x == x) || !(y == y))         /* reject NaN: breaks every compare */
            continue;
        if (want_x >= 0.f && !(x > want_x - GT_COORD_EPS &&
                               x < want_x + GT_COORD_EPS))
            continue;
        out[n].x = x;
        out[n].y = y;
        out[n].text = g_inst[i].text;
        out[n].obj = o;
        memcpy(&out[n].stamp, buf + GT_STAMP_OFF, sizeof out[n].stamp);
        n++;
    }
    return n;
}

/* Sort a widget set by Y, top to bottom, and refuse on a shared Y.
 * ⚠ Two rows at one coordinate means the ordering is not this screen's -- and
 * ONE copy of this rule, shared by every caller, so it cannot drift. */
static BOOL sort_by_y(gt_widget *w, int n)
{
    /* n <= 64 on the worker thread, so an insertion sort is the right amount
     * of machinery. */
    for (int i = 1; i < n; i++) {
        gt_widget t = w[i];
        int j = i - 1;
        while (j >= 0 && w[j].y > t.y) { w[j + 1] = w[j]; j--; }
        w[j + 1] = t;
    }
    for (int i = 1; i < n; i++)
        if (w[i].y > w[i-1].y - GT_COORD_EPS && w[i].y < w[i-1].y + GT_COORD_EPS)
            return FALSE;
    return TRUE;
}

BOOL gt_widget_of(const void *screen, float x, float y, char *out, int outlen)
{
    gt_widget w[GT_INST_MAX];
    int n, hit = -1;

    if (out && outlen > 0) out[0] = 0;
    if ((!g_installed && !g_focus_test_mode) || !out || outlen <= 0)
        return FALSE;
    if (InterlockedCompareExchange(&g_inst_busy, 1, 0) != 0)
        return FALSE;
    n = widgets_of(screen, x, w, GT_INST_MAX);
    InterlockedExchange(&g_inst_busy, 0);

    for (int i = 0; i < n; i++) {
        if (y >= 0.f && !(w[i].y > y - GT_COORD_EPS && w[i].y < y + GT_COORD_EPS))
            continue;
        if (hit >= 0)
            return FALSE;                   /* two matches is a contradiction */
        hit = i;
    }
    if (hit < 0)
        return FALSE;
    _snprintf(out, (size_t)outlen, "%s", w[hit].text);
    out[outlen - 1] = 0;
    return out[0] != 0;
}

/* ---- the game's GUI tree, read-only (see gt_part_text in the header) ---- */

#define GT_TREE_VISITS 4096       /* hard cap: a cycle or a torn tree stops here */

static BOOL tree_ptr(const void *at, void **out)
{
    *out = NULL;
    if (!at || ((ULONG_PTR)at & 7u) || !mem_readable(at, sizeof(void *)))
        return FALSE;
    return mem_copy(out, at, sizeof(void *));
}

static BOOL tree_int(const void *at, int *out)
{
    *out = 0;
    if (!at || !mem_readable(at, sizeof(int)))
        return FALSE;
    return mem_copy(out, at, sizeof(int));
}

/* Depth-first, as the game's own recursive search, with an explicit stack.
 * id_off / child_off / next_off select which of the two trees is walked. */
static void *tree_find(void *root, int want, int id_off, int child_off,
                       int next_off)
{
    void *stack[256];
    int sp = 0, visits = 0;

    if (root)
        stack[sp++] = root;
    while (sp > 0 && visits++ < GT_TREE_VISITS) {
        void *n = stack[--sp], *child = NULL, *next = NULL;
        int id;
        if (!tree_int((char *)n + id_off, &id))
            continue;
        if (id == want)
            return n;
        /* Sibling first onto the stack so the child is searched first,
         * matching the game's order (child subtree, then the next sibling).
         * ⚠ Never the ROOT's sibling: the game searches the node and what
         * hangs below it only, and the root's neighbour is another part. */
        if (n != root &&
            tree_ptr((char *)n + next_off, &next) && next && sp < 256)
            stack[sp++] = next;
        if (tree_ptr((char *)n + child_off, &child) && child && sp < 256)
            stack[sp++] = child;
    }
    return NULL;
}

static void *part_child_obj(const void *screen, int part_id, int child)
{
    void *root = NULL, *part, *objs = NULL;
    if (!screen || !tree_ptr((const char *)screen + 0x108, &root) || !root)
        return NULL;
    part = tree_find(root, part_id, 0x08, 0x68, 0x70);
    if (!part || !tree_ptr((char *)part + 0x100, &objs) || !objs)
        return NULL;
    return tree_find(objs, child, 0x50, 0x70, 0x78);
}

/* The text last set on `obj`, from the setText record. */
static BOOL obj_text(const void *obj, char *out, int outlen)
{
    ULONGLONG vptr = 0;
    BOOL found = FALSE;

    out[0] = 0;
    if (!obj || !mem_readable(obj, sizeof(vptr)) ||
        !mem_copy(&vptr, obj, sizeof(vptr)) ||
        (vptr != GT_VTABLE_ADDR && vptr != GT_VTABLE_MSG))
        return FALSE;
    if (InterlockedCompareExchange(&g_inst_busy, 1, 0) != 0)
        return FALSE;
    for (LONG i = 0; i < g_inst_count; i++) {
        if (g_inst[i].obj == obj && g_inst[i].text[0]) {
            _snprintf(out, (size_t)outlen, "%s", g_inst[i].text);
            out[outlen - 1] = 0;
            found = TRUE;
            break;
        }
    }
    InterlockedExchange(&g_inst_busy, 0);
    return found;
}

BOOL gt_part_sub_text(const void *screen, int part_id, int child, int sub,
                      char *out, int outlen)
{
    void *obj, *subroot = NULL, *o2;
    if (out && outlen > 0) out[0] = 0;
    if ((!g_installed && !g_focus_test_mode) || !out || outlen <= 0)
        return FALSE;
    obj = part_child_obj(screen, part_id, child);
    if (!obj || !tree_ptr((char *)obj + 0xf0, &subroot) || !subroot)
        return FALSE;
    o2 = tree_find(subroot, sub, 0x50, 0x70, 0x78);
    if (!o2 || !obj_text(o2, out, outlen))
        return FALSE;
    for (const char *q = out; *q; q++)
        if (*q != ' ' && *q != '\t')
            return TRUE;
    out[0] = 0;
    return FALSE;
}

BOOL gt_part_anim(const void *screen, int part_id, int *anim)
{
    void *root = NULL, *part, *objs = NULL, *rec = NULL;
    if (anim) *anim = 0;
    if ((!g_installed && !g_focus_test_mode) || !screen || !anim)
        return FALSE;
    if (!tree_ptr((const char *)screen + 0x108, &root) || !root)
        return FALSE;
    part = tree_find(root, part_id, 0x08, 0x68, 0x70);
    if (!part || !tree_ptr((char *)part + 0x100, &objs) || !objs ||
        !tree_ptr((char *)objs + 0xb8, &rec) || !rec)
        return FALSE;
    return tree_int(rec, anim);
}

BOOL gt_part_text(const void *screen, int part_id, int child,
                  char *out, int outlen)
{
    void *obj;
    if (out && outlen > 0) out[0] = 0;
    if ((!g_installed && !g_focus_test_mode) || !out || outlen <= 0)
        return FALSE;
    obj = part_child_obj(screen, part_id, child);
    if (!obj || !obj_text(obj, out, outlen))
        return FALSE;
    /* A pooled slot the game blanked is not text. */
    for (const char *q = out; *q; q++)
        if (*q != ' ' && *q != '\t')
            return TRUE;
    out[0] = 0;
    return FALSE;
}

int gt_screen_texts(const void *screen, gt_cand_fn fn, void *ctx)
{
    gt_widget w[GT_INST_MAX];
    /* static: 16 KB is too much for the worker's frame, and only the worker
     * thread calls this. */
    static char copy[GT_INST_MAX][GT_TEXT_MAX];
    int n;

    if ((!g_installed && !g_focus_test_mode) || !screen || !fn)
        return 0;
    if (InterlockedCompareExchange(&g_inst_busy, 1, 0) != 0)
        return 0;
    n = widgets_of(screen, -1.0f, w, GT_INST_MAX);
    /* Copy the texts out while the table is held -- the hook may overwrite an
     * entry the moment it is released. */
    for (int i = 0; i < n; i++) {
        strncpy(copy[i], w[i].text, GT_TEXT_MAX - 1);
        copy[i][GT_TEXT_MAX - 1] = 0;
    }
    InterlockedExchange(&g_inst_busy, 0);

    for (int i = 0; i < n; i++)
        fn(copy[i], ctx);
    return n;
}

BOOL gt_column_y(const void *screen, float x, int position, float *out_y)
{
    gt_widget w[GT_INST_MAX];
    int n;

    if (!out_y || position < 1)
        return FALSE;
    if ((!g_installed && !g_focus_test_mode))
        return FALSE;
    if (InterlockedCompareExchange(&g_inst_busy, 1, 0) != 0)
        return FALSE;
    n = widgets_of(screen, x, w, GT_INST_MAX);
    InterlockedExchange(&g_inst_busy, 0);

    /* ⚠ ONE sort, shared with gt_column_item() -- two copies of an ordering
     * rule is two places for it to drift. */
    if (position > n || !sort_by_y(w, n))
        return FALSE;
    *out_y = w[position - 1].y;
    return TRUE;
}

int gt_column_count(const void *screen, float x)
{
    gt_widget w[GT_INST_MAX];
    int n;

    if (!g_installed && !g_focus_test_mode)
        return 0;
    if (InterlockedCompareExchange(&g_inst_busy, 1, 0) != 0)
        return 0;
    n = widgets_of(screen, x, w, GT_INST_MAX);
    InterlockedExchange(&g_inst_busy, 0);
    return n;
}

static BOOL format_row(gt_widget *w, int n, const gt_widget *p, int np, int position,
                       char *out, int outlen, BOOL by_stamp);

BOOL gt_column_item(const void *screen, float x, float pair_x, int position,
                    char *out, int outlen)
{
    gt_widget w[GT_INST_MAX], p[GT_INST_MAX];
    int n, np = 0;

    if (out && outlen > 0) out[0] = 0;
    if ((!g_installed && !g_focus_test_mode) || !out || outlen <= 0 ||
        position < 1)
        return FALSE;
    if (InterlockedCompareExchange(&g_inst_busy, 1, 0) != 0)
        return FALSE;
    n = widgets_of(screen, x, w, GT_INST_MAX);
    if (pair_x >= 0.f)
        np = widgets_of(screen, pair_x, p, GT_INST_MAX);
    InterlockedExchange(&g_inst_busy, 0);

    return format_row(w, n, p, np, position, out, outlen, FALSE);
}

/* The page now showing (gui_text.h, GT_STAMP_OFF). TRUE when a selection
 * was made: the column then holds only the labels written in its latest
 * write, and *since is the earliest stamp of that write. */
static BOOL page_select(gt_widget *w, int *n, int total, unsigned *since)
{
    unsigned newest;
    int k = 0;

    if (total < 0 || *n == total || *n <= 0)
        return FALSE;
    newest = w[0].stamp;
    for (int i = 1; i < *n; i++)
        if ((int)(w[i].stamp - newest) > 0)
            newest = w[i].stamp;
    for (int i = 0; i < *n; i++)
        if ((int)(newest - w[i].stamp) <= GT_PAGE_SLACK)
            w[k++] = w[i];
    *n = k;
    *since = newest - GT_PAGE_SLACK;
    return TRUE;
}

int gt_page_count(const void *screen, float x, int total)
{
    gt_widget w[GT_INST_MAX];
    unsigned since;
    int n;

    if (!g_installed && !g_focus_test_mode)
        return 0;
    if (InterlockedCompareExchange(&g_inst_busy, 1, 0) != 0)
        return 0;
    n = widgets_of(screen, x, w, GT_INST_MAX);
    InterlockedExchange(&g_inst_busy, 0);
    page_select(w, &n, total, &since);
    return n;
}

BOOL gt_page_item(const void *screen, float x, float pair_x, int total, int position,
                  char *out, int outlen)
{
    gt_widget w[GT_INST_MAX], p[GT_INST_MAX];
    unsigned since = 0;
    int n, np = 0;

    if (out && outlen > 0) out[0] = 0;
    if ((!g_installed && !g_focus_test_mode) || !out || outlen <= 0 ||
        position < 1)
        return FALSE;
    if (InterlockedCompareExchange(&g_inst_busy, 1, 0) != 0)
        return FALSE;
    n = widgets_of(screen, x, w, GT_INST_MAX);
    if (pair_x >= 0.f)
        np = widgets_of(screen, pair_x, p, GT_INST_MAX);
    InterlockedExchange(&g_inst_busy, 0);

    if (page_select(w, &n, total, &since) && n != total)
        return FALSE;
    return format_row(w, n, p, np, position, out, outlen, TRUE);
}

/* One row's label, with the value sharing its Y. Shared by every column read
 * so the pairing rules exist once.
 *
 * by_stamp (the settings-page reads): a value written BEFORE its row label is
 * not that row's value. Leaving a shorter page leaves its values alive too:
 * CVS1's page-1 "Normal" stayed on the EX page's "Default" row, and the EX
 * page's Coin Mode "Free Play" came back on Game Difficulty -- the one row
 * whose own value is a graphic, with no text object to collide with. Every
 * real value in the live stamps was written with or after its row. */
static BOOL format_row(gt_widget *w, int n, const gt_widget *p, int np, int position,
                       char *out, int outlen, BOOL by_stamp)
{
    if (position > n || !sort_by_y(w, n))
        return FALSE;

    const gt_widget *me = &w[position - 1];
    /* ⚠ Paired by Y, never by ordinal -- the columns can differ in length. */
    const char *mate = NULL;
    for (int i = 0; i < np; i++)
        if (p[i].y > me->y - GT_COORD_EPS && p[i].y < me->y + GT_COORD_EPS &&
            (!by_stamp || (int)(p[i].stamp - me->stamp) >= -GT_PAGE_SLACK)) {
            if (mate) { mate = NULL; break; }   /* two partners: refuse */
            mate = p[i].text;
        }

    /* ⭐⭐ A BLANKED MATE IS NOT A MATE. The game POOLS one pair object per row
     * and BLANKS it -- a single space -- when the row has nothing to show,
     * instead of destroying it. Measured: every x=633 object ever seen holding
     * " " was also seen holding real text, so it is a live, resident,
     * Y-aligned widget that passes widgets_of()'s `text[0]` filter (which
     * rejects "" but not " ").
     *
     * ⛔ Without this, row 4 reads " Jinchu Watari,  " -- a name, a comma and a
     * pause the player cannot interpret. Case 54 is exactly that string, and it
     * was seen to FAIL with this trim removed while case 53 stayed green. */
    if (mate) {
        const char *q = mate;
        while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')
            q++;
        if (!*q)
            mate = NULL;
    }

    if (mate)
        _snprintf(out, (size_t)outlen, "%s, %s", me->text, mate);
    else
        _snprintf(out, (size_t)outlen, "%s", me->text);
    out[outlen - 1] = 0;
    return out[0] != 0;
}

void gt_test_reset(void)
{
    g_faults = g_other_class = g_with_text = 0;
    g_settext_calls = 0;
    /* ⚠ The focus channel too. A case that inherits the previous case's
     * records would assert against evidence it did not produce -- and would
     * PASS while testing nothing, which is the worst shape of green. */
    g_inst_count = 0; g_inst_busy = 0;
    for (int i = 0; i < GT_INST_MAX; i++) {
        g_inst[i].obj = NULL; g_inst[i].text[0] = 0;
        g_inst[i].move_seq = 0; g_inst[i].sets = 0;
    }
    /* The speech slots. ⚠ The published prompt table is NOT cleared: it is
     * the language's prompt set, not per-screen state, and the worker only
     * republishes it when the language changes. */
    g_slot_wlock = 0;
    g_slot_seq = 0;
    g_prev_text[0] = 0;
    g_prose_text[0] = 0;
    g_prose_move_seq = 0;
    g_prose_serial = 0;
    g_prose_taken_serial = 0;
    g_markup_text[0] = 0;
    g_markup_serial = 0;
    g_markup_taken_serial = 0;
    g_move_seq = 0;
}
