#ifndef LEVARI_CONFIG_H
#define LEVARI_CONFIG_H

#include <stddef.h>
#include "../common.h"

#define CFG_MAX_LIBDIRS 8

typedef struct {
    char lib_dirs[CFG_MAX_LIBDIRS][LV_MAX_PATH]; /* library.dir, repeatable */
    int  lib_dir_n;
    char lib_index[LV_MAX_PATH];   /* library.index; "" = XDG default */
    char libav_dir[LV_MAX_PATH];   /* libav.dir; "" = system search (Windows: OFF) */
    char opus_dir[LV_MAX_PATH];    /* opus.dir; preferred dir (Windows: the ONLY dir, "" = OFF) */
    char audio_backend[16];        /* audio.backend: "" auto | pulse | alsa | null */
    char audio_device[128];        /* audio.device; "" = default */
    char socket_path[LV_MAX_PATH]; /* daemon.socket; "" = XDG default */
    int  ui_pl, ui_eq, ui_vis, ui_search; /* ui.playlist/eq/vis/search: -1 unset, 0 off, 1 on */
    int  shuffle_remember; /* player.shuffle_remember: -1 unset, 0 off, 1 on */
    int  shuffle;          /* player.shuffle: remembered state, -1 unset */
    int  fade_stop;        /* player.fade_stop: 0 off, 1 on; default on */
    int  persistent_state; /* player.persistent_state: 0 off (default), 1 on =
                              save the playlist + current row + position +
                              transport state at exit (session.m3u8 +
                              session.state beside the config file) and
                              restore them at launch when no files were
                              given on the command line */
    int  allow_large;      /* decode.allow_large: 0 off (default), 1 on =
                              accept files over the 256 MB ingest cap */
    int  ui_aot;           /* ui.always_on_top: 0 off (default), 1 on =
                              the main window starts above other windows;
                              the AoT button overrides live, unpersisted */
    int  ui_mini;          /* ui.mini: 0 off (default), 1 on = the mini
                              layout (320x240-screen target: slim main bar,
                              playlist, 2-result search) */
    int  ui_always10;      /* ui.always_10fps: 0 off (default), 1 on = keep
                              repainting the main window at 10 fps whenever
                              a title is long enough to marquee, so it keeps
                              scrolling while paused/stopped/unfocused */
    int  vis_hz;           /* ui.vis_hz: visualizer band refresh — one of
                              10 (default) / 24 / 30 / 60; anything else in
                              the config file falls back to 10 */
    int  replaygain;       /* audio.replaygain: 0 off (default), 1 track,
                              2 album — playback gain from RG tags, read by
                              the player at each track load and stored live
                              by the options RG cycle button */
    int  mod_resample;     /* audio.mod_resample: module resampler cost
                              ladder — 1 linear, 2 spline (default), 3 fir;
                              anything else in the config file falls back
                              to spline. Lower = cheaper CPU on slow boards */
    int  tag_legacy_enc;   /* tag.legacy_encoding: LV_ENC_* from tag.h —
                              -1 auto (default, per-block evidence),
                              0 latin-1, 1 cp1251, 2 utf-8 */
} Config;

extern Config cfg;

/* path of the config file (does not create anything) */
void cfg_path(char *out, size_t n);
/* load $XDG_CONFIG_HOME/levari/config; missing file is not an error */
void cfg_load(void);
/* write the current cfg back to the config file; 0 = ok */
int  cfg_save(void);
/* serialize field mutation across threads: the UI thread holds these
   around its opt_save field writes, daemon-thread setters use them too,
   so a snapshot save never captures a half-updated struct */
void cfg_lock(void);
void cfg_unlock(void);
/* set player.shuffle and save in one critical section (daemon thread) */
void cfg_set_shuffle(int on);

#endif
