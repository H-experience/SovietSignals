"""The sandbox around the test game: mods of other people run in here too.

Inside there is only the system (read-only), the game, Proton and the lab folder. No internet, no home folder, no Steam
login files, no real screen or sound. The lab folder itself can be written, so never keep anything of value in it.
One opening is left: the game does not start without the running Steam client, so its local port and shared memory are
passed in. A plugin could talk to Steam like any game does. For a plugin you do not trust at all use another machine.
"""
import glob, shlex, subprocess
from pathlib import Path

KEEP = ("HOME", "PATH", "LANG", "USER", "LOGNAME", "TZ", "DISPLAY", "PULSE_SERVER", "SteamAppId", "SteamGameId")
KEEP_START = ("STEAM_COMPAT_", "WINE", "DXVK_", "PROTON_", "SU_", "SS_", "SC_", "SF_", "LC_")

def box(lab, steam, display, saves, env):
    """The bwrap command line, to be followed by the program. Needs the overlay of the game to be mounted at lab/game."""
    a = ["bwrap", "--unshare-net", "--die-with-parent", "--new-session", "--proc", "/proc", "--dev", "/dev", "--bind", "/dev/shm", "/dev/shm", "--tmpfs", "/tmp", "--tmpfs", "/run"]
    a += ["--clearenv"]  # tokens and sockets of the desktop session stay outside
    for k, v in env.items():
        if k in KEEP or k.startswith(KEEP_START): a += ["--setenv", k, v]
    for d in ("/usr", "/etc", "/sys"): a += ["--ro-bind", d, d]
    for d in ("/bin", "/sbin", "/lib", "/lib64", "/lib32"):
        p = Path(d)
        if p.is_symlink(): a += ["--symlink", str(p.readlink()), d]
        elif p.exists(): a += ["--ro-bind", d, d]
    for d in ["/dev/dri", *glob.glob("/dev/nvidia*")]: a += ["--dev-bind", d, d]
    a += ["--tmpfs", str(Path.home())]
    real = Path(steam).resolve()
    for n in ("legacycompat", "linux64", "linux32", "ubuntu12_32", "ubuntu12_64"):  # programs only, never config or userdata: the login is there
        if (real / n).exists(): a += ["--ro-bind", str(real / n), str(Path(steam) / n)]
    a += ["--ro-bind", str(real / "steamapps/common/Proton - Experimental"), str(Path(steam) / "steamapps/common/Proton - Experimental")]
    for n in ("sdk32", "sdk64"):  # where the game looks for Steam's library
        l = Path.home() / ".steam" / n
        if l.is_symlink(): a += ["--symlink", str(l.readlink()), str(l)]
    for n in ("steam.pid", "steam.pipe"):
        f = Path.home() / ".steam" / n
        if f.exists(): a += ["--ro-bind", str(f), str(f)]
    lock = Path(lab) / "proton.lock"; lock.touch()  # Proton wants to lock its own folder, it gets a file of the lab for that
    a += ["--bind", str(lock), str(Path(steam) / "steamapps/common/Proton - Experimental/dist.lock"), "--bind", str(lab), str(lab)]
    if Path(saves).is_symlink(): a += ["--bind", str(Path(saves).resolve()), str(Path(saves).resolve())]
    x = f"/tmp/.X11-unix/X{display.lstrip(':')}"
    a += ["--bind", x, x]
    return shlex.join(a)

def steam_port(lab, env):
    """The one way out: Steam's local port, through a socket file in the lab folder. Ends with lab.py stop."""
    s = Path(lab) / "steam.sock"; s.unlink(missing_ok=True)
    subprocess.Popen(["socat", f"UNIX-LISTEN:{s},fork,mode=600", "TCP:127.0.0.1:57343"], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
    return f'socat TCP-LISTEN:57343,bind=127.0.0.1,reuseaddr,fork UNIX-CONNECT:{shlex.quote(str(s))} & sleep .3; exec "$@"'
