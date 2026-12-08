/* The production scan thread against real guarded allocations: the address
 * range is restricted to a 32-MB test allocation, everything else is real.
 * test_gmd_discovery.c covers the scan logic itself under GMD_SCAN_SYNC. */
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

static BYTE *test_base;
static SIZE_T test_size;
static void test_system_info(LPSYSTEM_INFO info)
{
    GetSystemInfo(info);
    info->lpMinimumApplicationAddress = test_base;
    info->lpMaximumApplicationAddress = test_base + test_size;
}
#define GetSystemInfo test_system_info
#define GMD_HINT_FILE ""   /* never read or write a hint file here */
#include "../src/gmd_find.c"
#undef GetSystemInfo

static volatile LONG passes_logged;
void log_line(const char *fmt, ...)
{
    if (strstr(fmt, "discovery pass ended")) InterlockedIncrement(&passes_logged);
}
static int fails, checks;
#define CHECK(c) do { ++checks; if (!(c)) { ++fails; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static double max_ms;

/* Poll like the worker (10-ms ticks) until resolved or `ms` elapses. */
static BOOL resolve_within(DWORD ms, DWORD *took)
{
    ULONGLONG start = GetTickCount64();
    LARGE_INTEGER a, b, f;
    QueryPerformanceFrequency(&f);
    while (GetTickCount64() - start < ms) {
        QueryPerformanceCounter(&a);
        BOOL ready = gmd_text_ready();
        QueryPerformanceCounter(&b);
        double t = 1000.0 * (b.QuadPart - a.QuadPart) / f.QuadPart;
        if (t > max_ms) max_ms = t;
        if (ready) { if (took) *took = (DWORD)(GetTickCount64() - start); return TRUE; }
        Sleep(10);
    }
    return FALSE;
}

static void plant(BYTE *base)
{
    BYTE *labels = base + 0x30000;
    SIZE_T pos = 0;
    for (int i = 0; i < GMD_NPROBES; ++i) {
        const gmd_probe *p = &g_gmd_probes[i];
        BYTE *e = base + ENT_SIZE * p->index;
        unsigned sid = p->index;
        UINT64 ptr = (UINT64)(uintptr_t)(labels + pos);
        memcpy(e, &sid, 4);
        memcpy(e + 4, &p->hash1, 4);
        memcpy(e + 8, &p->hash2, 4);
        memcpy(e + 16, &ptr, 8);
        strcpy((char *)labels + pos, p->label);
        pos += strlen(p->label) + 1;
    }
    strcpy((char *)base + 0x120000, "Japonais [jp]");
    strcpy((char *)base + 0x1b0000, "Japanese [jp]");
}

int main(void)
{
    DWORD took = 0;
    test_size = 32 * 1024 * 1024;
    test_base = VirtualAlloc(NULL, test_size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!test_base) return 2;
    memset(test_base, 0x22, test_size);
    BYTE *table = test_base + 16 * 1024 * 1024;
    memset(table, 0, 0x200000);
    plant(table);
    gmd_test_set_expected_language("eng");

    /* First resolution: the poll never scans, the thread does. */
    CHECK(resolve_within(5000, &took));
    CHECK(g_text_blob == table + 0x1b0000);
    printf("first resolution %lu ms\n", took);

    /* A language change restarts the thread's pass and selects the other blob. */
    gmd_test_set_expected_language("fre");
    CHECK(gmd_text_recheck_language());
    CHECK(resolve_within(5000, NULL));
    CHECK(g_text_blob == table + 0x120000);

    /* Invalidation while resolved restarts the scan from the bottom. */
    gmd_text_invalidate();
    CHECK(gmd_text_count() == 0);
    CHECK(resolve_within(5000, NULL));
    CHECK(g_text_blob == table + 0x120000);

    /* No table: the thread finishes a pass, backs off, and finds a table
     * planted afterwards. A thread that stopped after one pass fails here. */
    gmd_text_invalidate();
    memset(table, 0, 0x200000);
    LONG before = passes_logged;
    CHECK(!resolve_within(1500, NULL));
    CHECK(passes_logged > before);
    plant(table);
    gmd_test_set_expected_language("eng");
    CHECK(resolve_within(5000, NULL));
    CHECK(g_text_blob == table + 0x1b0000);

    /* A remembered address still wins without the scan. */
    gmd_text_invalidate();
    CHECK(!gmd_text_ready());
    g_discovery.remembered = (uintptr_t)table;
    CHECK(resolve_within(5000, NULL));
    CHECK(g_text_blob == table + 0x1b0000 && g_discovery.from_hint);

    /* The poll stays cheap: candidate checks only, never a scan slice. */
    CHECK(max_ms < 50.0);
    printf("scan thread: %d checks, %d failures, max %.3f ms/poll (observed)\n",
           checks, fails, max_ms);
    return fails ? 1 : 0;
}
