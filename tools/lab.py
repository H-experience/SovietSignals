#!/usr/bin/env python3
"""Runs the game invisibly to test the mod: private Xvfb display, no sound, own Proton prefix, and the
real game folder mounted read-only under an overlay, so no test can touch the user's game or saves.

  start --aslr: the game at another address, as on Windows   start --tesmio: started by TesmioLoader (SS_TESMIO=its folder),
  the mod only in a Workshop folder
  lab.py start [--no-mod] [--with-mp]   lab.py shot NAME | key KEYSYM.. | click X Y | move X Y | log | stop
"""
import os, shlex, shutil, signal, subprocess, sys, time
from pathlib import Path
from box import box, steam_port
ROOT = Path(__file__).resolve().parent.parent
STEAM = Path.home() / ".steam/debian-installation"
GAME = STEAM / "steamapps/common/SovietRepublic"
LAB = Path(os.environ.get("SS_LAB_DIR", "/mnt/games/soviet-signals-lab"))
TOOLS = Path.home() / ".cache/sa-overhaul/debug-tools/root"
PROTON = STEAM / "steamapps/common/Proton - Experimental/proton"
DISP = os.environ.get("SS_DISPLAY", ":98")
UP, RUN = LAB / "upper", LAB / "run"

def env():
    e = {k: v for k, v in os.environ.items() if k not in ("XAUTHORITY", "WAYLAND_DISPLAY", "SESSION_MANAGER")}
    e.update(DISPLAY=DISP, LD_LIBRARY_PATH=str(TOOLS / "usr/lib/x86_64-linux-gnu"))
    return e
def xdo(*a): return subprocess.run([TOOLS / "usr/bin/xdotool", *map(str, a)], env=env(), capture_output=True, text=True).stdout
def pids():
    out = []
    for p in Path("/proc").iterdir():
        if p.name.isdigit():
            try:
                if str(LAB).encode() in (p / "environ").read_bytes(): out.append(int(p.name))
            except OSError: pass
    return [p for p in out if p != os.getpid()]
def stop():
    for sig in (signal.SIGTERM, signal.SIGKILL):
        for p in pids():
            try: os.kill(p, sig)
            except OSError: pass
        time.sleep(1.5)
def start(mod=True, mp=False):
    stop()
    for d in ("upper", "work", "game", "run", "prefix"): (LAB / d).mkdir(parents=True, exist_ok=True)
    for f in RUN.glob("*.jpg"): f.unlink()
    for d in (LAB / "saves").glob("autosave*"): shutil.rmtree(d)  # the lab's own; may be cut off by stop()
    shutil.copy(ROOT / "build/lab/SovietSignals.dll", UP / "SovietSignals.dll")
    for f in ("oneway", "path", "double"):
        (UP / "media_soviet/editor").mkdir(parents=True, exist_ok=True); shutil.copy(ROOT / f"assets/{f}.png", UP / f"media_soviet/editor/soviet_signals_{f}.png")
    (UP / "mods.txt").write_text(("RepublicMP.dll\n" if mp else "") + ("SovietSignals.dll\n" if mod else "") + "\n")
    if "--own-loader" in sys.argv: shutil.copy(ROOT / "build/xinput9_1_0.dll", UP / "xinput9_1_0.dll")
    else: (UP / "xinput9_1_0.dll").unlink(missing_ok=True)
    if "--release" in sys.argv:  # the exact files players get
        d = sorted((ROOT / "release").glob("SovietSignals-*/"))[-1]
        for f in ("SovietSignals.dll", "loader/xinput9_1_0.dll", "loader/mods.txt"): shutil.copy(d / f, UP / Path(f).name)
        shutil.copytree(d / "media_soviet", UP / "media_soviet", dirs_exist_ok=True)
    (UP / "SOVIET64.exe").unlink(missing_ok=True); run = "SOVIET64.exe"
    if "--aslr" in sys.argv: subprocess.run([sys.executable, ROOT / "tools/rebase.py", GAME / "SOVIET64.exe", UP / "SOVIET64.exe"], check=True)
    item = LAB / "workshop/3864811066"; shutil.rmtree(item, ignore_errors=True)
    if "--tesmio" in sys.argv:
        for f in ("mods.txt", "SovietSignals.dll", "xinput9_1_0.dll"): (UP / f).unlink(missing_ok=True)
        (UP / "mods.txt").write_text("\n"); (UP / "SovietSignals.dll").write_text("")  # the real game folder has both, hide them
        shutil.rmtree(UP / "media_soviet/editor", ignore_errors=True)
        shutil.copytree(sorted((ROOT / "release").glob("SovietSignals-*/"))[-1], item)
        if "--release" not in sys.argv: shutil.copy(ROOT / "build/lab/SovietSignals.dll", item)
        if "--both" in sys.argv:  # and installed by hand as well: must start only once
            for f in ("SovietSignals.dll", "loader/xinput9_1_0.dll", "loader/mods.txt"): shutil.copy(item / f, UP / Path(f).name)
        src = Path(next(a for a in sys.argv if a.startswith("SS_TESMIO=")).split("=", 1)[1])
        for f in ("tesmiolauncher.exe", "tesmioloader.dll"): shutil.copy(src / f, UP / f)
        (UP / "tesmioloader.ini").write_text(f"[tesmioloader]\r\nversion = 0.4.6\r\nversion_check = 1\r\nnon_steam = 1\r\nplugins = 1\r\nvfs = 0\r\nworkshop_path = Z:{str(LAB / 'workshop').replace('/', chr(92))}\r\n")
        run = "tesmiolauncher.exe"
    (UP / "SovietSignals.log").unlink(missing_ok=True)
    e = env(); e["SS_MARK"] = str(LAB)
    subprocess.Popen([TOOLS / "usr/bin/Xvfb", DISP, "-screen", "0", "1920x1080x24", "-nolisten", "tcp"], env=e, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
    time.sleep(1)
    e.pop("LD_LIBRARY_PATH")
    e.update(PULSE_SERVER="/nonexistent", STEAM_COMPAT_DATA_PATH=str(LAB / "prefix"), STEAM_COMPAT_CLIENT_INSTALL_PATH=str(STEAM), SteamAppId="784150", SteamGameId="784150",
             WINEDLLOVERRIDES="xinput9_1_0=n,b;winemenubuilder.exe=d", DXVK_LOG_PATH=str(RUN))
    for k, v in (a.split("=", 1) for a in sys.argv if a.startswith("SS_")): e[k] = v
    cmd = f'mount -t overlay overlay -o "lowerdir={GAME},upperdir={UP},workdir={LAB}/work" "{LAB}/game" && mount --bind "{LAB}/saves" "{LAB}/game/media_soviet/save" && exec nice -n 10 {box(LAB, STEAM, DISP, LAB / "saves", e)} --chdir "{LAB}/game" sh -c {shlex.quote(steam_port(LAB, e))} sh "{PROTON}" run "{LAB}/game/{run}"{" --nogui" if run[0] == "t" else ""}'
    subprocess.Popen(["unshare", "-rm", "sh", "-c", cmd], env=e, stdout=open(RUN / "proton.log", "w"), stderr=subprocess.STDOUT, start_new_session=True)
def shot(n):
    p = RUN / f"{n}.jpg"; subprocess.run(["import", "-window", "root", "-quality", "85", p], env={**os.environ, "DISPLAY": DISP}); print(p)
if __name__ == "__main__":
    c, a = sys.argv[1], sys.argv[2:]
    if c == "start": start("--no-mod" not in a, "--with-mp" in a)
    elif c == "stop": stop()
    elif c == "shot": shot(a[0])
    elif c == "key":
        for k in a: xdo("keydown", k); time.sleep(.12); xdo("keyup", k); time.sleep(.3)
    elif c == "type": xdo("type", "--delay", "120", a[0])
    elif c == "move": xdo("mousemove", *a)
    elif c == "click": xdo("mousemove", *a[:2]); time.sleep(.3); xdo("mousedown", 1); time.sleep(.12); xdo("mouseup", 1)
    elif c == "focus": (RUN / "focus.txt").write_text(a[0])
    elif c == "log": print((UP / "SovietSignals.log").read_text() if (UP / "SovietSignals.log").exists() else "no log")
