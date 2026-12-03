#include "ui/ui.h"
#include "player/player.h"
#include "playlist/playlist.h"
#include "decode/decode.h"
#include "daemon/daemon.h"
#include "mpris/mpris.h"
#include "library/library.h"
#include "config/config.h"
#include "common.h"
#include "platform/platform.h"
#include <stdio.h>
#ifndef _WIN32
#include <signal.h>
#include <sys/stat.h>   /* mkdir for the session files (win: platform.h) */
#include <sys/types.h>
#endif
#include "compat/win98_diag.h"

static int is_cli_cmd(const char *s) {
    static const char *CMDS[] = {"play","pause","resume","toggle","stop","next","prev",
                                 "seek","vol","volup","voldown","mute","pan","speed","status","pl","add","shuffle","repeat","eq"};
    for (size_t i = 0; i < sizeof CMDS / sizeof CMDS[0]; i++)
        if (!strcmp(s, CMDS[i])) return 1;
    return 0;
}

/* a bare help request as the first argument. Without this "help" falls
   through to the file/playlist handling and a GUI opens for a file that
   does not exist — the user sees a hung window, not usage. */
static int is_help(const char *s) {
    return !strcmp(s, "help") || !strcmp(s, "-h") || !strcmp(s, "--help");
}

static void print_usage(void) {
    printf("usage: levari [--nopl] [--eq] [--vis] [--save out.m3u] [--selftest N] [files...]\n"
           "   or: levari help\n"
           "   or: levari library <subcommand> ...\n"
           "   or: levari <command> [arg]  -- control a running instance:\n"
           "         play pause resume toggle stop next prev seek vol volup voldown\n"
           "         mute pan speed status pl add shuffle repeat eq\n");
}

static int probe(const char *path) {
    DecOpts dopts = { .allow_large = cfg.allow_large,
                      .mod_resample = cfg.mod_resample };
    Decoder *d = dec_open(path, &dopts);
    if (!d) { printf("%-24s FAIL open\n", path); return 1; }
    Tags t; tag_init(&t); tag_read(path, &t);
    int16_t buf[2048 * 2];
    int got = dec_read(d, buf, 2048);
    long long tot = dec_total_frames(d);
    int seekok = tot ? (dec_seek(d, tot / 2) == 0 && dec_read(d, buf, 2048) > 0) : 1;
    printf("%-24s %dHz %dch %lld frames  read=%d seek=%s  [%s / %s]\n",
           path, dec_rate(d), dec_channels(d), tot, got,
           seekok ? "ok" : "FAIL", t.artist, t.title);
    dec_close(d);
    return 0;
}

static Player player;
static Playlist playlist;

/* ---- session save/restore (player.persistent_state) ----
   The playlist rides the sanctioned m3u writer into <configdir>/
   session.m3u8; the current row, position and transport state ride one
   line in session.state: "<row> <frac> <state>" (row -1 = none, frac =
   position within the track span 0..1, state = ST_*). argv files always
   win over a restore. URL rows are never persisted (D3), so the saved
   row is re-indexed into the saved file's row space; a URL current row
   restores as no-selection/stopped. CUE virtual rows follow pl_save_m3u
   semantics (bounds are not an m3u concept — same limitation as --save). */
static void session_paths(char *m3u, size_t n3u, char *st, size_t nst) {
    char path[LV_MAX_PATH];
    cfg_path(path, sizeof path);
    char dir[LV_MAX_PATH];
    lv_strlcpy(dir, path, sizeof dir);
    if (lv_dirname(dir)) mkdir(dir, 0755); /* same single-level idiom as cfg_save */
    snprintf(m3u, n3u, "%s/session.m3u8", dir);
    snprintf(st, nst, "%s/session.state", dir);
}

/* read the live transport under atomics; call BEFORE pl_player_stop —
   the player thread's exit runs close_dec, which zeroes pos/total */
static void session_save(Player *p, Playlist *pl) {
    char m3u[LV_MAX_PATH], st[LV_MAX_PATH];
    session_paths(m3u, sizeof m3u, st, sizeof st);
    if (pl_save_m3u(pl, m3u) != 0) return;
    int row = p->cur, state = p->state;
    double frac = 0;
    if (state == ST_PLAY || state == ST_PAUSE) {
        long long base = p->track_start;
        long long endf = p->track_end > 0 ? p->track_end : p->total_frames;
        if (endf > base) {
            frac = (double)(p->pos_frames - base) / (double)(endf - base);
            if (frac < 0) frac = 0;
            if (frac > 1) frac = 1;
        }
    } else {
        state = ST_STOP;
    }
    if (row >= 0 && row < pl->count && lv_is_url(pl->items[row].path)) row = -1;
    if (row >= 0) { /* re-index past the URL rows pl_save_m3u skipped */
        int r = 0;
        for (int i = 0; i < row; i++)
            if (!lv_is_url(pl->items[i].path)) r++;
        row = r;
    } else {
        state = ST_STOP; /* no row to resume: nothing to seek back to */
        frac = 0;
    }
    FILE *f = fopen(st, "w");
    if (!f) return;
    fprintf(f, "%d %.6f %d\n", row, frac, state);
    fclose(f);
}

/* returns 1 = resume playback (fields seeded on p), 0 = restored stopped
   (row selected only), -1 = nothing restored */
static int session_restore(Player *p, Playlist *pl) {
    char m3u[LV_MAX_PATH], st[LV_MAX_PATH];
    session_paths(m3u, sizeof m3u, st, sizeof st);
    if (pl_load_m3u(pl, m3u) != 0 || pl->count == 0) return -1;
    int row = -1, state = ST_STOP;
    double frac = 0;
    FILE *f = fopen(st, "r");
    if (f) {
        if (fscanf(f, "%d %lf %d", &row, &frac, &state) != 3) row = -1;
        fclose(f);
    }
    if (row < 0 || row >= pl->count) { row = -1; state = ST_STOP; }
    if (state != ST_PLAY && state != ST_PAUSE) { state = ST_STOP; frac = 0; }
    if (frac < 0) frac = 0;
    if (frac > 1) frac = 1;
    if (row >= 0) p->cur = row;
    if (state == ST_STOP) return 0;
    p->resume_pending = 1;
    p->resume_frac = frac;
    p->resume_paused = state == ST_PAUSE;
    return 1;
}

int main(int argc, char **argv) {
    lv98_diag_init();
    lv98_tracef("main:enter argc=%d", argc);
#ifdef _WIN32
    /* GUI-subsystem exe (no console window on double-click): when invoked as
       a CLI verb, re-attach to the parent console so output is visible
       (platform/console.c) */
    if (argc > 1 && (is_cli_cmd(argv[1]) || !strcmp(argv[1], "library") || is_help(argv[1])))
        lv_console_reattach();
#else
    /* daemon/CLI sockets: a client dying mid-response must not kill us */
    signal(SIGPIPE, SIG_IGN);
#endif
    cfg_load();
    tag_set_legacy_default(cfg.tag_legacy_enc);
    if (argc > 1 && is_help(argv[1])) { print_usage(); return 0; }
    if (argc > 1 && !strcmp(argv[1], "library"))
        return lib_cmd(argc - 1, argv + 1);
    if (argc > 1 && is_cli_cmd(argv[1]))
        return cli_run(argc, argv);

    if (dec_ffmpeg_probe() == 2)
        fprintf(stderr, "levari: libav* shared libraries not found; aac/m4a/wma disabled\n");

    int show_pl = 1;
    if (cfg.ui_pl >= 0) show_pl = cfg.ui_pl;
    if (cfg.ui_eq >= 0) ui_show_eq = cfg.ui_eq;
    if (cfg.ui_vis >= 0) ui_show_vis = cfg.ui_vis;
    if (cfg.ui_search >= 0) ui_show_search = cfg.ui_search;
    const char *save_to = NULL;
    int selftest = 0;
    pl_init(&playlist);
    pl_player_init(&player, &playlist);
    /* layering wiring: the player banks working URLs only through this
       hook (library), and the UI reads the ffmpeg probe / MPRIS Raise
       only through these (decode, mpris) — see ui.h, player.h */
    pl_player_set_url_save(lib_url_index_save);
    ui_set_ffprobe(dec_ffmpeg_probe_info);
    ui_set_raise_hook(mpris_take_raise);
    if (cfg.shuffle_remember > 0 && cfg.shuffle > 0) player.shuffle = 1;
    player.fade_stop = cfg.fade_stop > 0;
    player.rg_mode = cfg.replaygain;   /* audio.replaygain: off/track/album */

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--nopl")) show_pl = 0;
        else if (!strcmp(argv[i], "--selftest") && i + 1 < argc) selftest = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--dump") && i + 1 < argc) ui_dump_path = argv[++i];
        else if (!strcmp(argv[i], "--eq")) ui_show_eq = 1;
        else if (!strcmp(argv[i], "--vis")) ui_show_vis = 1;
        else if (!strcmp(argv[i], "--probe")) {
            for (int j = i + 1; j < argc; j++) probe(argv[j]);
            return 0;
        }
        else if (!strcmp(argv[i], "--save") && i + 1 < argc) save_to = argv[++i];
        else if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            print_usage();
            return 0;
        }
        /* URLs bypass the extension classifiers: an argv URL ending in
           .m3u/.pls/.cue must not be fopen'd as a local playlist
           (remote playlist fetching is out of scope, D3) — it is a
           transient play row exactly like every other argv entry */
        else if (lv_is_url(argv[i])) pl_add(&playlist, argv[i]);
        else if (pl_ext_kind(argv[i]) == PL_M3U) pl_load_m3u(&playlist, argv[i]);
        else if (pl_ext_kind(argv[i]) == PL_PLS) pl_load_pls(&playlist, argv[i]);
        else if (pl_ext_kind(argv[i]) == PL_CUE) pl_load_cue(&playlist, argv[i]);
        else pl_add(&playlist, argv[i]);
    }

    /* session restore (player.persistent_state): only when argv gave no
       files — an explicit file list is always the user's intent */
    int sess = -1;
    if (cfg.persistent_state > 0 && playlist.count == 0)
        sess = session_restore(&player, &playlist);

    pl_player_start(&player);
    lv98_tracef("pl_player_start:done");
    srv_start(&player);
    lv98_tracef("srv_start:done");
    mpris_start(&player);
    lv98_tracef("mpris_start:done");
    /* a restored-stopped session selects its row but does not play */
    if (playlist.count > 0 && sess != 0)
        pl_post(&player, CMD_PLAY, player.cur >= 0 ? player.cur : 0);
    if (selftest > 0) ui_deadline_ms = (unsigned)(selftest * 1000);
    lv98_tracef("ui_run:enter");
    int ui_rc = ui_run(&player, show_pl);
    lv98_tracef("ui_run:rc=%d", ui_rc);
    /* session save BEFORE the join: the player thread's exit runs
       close_dec, which zeroes pos/total (the deadline exit of
       --selftest rides this same path — that is what makes the
       save/restore loop drivable headlessly) */
    if (cfg.persistent_state > 0)
        session_save(&player, &playlist);
    mpris_stop();
    srv_stop();
    /* the readout line is the selftest protocol's answer — every gate
       parses it from a --selftest N run; a normal GUI exit must not
       print it (stdout is a terminal there, and the "selftest:" label
       is a lie for a session the user closed by hand) */
    if (selftest > 0)
        printf("selftest: cur=%d state=%d pos=%lld/%lld rate=%d\n",
               player.cur, player.state, player.pos_frames, player.total_frames, player.rate);
    pl_player_stop(&player);
    /* batch 21: the whole "clean exit" proof so far stopped at
       ui_run:rc=0, which prints BEFORE the join in pl_player_stop —
       a wedged player thread would zombie-hang here with the window
       already gone. This line after the join is the first honest
       exit proof; its absence next round means the join hung */
    lv98_tracef("main:exit");
    if (save_to) pl_save_m3u(&playlist, save_to);
    pl_clear(&playlist);
    /* ui_run's -1 means video is dead (SDL_Init, window creation, or an
       unsupported depth/visual): the player ran but CANNOT display, so a
       zero exit would claim success (this exact swallow kept a dlopen-
       dead musl artifact green through every headless gate while it
       drew to a dummy-driver offscreen surface). Propagate; the
       selftest line above stays printed as the diagnostic. */
    return ui_rc < 0 ? 1 : 0;
}
