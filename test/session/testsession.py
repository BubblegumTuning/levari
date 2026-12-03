#!/usr/bin/env python3
"""session gate (player.persistent_state): a clean exit saves the playlist +
current row + position + transport state (<configdir>/session.m3u8 +
session.state); a launch with NO files restores them and resumes from the
saved position; files on the command line always win; off = nothing saved,
nothing restored. The --selftest deadline exit rides the same save path,
which is what makes the loop drivable headlessly (null backend, dummy video).
Run against a build dir: python3 testsession.py [build-dir]"""
import os, subprocess, sys, tempfile, shutil, wave, struct, math, re

repo = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BUILD = sys.argv[1] if len(sys.argv) > 1 else "build"
binp = os.path.join(repo, BUILD, "levari")
assert os.path.exists(binp), binp

def wav(path, secs):
    with wave.open(path, "w") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(8000)
        w.writeframes(b"".join(struct.pack("<h", int(4000*math.sin(i/8)))
                               for i in range(8000*secs)))

fails = 0
def chk(what, ok):
    global fails
    print(("PASS " if ok else "FAIL ") + what)
    if not ok: fails += 1

def scratch(persist):
    S = tempfile.mkdtemp(prefix="session-", dir=os.path.expanduser("~/.hermes/cache/scratch"))
    cfgd = os.path.join(S, ".config", "levari"); os.makedirs(cfgd)
    open(os.path.join(cfgd, "config"), "w").write(
        "audio.backend = null\ndaemon.socket = %s/lv.sock\n"
        "player.persistent_state = %s\n" % (S, persist))
    env = dict(os.environ, HOME=S, XDG_CONFIG_HOME=os.path.join(S, ".config"),
               XDG_RUNTIME_DIR=S, SDL_VIDEODRIVER="dummy")
    return S, env

def selftest(env, args):
    p = subprocess.run([binp, "--selftest"] + args, env=env, timeout=90,
                       capture_output=True, text=True)
    m = re.search(r"selftest: cur=(-?\d+) state=(\d+) pos=(\d+)/(\d+) rate=(\d+)", p.stdout)
    if not m:
        print("FAIL selftest line missing: rc=%d out=%r err=%r" % (p.returncode, p.stdout, p.stderr))
        return None
    return dict(cur=int(m.group(1)), state=int(m.group(2)),
                pos=int(m.group(3)), total=int(m.group(4)), rate=int(m.group(5)))

def read_state(S):
    with open(os.path.join(S, ".config", "levari", "session.state")) as f:
        row, frac, state = f.read().split()
    return int(row), float(frac), int(state)

S, env = scratch("on")
a4 = os.path.join(S, "a4.wav"); b3 = os.path.join(S, "b3.wav"); a1 = os.path.join(S, "a1.wav")
wav(a4, 4); wav(b3, 3); wav(a1, 1)
m3u = os.path.join(S, ".config", "levari", "session.m3u8")

# case A: exit mid-track saves row+frac+state; a file-less launch resumes
# PAST the saved position (a restart from zero would land short of it)
r1 = selftest(env, ["2", a4, b3])
chk("A run1 playing", r1 and r1["state"] == 1 and 0 < r1["pos"] < r1["total"])
if r1:
    txt = open(m3u).read()
    chk("A session m3u holds both rows", txt.startswith("#EXTM3U") and a4 in txt and b3 in txt)
    row, frac, state = read_state(S)
    # the session save and the selftest line are two reads of a transport
    # still advancing while mpris/srv threads wind down — measured skew is
    # up to ~2 chunks (4096 frames), so the pin is a span sanity check at
    # 0.2; the exact resume is pinned behaviorally by run2 below
    chk("A state row=0 frac~pos/total state=play",
        row == 0 and abs(frac - r1["pos"] / r1["total"]) < 0.2 and state == 1)
    r2 = selftest(env, ["1"])
    chk("A run2 resumed the saved row past the saved position",
        r2 and r2["cur"] == 0 and r2["state"] == 1
        and r2["pos"] > r1["pos"] + r1["rate"] // 3 and r2["pos"] < r1["total"])

# case B: the track ends before the deadline -> the save carries the ADVANCED
# row; the restore lands on it (row index, not just "play something")
r3 = selftest(env, ["2", a1, b3])
chk("B run3 advanced to row 1", r3 and r3["cur"] == 1 and r3["state"] == 1)
if r3:
    row, frac, state = read_state(S)
    chk("B state row=1 frac~pos/total",
        row == 1 and abs(frac - r3["pos"] / r3["total"]) < 0.2 and state == 1)
    r4 = selftest(env, ["1"])
    chk("B run4 restored row 1 and plays",
        r4 and r4["cur"] == 1 and r4["state"] == 1 and r4["pos"] > 0)

# case C: argv files win over a restore (the session is not even consulted)
r5 = selftest(env, ["1", a4])
chk("C argv file wins (row 0 of the argv list, fresh start)",
    r5 and r5["cur"] == 0 and r5["state"] == 1 and r5["pos"] < r5["rate"] * 2)

# case D: off = the exit writes nothing and a file-less launch stays empty
S2, env2 = scratch("off")
a2 = os.path.join(S2, "a.wav"); wav(a2, 3)
r6 = selftest(env2, ["1", a2])
chk("D run plays with the feature off", r6 and r6["state"] == 1)
chk("D off saved nothing",
    not os.path.exists(os.path.join(S2, ".config", "levari", "session.m3u8"))
    and not os.path.exists(os.path.join(S2, ".config", "levari", "session.state")))
r7 = selftest(env2, ["1"])
chk("D off restored nothing (empty playlist stops)",
    r7 and r7["state"] == 0 and r7["pos"] == 0 and r7["total"] == 0)

shutil.rmtree(S, ignore_errors=True)
shutil.rmtree(S2, ignore_errors=True)
sys.exit(1 if fails else 0)
