/* unit test: intern pool + 64 B Track (playlist row width redesign,
   internal_docs/playlist-row-width-plan.md). Pins:
   - the row width ceiling (the whole point of the refactor),
   - interning: dedup by content (equal string => equal pointer), the
     shared "" slot, pl_intern_cap byte-truncation semantics,
   - MAX-WIDTH VALUES (project policy): every tag field filled to
     the ceiling the implementation allows (255 bytes = Tags char[256]
     minus NUL) and a 4095-byte path (LV_MAX_PATH-1) survive intern,
     GC and m3u save byte-exact — nothing truncates, splits or
     shortens a maximum-width value,
   - GC: garbage past the high-water is reclaimed, live rows stay valid
     and canonical, a second call right after is a no-op (anti-thrash),
   - the clipboard rides its own pool: a playlist clear cannot dangle
     copied rows, paste re-interns into the target,
   - 30k-row scale: array + pool stay in single-digit MiB.
   build via CMake: cmake --build build && ctest --test-dir build -R
   '^testpoolmem$' — compiles playlist.c + tag.c from source DIRECTLY
   (testplaylistedit shape), so a stale tree can never masquerade. */
#include "playlist/playlist.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
static void chk(const char *what, long got, long want) {
    if (got != want) { fails++; printf("FAIL %s: got %ld want %ld\n", what, got, want); }
    else printf("PASS %s\n", what);
}
static void chks(const char *what, const char *got, const char *want) {
    if (strcmp(got, want)) { fails++; printf("FAIL %s: got '%s' want '%s'\n", what, got, want); }
    else printf("PASS %s\n", what);
}

/* deterministic max-width filler: printable, no spaces (m3u-safe),
   unique per (field, seed) so dedup cannot mask a copy bug */
static void fill_max(char *dst, size_t n, char seed) {
    for (size_t i = 0; i + 1 < n; i++) dst[i] = (char)('!' + (seed + i * 7 + i / 10) % 90);
    dst[n - 1] = 0;
}

int main(void) {
    /* ---- row width ceiling ---- */
    chk("sizeof(Track) <= 64", (long)sizeof(Track), 64);

    /* ---- interning basics ---- */
    Playlist pl;
    pl_init(&pl);
    pl_add_file(&pl, "/lib/a/one.mp3");
    pl_add_file(&pl, "/lib/a/one.mp3");
    chk("dedup: same path twice -> same pointer",
        pl.items[0].path == pl.items[1].path, 1);
    chk("empty tags share the static slot",
        pl.items[0].tags.title == pl.items[1].tags.title &&
        pl.items[0].tags.title[0] == 0, 1);
    const char *e1 = pl_intern(&pl.pool, "");
    const char *e2 = pl_intern(&pl.pool, "");
    chk("\"\" interns to one slot", e1 == e2 && e1[0] == 0, 1);
    const char *cap = pl_intern_cap(&pl.pool, "abcdefghij", 3);
    chks("intern_cap truncates to cap bytes", cap, "abc");

    /* ---- MAX-WIDTH tags: 255 bytes per field (Tags char[256] - NUL) ---- */
    char t255[256], a255[256], b255[256];
    fill_max(t255, sizeof t255, 'T');
    fill_max(a255, sizeof a255, 'A');
    fill_max(b255, sizeof b255, 'B');
    pl_add_file(&pl, "/lib/max.mp3");
    Track *mx = &pl.items[pl.count - 1];
    mx->tags.title = pl_intern(&pl.pool, t255);
    mx->tags.artist = pl_intern(&pl.pool, a255);
    mx->tags.album = pl_intern(&pl.pool, b255);
    mx->duration = 61;
    chk("max tag: title length 255", (long)strlen(mx->tags.title), 255);
    chks("max tag: title byte-exact", mx->tags.title, t255);
    chks("max tag: artist byte-exact", mx->tags.artist, a255);
    chks("max tag: album byte-exact", mx->tags.album, b255);

    /* ---- MAX-WIDTH path: 4095 bytes (LV_MAX_PATH - 1) ---- */
    char pmax[LV_MAX_PATH];
    fill_max(pmax, sizeof pmax, 'P');
    pmax[0] = '/';   /* absolute: pl_add_file stores it verbatim, no cwd join */
    pl_add_file(&pl, pmax);
    Track *pr = &pl.items[pl.count - 1];
    chk("max path: length 4095", (long)strlen(pr->path), LV_MAX_PATH - 1);
    chks("max path: byte-exact", pr->path, pmax);

    /* ---- m3u save carries the full 255-byte fields ---- */
    chk("m3u save ok", pl_save_m3u(&pl, "poolmem.m3u"), 0);
    {
        FILE *f = fopen("poolmem.m3u", "rb");
        chk("m3u reopens", f != NULL, 1);
        if (f) {
            char *buf = malloc(65536);
            size_t got = fread(buf, 1, 65535, f);
            buf[got] = 0;
            fclose(f);
            char want[1024];
            snprintf(want, sizeof want, "#EXTINF:61,%s - %s", a255, t255);
            chk("m3u EXTINF carries full 255-byte artist - title",
                strstr(buf, want) != NULL, 1);
            chk("m3u carries the full 4095-byte path",
                strstr(buf, pmax) != NULL, 1);
            free(buf);
        }
    }

    /* ---- GC: garbage past the high-water is reclaimed, live intact ---- */
    char junk[512];
    for (unsigned long k = 0; pl_pool_bytes(&pl) < (17u << 20); k++) {
        fill_max(junk, sizeof junk, (char)k);
        char s[544];
        snprintf(s, sizeof s, "%s/%lu", junk, k);
        if (!pl_intern(&pl.pool, s)) break;
    }
    chk("pool grew past high-water", pl_pool_bytes(&pl) >= (16u << 20), 1);
    pl_pool_maybe_gc(&pl);
    chk("GC reclaimed the garbage", pl_pool_bytes(&pl) < (1u << 20), 1);
    chks("GC: max title still byte-exact", mx->tags.title, t255);
    chks("GC: max path still byte-exact", pr->path, pmax);
    chk("GC: dedup canonical after rebuild",
        pl_intern(&pl.pool, t255) == mx->tags.title, 1);
    size_t after = pl_pool_bytes(&pl);
    pl_pool_maybe_gc(&pl);   /* anti-thrash: nothing to do, nothing done */
    chk("GC anti-thrash second call is a no-op", pl_pool_bytes(&pl) == after, 1);

    /* ---- clipboard rides its own pool: clear cannot dangle it ---- */
    int sel[2] = { 2, 3 };   /* /lib/max.mp3 + the 4095-byte path row */
    const char *old_title = mx->tags.title;   /* pointer VALUE: mx dies with the clear */
    chk("clip copy ok", pl_clip_copy(&pl, sel, 2), 0);
    pl_clear(&pl);
    chk("cleared pool is empty", pl_pool_bytes(&pl), 0);
    pl_clip_paste(&pl, 0, NULL);
    chk("paste restored both rows", pl.count, 2);
    chks("paste: max title intact", pl.items[0].tags.title, t255);
    chks("paste: max path intact", pl.items[1].path, pmax);
    chk("paste re-interned into the target pool",
        pl.items[0].tags.title != old_title, 1);

    /* ---- 30k scale: array + pool in single-digit MiB ---- */
    pl_clear(&pl);
    for (int i = 0; i < 30000; i++) {
        char path[128];
        snprintf(path, sizeof path, "/lib/artist%03d/album%04d/track%05d.mp3",
                 i / 1000, i / 50, i);
        if (pl_add_file(&pl, path) != 0) { chk("30k add", 0, 1); break; }
    }
    chk("30k rows added", pl.count, 30000);
    chk("30k pool < 16 MiB", (long)(pl_pool_bytes(&pl) < (16u << 20)), 1);
    chk("30k array+pool < 8 MiB",
        (long)(pl_pool_bytes(&pl) + (size_t)pl.count * sizeof(Track) < (8u << 20)), 1);
    pl_clear(&pl);

    printf(fails ? "TESTPOOLMEM: %d FAIL\n" : "TESTPOOLMEM: all pass\n", fails);
    return fails ? 1 : 0;
}
