# Usage

## Starting the player

    levari [flags] [files...]

Files may be audio (`.mp3 .ogg .oga .opus .flac .wav .mod .s3m .xm .it
.spc`, plus `.aac .m4a .wma` when built with the optional libav*
backend),
`.m3u`/`.m3u8`/`.pls` playlists (loaded into the playlist — relative
entries resolve against the list's own folder; `.pls` is the Winamp INI
format, `FileN`/`TitleN`/`LengthN` read case-insensitively), or `.cue`
sheets (virtual tracks with INDEX offsets). The first file starts playing
automatically. An `http://`/`https://`/`icecast://` URL is accepted too
and plays as a network stream — see [Streaming](#streaming).

Flags:

    --nopl             start with the playlist window hidden
    --eq               start with the equalizer window visible
    --vis              start with the spectrum visualization on
    --save out.m3u     save the playlist on exit
    --probe files...   print decoder info and exit (no UI)
    --selftest <sec>   run the UI for <sec> seconds, then exit and print
                       player state (used for automated checks)
    --dump <prefix>    save window screenshots <prefix>-main.bmp etc. on exit
    -h, --help         short usage line
    help               same as -h (bare word: without it "help" would be
                       treated as a file to open and the GUI would start)

## Daemon + remote control

The player listens on `$XDG_RUNTIME_DIR/levari-<uid>.sock`. Without
`XDG_RUNTIME_DIR` the fallback is `/tmp/levari-<uid>-<random>.sock`: the
name is unpredictable (another user cannot pre-bind it on world-writable
/tmp) and the daemon publishes it in `<config>/levari/socket`, which only
the owner can write; the CLI reads that pointer file to find the socket.
A second `levari <command>` talks to the running instance instead of
starting a new one:

    play [files...]        with files: replace the playlist and play
                           (splits on spaces). Alone: resume, or play
                           the current track
    pause / resume / toggle
    stop / next / prev
    seek <sec> | seek +N   absolute or relative seek
    vol <0-128>
    volup / voldown        step volume by 8
    mute                   volume 0; run again to restore the previous volume
    pan <-32..32>          left/right balance
    speed <0.5-2.0>        WSOLA pitch-preserving tempo
    shuffle on|off
    repeat on|off|one
    eq on|off
    status                 current track, state, position
    pl                     print the playlist
    add <file>             append one path without playing (spaces kept);
                           a URL is refused — URLs are never playlist rows,
                           use `play <url>` (transient, see Streaming)

## MPRIS (Linux)

Built automatically when `dbus-devel` (pkg-config `dbus-1`) is present;
without it the player runs exactly as before, just invisible to the
desktop. The running instance owns `org.mpris.MediaPlayer2.levari` on
the session bus, so GNOME/KDE media keys, shell player widgets and
tools like `playerctl` see and control it:

    playerctl -p levari status | next | prev | play-pause | stop

Playback controls map to the same commands as the hotkeys and the
daemon; `OpenUri` accepts `file://` URIs (adds and plays the track),
`Raise` surfaces the window set, `Quit` exits. Metadata (title, artist,
album, length, position) is published and pushed on change. A second
instance keeps its hands off the bus name. DEs that grab media keys
route them to the *active* MPRIS player; if another player hogs them,
bind the keys to `levari next` etc. instead (see Daemon above).

## Config file

`$XDG_CONFIG_HOME/levari/config` (default `~/.config/levari/config`),
plain `key = value` lines, `#` comments. Edit by hand or through the UI
(right-click the main window's title bar → `OPTIONS...`).

    library.dir = ~/Music         repeatable; default ~/Music; used by `library scan`
    library.index =               index path override (default ~/.levari/index)
    libav.dir =                   dir to load libav*.so from (ffmpeg), searched first
    opus.dir =                    dir to load libopus from, searched first (Windows: required; win/mac ship it built in)
    audio.backend =               "" auto | pulse | alsa | sdl | null
    audio.device =                ALSA device name (default "default")
    daemon.socket =               socket path override (default XDG)
    ui.playlist = on              startup window state (flags override)
    ui.eq = off
    ui.vis = off
    ui.search = off
    player.shuffle_remember = on  keep the shuffle toggle across sessions
    player.shuffle = on           remembered state (kept updated while
                                  shuffle_remember is on)
    player.fade_stop = on         0.5 s volume fade-out when stop is pressed
                                  (options window `FADE` toggle; on by default)
    player.persistent_state = off save the playlist + current row + position +
                                  transport state at exit and restore them at
                                  launch when no files were given (files on
                                  the command line always win). Session files
                                  `session.m3u8` + `session.state` sit beside
                                  the config; CUE virtual rows restore as
                                  plain rows (same limitation as `--save`).
                                  (options window BASIC `PERSIST` toggle)
    decode.allow_large = off      accept files over 256 MB; off = the decoder
                                  refuses them (options window ADV page,
                                  `LARGE` toggle)
    ui.mini = off                 start in the mini layout: a 320x56 main
                                  bar (name, title scroller — double-click
                                  switches it to the spectrum — time
                                  readout, STOP/BACK/PLAY/NEXT), the
                                  playlist, and a 2-result search window,
                                  all sized for a 320x240 screen. Live
                                  toggle: right-click menu `MINI MODE` /
                                  `EXIT MINI`, or the options BASIC `MINI`
                                  checkbox (options `SAVE` persists)
    ui.always_on_top = off        the main window starts above other
                                  windows; the main-window `AoT` button
                                  overrides live without saving (options
                                  BASIC `AOT` checkbox; `SAVE` persists)
    ui.always_10fps = off         keep repainting the main window at 10 fps
                                  whenever a title is long enough to marquee,
                                  so it scrolls while paused/stopped/unfocused
                                  (options window ADV page, `10FPS` toggle)
    ui.vis_hz = 10                visualizer band refresh rate: 10 | 24 | 30
                                  | 60; anything else falls back to 10.
                                  Higher is smoother, costs proportionally
                                  more CPU (options window ADV page, `VIZ`
                                  cycle button, cyan label when non-default)
    audio.replaygain = off        loudness normalization from ReplayGain
                                  tags: off | track | album. `track` uses
                                  the per-file gain, `album` the per-album
                                  gain (falling back to track when a file
                                  has none). Read at each track start from
                                  Vorbis comments (FLAC/Ogg), ID3v2 TXXX,
                                  ID3v2.4 RVA2 and APEv2 items; files
                                  without tags play untouched. Applied
                                  gain is clamped
                                  to [-20, +12] dB (options window ADV
                                  page, `RG` cycle button, cyan label when
                                  non-default)
    audio.mod_resample = spline   module (MOD/S3M/XM/IT) resampler cost
                                  ladder: linear | spline | fir. Lower is
                                  cheaper CPU — `linear` suits Pi Zero-class
                                  boards; `fir` is the highest quality.
                                  Anything else falls back to spline.
                                  Takes effect from the next module start
    tag.legacy_encoding = auto    codepage for tag fields with no declared
                                  encoding: auto | latin1 | cp1251 | utf8 |
                                  shiftjis.
                                  auto decides per tag block from byte
                                  evidence; the forced values override that
                                  per field. Changing it re-decodes nothing
                                  already indexed: CLEAR + SCAN to re-read
                                  (options window ADV page, `LEGACY` button)

A leading `~` in any path value expands to the home directory. In the
options window the library dirs field takes several directories as one
`;`-separated line (so paths containing `:` — GVFS mounts, Windows
drive letters — survive intact); each dir is scanned recursively.

`libav.dir` points at the libav* **shared libraries** (libavformat/
libavcodec/libavutil .so files), not the ffmpeg binary; they are searched
in that directory before the system paths (on Windows the directory is
required — no system search at all, the 2026-11-27 Defender truce; the
Windows build compiles the ffmpeg backend out regardless). Takes effect
on restart, as does `daemon.socket`. The options ADVANCED page shows the
detected ffmpeg **version** on its status line (the release of the
library actually loaded — a bare-soname hit can be a newer major than
the versioned candidates), and when the libraries resolve but
`libav.dir` is empty, the field is prefilled with the directory they
were found in (the field is shown only — saving keeps it; your own value
is never overwritten). The status line also carries the ABI story: the
binary reads libav struct fields directly, so it ships ready for the
ffmpeg majors listed in its release notes (the current builds carry 6, 7
and 9) — install any of those and streaming works out of the box. A
runtime library from a major outside that set is refused rather than
half-loaded: the line goes red with `ffmpeg: found <version> -
incompatible build` and ffmpeg formats stay off. On such a machine
install a supported major, or build levari there (a build compiled on
the machine always matches its own ffmpeg). The version readout and the
`libav.dir` prefill say exactly what was found and where, whichever way
the check lands.

`opus.dir` is the preferred directory for the **libopus** shared library
(the Ogg/Opus decoder core): when set it is tried first, then the system
search. On Windows it is the ONLY search root — empty means opus files
are refused with a one-line stderr notice (the Defender truce; the
Windows and macOS flagship builds ship the decoder core built in and
need no setting either way).

## Media library

    levari library scan [dir]      index audio files recursively (tags +
                                   duration); no dir = every configured
                                   library.dir
    levari library list [filter]   list entries, optional substring filter
    levari library play [query]    send matching entries to the player

The index is a flat tab-separated file at `~/.levari/index`
(overridable via `library.index`).
It is also the data source for the UI search window's `LIB` scope.

Scanning reads each new file once (one open, one head read): tags plus an
MP3 duration from its XING/VBRI header or a CBR size/bitrate estimate, and
a FLAC duration from its STREAMINFO block or an SPC duration from its
ID666 tag; other formats get their
duration from the decoder header. When a playlist
is loaded (`library play`, the daemon `play`/`add`, the file browser),
items found in the index take their tags and duration from it instead of
re-reading the files — a real saving on network shares. Items not in the
index fall back to reading the file (Ctrl+L in the playlist window
triggers that fallback scan).

Files a tag-scan probed and found no tags in get a sparse 7th index
column (`\t1`); those files are never re-probed on later playlist loads.
Untagged tracks render their filename with underscores as spaces
(`artist_-_song_name.mp3` displays as `artist - song name.mp3`) in the
playlist, title bar, and the daemon `pl`/`status` output. Real tags
always win. `CLEAR` (or deleting the index) re-probes everything, so
files tagged after a scan pick their tags up on the next scan; the
playlist `SCAN` button refreshes the selected track(s) (multi-selection by
ctrl/shift-click) the same way without clearing the index (updates or adds
their rows, certifies or clears the untagged marker, and the fresh values
show on the playlist rows at once).

Multi-megabyte `.m3u` loads are cheap: entries are appended without a
per-path stat (the desktop's "program is not responding" popup on slow
network shares came from those round-trips plus the load holding the
playlist lock; the daemon now builds the new list off-lock and swaps it
in, and a 100k-entry playlist parses in ~0.25s).

The options window has a `SCAN` button (beside the library dirs field) that
runs an incremental scan in a background thread: it appends only files not
already in the index, using the dirs typed in the field without saving them.
A `TAGS` checkbox next to it toggles whether the scan also reads tags +
duration (on) or indexes filenames only (off, faster). A `CLEAR` button
deletes the index so the next scan rebuilds it. The CLI `library scan`
also skips files already in the index, and always reads tags.

## Streaming

`http://`, `https://` and `icecast://` URLs play through the optional
libav* backend (the same one that brings aac/m4a/wma): the decoder
needs it at runtime — a machine without libav* refuses URLs cleanly
(`URL playback needs the ffmpeg backend`). A build configured
`-DLV_STREAMING=OFF` compiles URL support out entirely (the `URL`
window and button are absent, URLs fail as nonexistent files; see
[build.md](build.md)); release builds always ship the default, on.

Those three schemes are the whole allowlist, enforced at one boundary
for every entry point (argv, the URL window, the daemon, pasted text):
`file://`, `pipe://` and every other scheme are rejected before any
decoder opens, and a CR, LF, space or DEL byte anywhere in the argument
makes it a malformed plain filename (a clean reject — request-line
injection dies by shape, not by escaping).

Live streams have no known length: the seek slider and seek keys go
inert, and the daemon `seek` verb answers
`ERR live or unknown length: seek not available`. ICY `StreamTitle`
updates ride onto the scrolling title, the daemon `status` and MPRIS as
they arrive.

URL rows are transient by design and never persist. The `--save` flag,
the playlist `SAVE AS`, `.m3u`/`.pls` loading and the daemon
`add <url>` all skip or refuse them (each says so on stdout; `add`
names `play <url>` as the door). Playing a URL — from the URL window,
argv, or a URL typed into the file browser's path field — replaces the
playlist with that single row, the same off-lock swap the daemon's
`play` uses. The playlist's `SCAN` button skips URL rows (nothing to
re-probe on disk).

The URL window (the `URL` button) opens with the last **working** URL
prefilled: one inert row at `~/.levari/urlIndex`, kept beside the
library index (its override moves it along). It is banked only once
playback has demonstrably started (open ok + first decoded chunk), so
a failed stream never overwrites it. The file is never acted upon —
Enter re-validates the field (typed, pasted or prefilled) against the
same allowlist; a rejected row shows `url not allowed` in red for about
a second with the text kept for correction. If the ffmpeg backend is
unavailable — libav* not loadable (install ffmpeg, or point `libav.dir`
at its shared libraries and restart), found but a major this build
carries no variant for (the options line says so), or a build without
the backend — the window grows one line and says so in red under the
field
(`ffmpeg not found - install it or set libav.dir`, or `ffmpeg found but
incompatible - see options` for the version mismatch), and `Enter` stays
inert: streaming cannot work, and a doomed playlist row would only
confuse. The backend is re-checked on every window open. The field
swallows all
keys while open (no global hotkeys mid-typing), Ctrl+V sanitizes the
clipboard (CR/LF/control bytes stripped, one quote pair peeled),
`Esc` or `X` closes, and the title strip drags. Every open docks the
window flush ABOVE the main window, and the edge above main is a stack:
the EQ docks above the URL window (opening either while the other holds
the edge pushes/pulls it into place), and closing the URL window merges
a stacked EQ back down flush onto main. Dragging the URL window snaps
it beside main like the other windows; its own snap pulls it free at
normal speeds.

## MCP server (optional build)

Build with `cmake -B build -DENABLE_MCP=ON` to get a second binary,
`levari-mcp`: a stdio MCP (Model Context Protocol) server that controls
the running player over the same daemon socket. The release build does
not include it.

Register it in any MCP client, e.g.:

    { "mcpServers": { "levari": { "command": "levari-mcp" } } }

Tools: `status`, `play`, `toggle`, `stop`, `next`, `prev`, `seek`,
`set_volume`, `volume_up`, `volume_down`, `mute`, `set_pan`, `set_speed`, `set_shuffle`, `set_repeat`,
`set_eq`, `playlist`, `add`, `library_scan`, `library_list`,
`library_play`. The player must already be running. `play` splits on
whitespace, so those paths must not contain spaces. CLI `add` keeps
spaces; the MCP `add` tool still rejects them.
