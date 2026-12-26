#!/usr/bin/python3
"""Per-user Framework 13 Pro motion curve for GNOME Wayland.

Run as your desktop user: /usr/bin/python3 fwcurve.py status | install | apply | undo
GNOME 50 uses a per-Shell systemd drop-in and the packaged C library.
With native GNOME support, install imports the curve into touchpad GSettings.
Run apply after editing curve.ini, or install again after a GNOME major upgrade.
"""
import argparse
import configparser
import ctypes
import fcntl
import hashlib
import json
import math
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time

HOME = Path.home()
CONFIG = Path(os.environ.get("XDG_CONFIG_HOME", HOME / ".config"))
SOURCE = CONFIG / "framework-gnome50-curve/curve.ini"
BASE = HOME / ".local/share/fwcurve"
SCRIPT = BASE / "fwcurve.py"
LIB = BASE / "fwcurve.so"
STATE = BASE / "original-settings.json"
UNITS = CONFIG / "systemd/user"
DROP = "80-fwcurve.conf"
RUN = Path(os.environ.get("XDG_RUNTIME_DIR", f"/run/user/{os.getuid()}")) / "fwcurve"
ENV = RUN / "shell.env"
DATA = RUN / "motion.bin"
RESULT = RUN / "applied"
SCHEMA = "org.gnome.desktop.peripherals.touchpad"
PROFILE = "accel-profile"
CUSTOM = "custom-accel-config"
# Built-in Framework Gentle recovery curve.
RECOVERY = """[Curve]
Step=0.30
Points=0.0;0.0636;0.16824;0.31392;0.50172;0.73056;1.00152;1.3146;1.6698;2.06712;2.50656;2.99028;3.51612;4.08516;4.6974;5.35392;6.05364;6.79656;7.58484;8.41632;9.29316;10.21428;11.17968;12.19044;13.24656;14.34804;15.49488;16.68816;17.9268;19.21188;20.54232;21.91596;23.29716;24.67836;
"""

def output(*args):
    return subprocess.check_output(args, text=True, timeout=10).strip()


def write(path, data):
    path.parent.mkdir(parents=True, mode=0o700, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as tmp:
        tmp.write(data if isinstance(data, bytes) else data.encode())
    os.replace(tmp.name, path)


def parse_curve(text):
    ini = configparser.ConfigParser(interpolation=None, inline_comment_prefixes=("#",))
    ini.read_string(text)
    candidates = []
    for section in ini.values():
        keys = {re.sub("[^a-z0-9]", "", k): v.strip() for k, v in section.items()}
        step = next((keys[k] for k in ("step", "motionstep", "customstep", "pointerstep") if k in keys), None)
        points = next((keys[k] for k in ("points", "motionpoints", "custompoints", "pointerspeeds", "speeds") if k in keys), None)
        if step and points:
            if keys.get("enabled", "true").lower() in ("0", "false", "off", "no"):
                raise ValueError("This curve is disabled in curve.ini.")
            values = [float(v) for v in re.split(r"[,;\s]+", points.strip("[] ;,\n\t"))]
            candidates.append((float(step), values))
    if len(candidates) != 1:
        raise ValueError("Expected one INI section with Step and Points. Check the original file.")
    step, values = candidates[0]
    if not (0 < step <= 1000 and 2 <= len(values) <= 64 and values[0] == 0
            and any(values) and all(math.isfinite(x) and 0 <= x <= 1000 for x in values)):
        raise ValueError("Invalid curve. Expected a positive step and 2–64 nonnegative speeds starting at zero.")
    return step, values


def curve():
    if not SOURCE.is_file():
        raise ValueError(f"Missing {SOURCE}. Use install --recover only to create the Framework Gentle curve.")
    return parse_curve(SOURCE.read_text(encoding="utf-8-sig"))


def packet(step, values):
    data = struct.pack(f"={len(values)+1}d", step, *values)
    return hashlib.sha256(data).hexdigest()[:16].encode() + data


def major():
    version = output("gnome-shell", "--version")
    found = re.search(r"\b(\d{2,})\b", version)
    if not found:
        raise ValueError(f"Unknown GNOME version {version}")
    return int(found[1])


def native_available():
    return (CUSTOM in output("gsettings", "list-keys", SCHEMA).split()
            and "'custom'" in output("gsettings", "range", SCHEMA, PROFILE))


def active_shell():
    units = output("systemctl", "--user", "list-units", "--no-legend", "--plain",
                   "--state=running", "org.gnome.Shell*.service")
    names = [line.split()[0] for line in units.splitlines()
             if re.fullmatch(r"org\.gnome\.Shell(@[a-zA-Z0-9_-]+)?\.service", line.split()[0])]
    if len(names) != 1:
        raise ValueError("Expected one running GNOME Shell user unit. Check systemctl --user status 'org.gnome.Shell*'.")
    unit = names[0]
    pid = int(output("systemctl", "--user", "show", unit, "-p", "MainPID", "--value"))
    proc = Path(f"/proc/{pid}")
    if (proc / "exe").resolve().name != "gnome-shell":
        raise ValueError(f"Unexpected main process for {unit}. Log out and back in after a Shell upgrade.")
    return unit, pid, (proc / "maps").read_text()


def dropins():
    return list(UNITS.glob(f"org.gnome.Shell*.service.d/{DROP}"))


def remove_bridge():
    for path in dropins():
        path.unlink()
    for path in [ENV, DATA, RESULT, LIB]:
        path.unlink(missing_ok=True)
    subprocess.run(["systemctl", "--user", "daemon-reload"], check=True)


SCROLL = SOURCE.with_name("vertical-factor")
def refresh_scroll():
    try:
        factor = float(SCROLL.read_text())
        if not 0.1 <= factor <= 2: factor = 1.0
    except (OSError,ValueError):
        factor = 1.0
    write(RUN / "vertical", struct.pack("=d",factor))


def prepare():
    # Optional ExecStartPre. systemd rereads EnvironmentFile before ExecStart.
    ENV.unlink(missing_ok=True)
    RESULT.unlink(missing_ok=True)
    if not LIB.is_file() or major() != 50 or native_available():
        return
    # Resolve the shared library and dependencies in this expendable process first.
    ctypes.CDLL(str(LIB), mode=os.RTLD_NOW)
    write(DATA, packet(*curve()))
    refresh_scroll()
    # WSF may prune itself from getenv(). Linux keeps the initial exec environment here.
    initial = Path("/proc/self/environ").read_bytes().split(b"\0")
    previous = next((s[11:].decode() for s in initial if s.startswith(b"LD_PRELOAD=")), "")
    entries = [p for p in re.split(r"[:\s]+", previous) if p and p != str(LIB)]
    entries.append(str(LIB))
    if any(not re.fullmatch(r"[a-zA-Z0-9./_+@-]+", p) for p in entries):
        raise ValueError("Unusual preload path. Using the original Shell environment.")
    write(ENV, "LD_PRELOAD=" + ":".join(entries) + "\n")


def install_bridge():
    unit, pid, maps = active_shell()
    if not re.fullmatch(r"[a-zA-Z0-9./_+@-]+", str(HOME)):
        raise ValueError("The Shell helper requires a simple home path without spaces or colons.")
    # Refuse to layer over a still-installed version of the previous patch.
    mutter = {Path(line.split()[-1]) for line in maps.splitlines()
              if re.search(r"/libmutter-\d+\.so[.\d]*$", line)}
    if not mutter:
        raise ValueError("Cannot identify the running Mutter library. Log out and back in, then retry.")
    for path in mutter:
        binary = path.read_bytes()
        if b"framework-gnome50-curve" in binary:
            raise ValueError(f"The old patch is still in {path}. Check the Ubuntu package before installing.")
        if not any(fn in binary for fn in (b"libinput_device_config_accel_set_profile",
                                            b"libinput_device_config_accel_set_speed")):
            raise ValueError(f"Cannot find the expected libinput calls in {path}.")
    binary = Path(__file__).with_name('bridge.so')
    if not binary.is_file():
        binary = Path('/usr/lib/framework-touchpad/bridge.so')
    ctypes.CDLL(str(binary), mode=os.RTLD_NOW)
    write(LIB, binary.read_bytes())
    drop = UNITS / f"{unit}.d" / DROP
    prepare()
    if not ENV.exists():
        raise ValueError("Shell preflight skipped the helper. Check version and settings.")
    ENV.unlink()
    write(drop, """[Service]
ExecStartPre=-/usr/bin/python3 -I %h/.local/share/fwcurve/fwcurve.py prepare
EnvironmentFile=-%t/fwcurve/shell.env
ExecStartPost=-/usr/bin/rm -f %t/fwcurve/shell.env
""")
    for other in dropins():
        if other != drop:
            other.unlink()
    subprocess.run(["systemctl", "--user", "daemon-reload"], check=True)
    paths = output("systemctl", "--user", "show", unit, "-p", "DropInPaths", "--value")
    if str(drop) not in paths.split():
        raise ValueError(f"systemd did not register {drop}. Run undo before logging out.")
    print(f"Installed for {unit}. Save work, log out and back in, then run status.")


def native(action, source=None):
    from gi.repository import Gio, GLib
    settings = Gio.Settings.new(SCHEMA)
    keys = [CUSTOM, PROFILE]
    if action == "undo":
        saved = json.loads(STATE.read_text())
        changes = {key: GLib.Variant.parse(settings.get_value(key).get_type(), saved[key], None, None)
                   if saved[key] is not None else None for key in keys}
    else:
        step, values = source
        config = settings.get_value(CUSTOM).unpack()
        if action == "status":
            same = (settings.get_string(PROFILE) == "custom" and config.get("pointer-step") == step
                    and config.get("pointer-speeds") == values)
            print("Native touchpad settings", "match curve.ini." if same else "differ from curve.ini.")
            return
        if not STATE.exists():
            saved = {}
            for key in keys:
                value = settings.get_user_value(key)
                saved[key] = value.print_(True) if value is not None else None
            write(STATE, json.dumps(saved))
        config = GLib.VariantDict.new(settings.get_value(CUSTOM))
        config.insert_value("pointer-step", GLib.Variant("d", step))
        config.insert_value("pointer-speeds", GLib.Variant("ad", values))
        changes = {CUSTOM: config.end(), PROFILE: GLib.Variant("s", "custom")}
    settings.delay()
    for key, value in changes.items():
        if not settings.is_writable(key):
            raise ValueError(f"Locked setting {key}")
        if value is None:
            settings.reset(key)
        elif not settings.set_value(key, value):
            raise ValueError(f"Could not set {key}")
    settings.apply()
    Gio.Settings.sync()
    check = Gio.Settings.new(SCHEMA)
    for key, value in changes.items():
        actual = check.get_user_value(key)
        if (value is None and actual is not None) or (value is not None and
                (actual is None or actual.unpack() != value.unpack())):
            raise ValueError(f"Could not verify {key}. Original settings saved at {STATE}.")
    if action == "undo":
        STATE.unlink()
    else:
        print("GNOME native curve saved and verified for all touchpads.")


def bridge_status(payload, apply=False):
    unit, pid, maps = active_shell()
    loaded = str(LIB) in maps
    print(unit, "PID", pid, "| helper loaded", loaded, "| WSF mapped", "libwsf_preload.so" in maps)
    if not apply:
        for line in maps.splitlines():
            if re.search(r"/libmutter-\d+\.so[.\d]*", line):
                if line.endswith("(deleted)"):
                    print("Mutter changed on disk. Log out and back in to load the installed version.")
                else:
                    library = Path(line.split()[-1])
                    marker = b"framework-gnome50-curve" in library.read_bytes()
                    print("Previous curve.ini patch marker in", library.name, marker)
                break
    if not loaded:
        if apply: raise ValueError("Helper inactive. Set up the helper, then log out and back in.")
        print("Log out and back in." if dropins() else "Run install to enable the helper.")
        return
    if apply:
        write(DATA, payload)
        refresh_scroll()
        RESULT.unlink(missing_ok=True)
        old = output("gsettings", "get", SCHEMA, PROFILE)
        alternate = "adaptive" if old == "'flat'" else "flat"
        try:
            subprocess.run(["gsettings", "set", SCHEMA, PROFILE, alternate], check=True)
            time.sleep(0.25)
        finally:
            subprocess.run(["gsettings", "set", SCHEMA, PROFILE, old], check=True)
        time.sleep(0.3)
    report = RESULT.read_text().split() if RESULT.exists() else []
    if report == [str(pid), payload[:16].decode(), "accepted"]:
        print("libinput accepted this curve for 093A:1343 in the current Shell.")
    else:
        print("Curve unconfirmed. Last report", report or "none", "Expected", pid, payload[:16].decode())
        if apply:
            raise ValueError("Check the device ID, user unit and GNOME version.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["status", "install", "apply", "undo", "prepare"])
    parser.add_argument("--recover", action="store_true", help="create the Framework Gentle curve only if missing")
    args = parser.parse_args()
    action = args.action
    if os.getuid() == 0:
        raise ValueError("Run as your own desktop user.")
    if action == "status":
        print("Shell", output("gnome-shell", "--version"), "| session", os.getenv("XDG_SESSION_TYPE"))
        print("Curve", SOURCE, "| present", SOURCE.is_file())
        print("Drop-ins", [str(p) for p in dropins()])
        if shutil.which("dpkg-query"):
            subprocess.run(["dpkg-query", "-W", "-f=${Package} ${Version}\\n", "libmutter-*-0"])
        log = Path("/var/log/dpkg.log")
        if os.access(log, os.R_OK):
            with log.open(errors="replace") as records:
                updates = [s.strip() for s in records if re.search(r" upgrade libmutter-\d+-0[: ]", s)]
            for record in updates[-3:]:
                print(record)
        print("Native settings available", native_available())
        print("Touchpad profile", output("gsettings", "get", SCHEMA, PROFILE))
    else:
        RUN.mkdir(mode=0o700, exist_ok=True)
    if action == "prepare":
        prepare()
        return
    if action == "undo":
        remove_bridge()
        if STATE.exists():
            native("undo")
        print("Disabled. Log out and back in to unload any running helper.")
        return
    if action == "install" and args.recover:
        SOURCE.parent.mkdir(parents=True, exist_ok=True)
        with SOURCE.open("x") as f:
            f.write(RECOVERY)
    source = curve()
    print(f"{len(source[1])} motion points, step {source[0]:g}")
    version = major()
    supported = native_available()
    if action == "status":
        if supported and version >= 51:
            native(action, source)
        else:
            bridge_status(packet(*source))
        return
    if os.getenv("XDG_SESSION_TYPE") != "wayland":
        raise ValueError("Run inside the GNOME Wayland session on the Framework.")
    if action == "install":
        BASE.mkdir(parents=True, exist_ok=True, mode=0o700)
        if not (BASE / "original-curve.ini").exists():
            write(BASE / "original-curve.ini", SOURCE.read_bytes())
        write(SCRIPT, Path(__file__).read_bytes())
    elif not SCRIPT.exists():
        raise ValueError("Run install first.")
    if supported and version >= 51:
        native(action, source)
        if dropins():
            remove_bridge()
            print("Old GNOME 50 helper disabled. Log out and back in once.")
    elif version == 50 and not supported:
        if action == "install":
            install_bridge()
        else:
            bridge_status(packet(*source), apply=True)
    else:
        raise ValueError("Unexpected Shell/schema combination. Check status and finish any pending upgrade.")


if __name__ == "__main__":
    try:
        if len(sys.argv) > 1 and sys.argv[1] in ("install", "undo", "apply"):
            RUN.mkdir(mode=0o700, exist_ok=True)
            lock = (RUN / "lock").open("a")
            fcntl.flock(lock, fcntl.LOCK_EX)
        main()
    except (OSError, ValueError, configparser.Error, subprocess.SubprocessError, ImportError) as error:
        sys.exit(f"fwcurve — {error}")
