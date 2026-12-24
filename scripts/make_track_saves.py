"""Make (or verify) race-start savestates for every Porsche Challenge track, plus the main menu, a championship
race and a two-player race.

Usage (from the repo root, pack Python):
  python -I scripts/make_track_saves.py --exe <build copy>/PorscheChallenge_Recompiled.exe
         [--only 0 5 set2-1] [--verify-only] [--library analysis/tracksaves/library] [--port 4710]

Use a copy of the build (the runs write to the build's cache/ and overlay capture store). Savestates only load on
a build with the same recompiled code, so make the set again after code or hook changes. The runs use the
default HLE BIOS path with the retail SCPH-1001 image, like a player's launch.

Library (12 savestate slots per save folder):
  set1 = the 12 practice tracks, file slots 00-11, in the game's track-list order:
         00-03 Stuttgart, USA, Japan, Alpine; 04-07 the LONG versions; 08-11 the INTERACTIVE versions.
  set2 = 00 main menu, 01 championship race 1 (Stuttgart), 02 two-player single race (Stuttgart).
Load one set with --memcard-dir <library>/setN, or copy its scph1001/ into a build's saves/. UI slot = file + 1.

Route (cold boot, muted, pads blocked, one process at a time on --port). Menu screen id s16 0x801347C0 (valid while
MENU.BIN is resident): 28 language selection, 0 main menu, 9 one player, 18 choose character, 16 game type,
13 track selection, 19/20 choose player 1/2, 17 two-player game type.
  boot -> language (28) -> Cross -> main menu (0).
  Practice track N: u8 0x800D497E = 3 (all track sets shown: the list holds entries i < 4 * this byte; the save
  carries the unlock), then Cross (1 player) -> Down + Cross (practice) -> Cross (character) -> Cross (let's go)
  -> track selection; Right until the list cursor u8 0x800930FC = N -> Cross.
  Championship: Cross (1 player) -> Cross (championship) -> Cross (character) -> Cross until GAME.BIN loads.
  Two players: pad 2 connected from boot; Down + Cross (2 players) -> Cross (player 1) -> Cross (player 2)
  -> Cross (let's go) -> Cross (circuit Stuttgart).
Each race save is taken on the first polled frame of the countdown: GAME.BIN resident (u8 0x8005E988 = 2) and
race phase s8 0x800CC2E8 = 1, with the race tick u32 0x8009BABC still under 10.

Verify (fresh process per save): boot to the language screen, load the slot, then check at +10 and +120 frames
(the same overlay, screen or race settings as the capture; in a race the tick advances), screenshot, run 480 more
frames and check the process is alive and not frozen.
"""

import argparse
import hashlib
import json
import os
import shutil
import socket
import subprocess
import sys
import time
import traceback
from pathlib import Path

OVERLAY, SCREEN, PHASE, TICK = 0x8005E988, 0x801347C0, 0x800CC2E8, 0x8009BABC
SETTINGS = 0x800D4974  # 0x75 demo, 0x77 players, 0x78 mode, 0x7B track list index, 0x7C track, 0x7E track sets
TRACK_SETS, TRACK_CURSOR = 0x800D497E, 0x800930FC
LANGUAGE, MAIN_MENU, TRACK_SELECT = 28, 0, 13
CROSS, DOWN, RIGHT = 0xBFFF, 0xFFBF, 0xFFDF
TRACKS = ("stuttgart usa japan alpine stuttgart-long usa-long alpine-long japan-long "
          "stuttgart-interactive usa-interactive alpine-interactive japan-interactive").split()
EXTRAS = ("main-menu", "championship-stuttgart", "two-player-stuttgart")
ROOT = Path(__file__).resolve().parent.parent


class Client:
    def __init__(self, port):
        self.port, self.next_id = port, 1

    def call(self, cmd, timeout=15, **args):
        req = {"cmd": cmd, "id": self.next_id, **args}
        self.next_id += 1
        with socket.create_connection(("127.0.0.1", self.port), timeout=timeout) as sock:
            sock.sendall((json.dumps(req) + "\n").encode())
            buf = b""
            while True:
                chunk = sock.recv(65536)
                buf += chunk
                whole = buf.strip()
                if whole.startswith(b"{"):
                    try:
                        return json.loads(whole.split(b"\n", 1)[0])
                    except json.JSONDecodeError:
                        pass
                if not chunk:
                    raise ConnectionError(f"no reply to {cmd}")

    def ok(self, cmd, **args):
        reply = self.call(cmd, **args)
        if not reply.get("ok", True) or reply.get("error"):
            raise RuntimeError(f"{cmd}: {reply}")
        return reply

    def mem(self, addr, size):
        r = self.call("read_ram", addr=f"0x{addr:08X}", len=size)
        return bytes.fromhex(r.get("hex") or "")

    def u(self, addr, size=1, signed=False):
        return int.from_bytes(self.mem(addr, size), "little", signed=signed)

    def poke(self, addr, value):
        self.ok("write_ram", addr=f"{addr:08X}", val=f"{value & 0xFF:02X}")

    def frame(self):
        return self.call("frame", timeout=5).get("frame", 0)

    def sample(self):
        ov = self.u(OVERLAY)
        s = self.mem(SETTINGS, 12)
        out = {"frame": self.frame(), "overlay": ov,
               "players": s[3], "mode": s[4], "track_index": s[7], "track": s[8], "track_sets": s[10]}
        if ov == 1:
            out["screen"] = self.u(SCREEN, 2, True)
        if ov == 2:
            out["phase"] = self.u(PHASE, 1, True)
            out["tick"] = self.u(TICK, 4)
        return out


def wait_for(pred, seconds, interval=0.02):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        v = pred()
        if v:
            return v
        time.sleep(interval)
    raise TimeoutError(f"timed out after {seconds}s")


class Game:
    """One muted, pad-blocked, headless runtime with its own save folder; quits (or kills) only its own PID."""

    def __init__(self, exe, out, port, bios, disc, seed_saves=()):
        self.exe, self.out, self.port = Path(exe), Path(out), port
        out.mkdir(parents=True, exist_ok=True)
        self.saves = out / "saves"
        (self.saves / "scph1001").mkdir(parents=True, exist_ok=True)
        for src in seed_saves:
            shutil.copyfile(src, self.saves / "scph1001" / Path(src).name)
        env = {**os.environ, "PSX_DEBUG_SERVER": "1", "SDL_AUDIODRIVER": "dummy", "SDL_AUDIO_DRIVER": "dummy"}
        for key in ("JOYSTICK_ALLOW_BACKGROUND_EVENTS", "XINPUT_ENABLED", "JOYSTICK_RAWINPUT", "JOYSTICK_HIDAPI",
                    "JOYSTICK_WGI", "DIRECTINPUT_ENABLED", "JOYSTICK_DIRECTINPUT", "JOYSTICK_GAMEINPUT"):
            env["SDL_" + key] = "0"
        # Some pads (a Steam Controller) get past those switches: ignore every device but one that does not exist.
        env["SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT"] = "0x0001/0x0001"
        with socket.socket() as test:  # fail early if another process owns the port
            test.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
            test.bind(("127.0.0.1", port))
        self.args = [str(self.exe), "--headless", "--no-launcher", "--bios", str(bios), "--disc", str(disc),
                     "--debug-port", str(port), "--memcard-dir", str(self.saves)]
        self.log = (out / "runtime.log").open("w")
        self.proc = subprocess.Popen(self.args, cwd=self.exe.parent, env=env, stdout=self.log,
                                     stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NO_WINDOW)
        self.client = Client(port)

        def up():
            if self.proc.poll() is not None:
                raise RuntimeError(f"runtime exited {self.proc.returncode}")
            try:
                return self.client.frame() > 0
            except OSError:
                return False
        wait_for(up, 120, 0.25)

    def close(self):
        if self.proc.poll() is None:
            try:
                self.client.call("quit", timeout=8)
            except (OSError, ValueError):
                pass
            try:
                self.proc.wait(timeout=60)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait(timeout=20)
        self.log.close()
        return self.proc.returncode


def state_request(c, op, slot):
    gen = c.ok("savestate_status")["generation"]
    ack = c.ok("savestate", op=op, slot=slot)

    def done():
        s = c.ok("savestate_status")
        return s if s["generation"] != gen and not s["pending"] else None
    status = wait_for(done, 60, 0.002)
    if not status.get("last_ok") or status.get("last_slot") != slot or status.get("last_op") != op:
        raise RuntimeError(f"savestate {op} {slot}: {status}")
    return {"ack": ack, "status": status}


def wait_frames(c, n):
    target = c.frame() + n
    wait_for(lambda: c.frame() >= target, 120, 0.02)


def shot(c, out, stem):
    path = (out / f"{stem}.png").resolve()
    path.unlink(missing_ok=True)
    reply = c.call("screenshot_file", path=path.as_posix(), timeout=30)
    if not reply.get("ok", False):
        raise RuntimeError(f"screenshot_file: {reply}")
    # The file is written after the reply, on the next presented frame.
    wait_for(lambda: path.is_file() and path.stat().st_size > 33, 10, 0.05)
    time.sleep(0.05)
    return path


def screen(c):
    return c.u(SCREEN, 2, True) if c.u(OVERLAY) == 1 else None


def press_to(c, button, want, path, seconds=30):
    """Press `button`, re-pressing every 1.5 s, until the menu screen id is `want`."""
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        c.call("press", buttons=button, frames=6)
        try:
            wait_for(lambda: screen(c) == want, 1.5, 0.02)
        except TimeoutError:
            continue
        path.append((c.frame(), want))
        wait_frames(c, 20)  # let the new screen settle before the next input
        return
    raise TimeoutError(f"screen {want} not reached with {button:#06x}; now {c.sample()}")


def to_main_menu(c, log):
    """Cold boot -> language selection (28) -> Cross -> main menu (0)."""
    wait_for(lambda: screen(c) == LANGUAGE, 300, 0.1)
    log["language_frame"] = c.frame()
    wait_frames(c, 30)
    path = log.setdefault("screens", [(log["language_frame"], LANGUAGE)])
    press_to(c, CROSS, MAIN_MENU, path)


def wait_countdown(c, log, seconds=120):
    """Re-press Cross until GAME.BIN is resident (menus that need one more confirm), then wait for the
    countdown's first polled frame."""
    end = time.monotonic() + seconds
    next_press = 0.0
    while time.monotonic() < end:
        ov = c.u(OVERLAY)
        if ov == 2:
            if c.u(PHASE, 1, True) == 1 and c.u(TICK, 4) < 10:
                return
        elif time.monotonic() >= next_press:
            c.call("press", buttons=CROSS, frames=6)
            next_press = time.monotonic() + 1.5
        time.sleep(0.002)
    raise TimeoutError(f"no countdown: {c.sample()}")


def route(c, entry, log):
    """Drive the menus from a cold boot to the save point of `entry` ("set1", i) or ("set2", i)."""
    to_main_menu(c, log)
    path = log["screens"]
    setname, i = entry
    if setname == "set2" and i == 0:
        wait_frames(c, 30)
        return
    if setname == "set2" and i == 2:
        c.call("press", buttons=DOWN, frames=6)
        wait_frames(c, 20)
        press_to(c, CROSS, 19, path)   # choose player 1
        press_to(c, CROSS, 20, path)   # choose player 2
        press_to(c, CROSS, 17, path)   # two-player game type
        press_to(c, CROSS, TRACK_SELECT, path)  # single race: circuit, Stuttgart
        wait_countdown(c, log)
        return
    if setname == "set1":
        c.poke(TRACK_SETS, 3)
        if c.u(TRACK_SETS) != 3:
            raise RuntimeError("track-set unlock write did not take")
    press_to(c, CROSS, 9, path)        # one player: championship / practice / time trial
    if setname == "set1":
        c.call("press", buttons=DOWN, frames=6)
        wait_frames(c, 20)
    press_to(c, CROSS, 18, path)       # choose character
    if setname == "set2":              # championship: let's go / game type confirms until GAME.BIN loads
        wait_countdown(c, log)
        return
    press_to(c, CROSS, 16, path)       # game type
    press_to(c, CROSS, TRACK_SELECT, path)
    for _ in range(40):
        if c.u(TRACK_CURSOR) == i:
            break
        c.call("press", buttons=RIGHT, frames=6)
        wait_frames(c, 20)
    if c.u(TRACK_CURSOR) != i:
        raise RuntimeError(f"track cursor stuck at {c.u(TRACK_CURSOR)}, wanted {i}")
    log["track_list"] = c.mem(0x800930F8, 24).hex()
    wait_countdown(c, log)


def save_files(folder, slot):
    """The save and thumbnail files for `slot` in a save folder (the file stem is the runtime's own)."""
    return sorted((Path(folder) / "scph1001").glob(f"state_*_slot{slot:02}.*"))


def capture(c, entry, log, out):
    route(c, entry, log)
    request = c.sample()
    state_request(c, "save", entry[1])
    c.call("clear_input")
    log["at_save"] = request
    log["after_save"] = c.sample()
    p = shot(c, out, "capture")
    log["capture_shot"] = str(p)
    if entry[0] == "set1" and (request["overlay"], request.get("phase"), request["track_index"]) != (2, 1, entry[1]):
        raise RuntimeError(f"saved outside the countdown of list entry {entry[1]}: {request}")


def same_scene(a, b):
    keys = ("overlay", "players", "mode", "track_index", "track", "screen")
    return all(a.get(k) == b.get(k) for k in keys)


def verify(exe, files, entry, ref, out, port, bios, disc, log):
    """Fresh process: boot to the language screen, load the slot, check the scene at +10 and +120 frames, screenshot,
    then run to +600 frames and check the process is alive and not frozen."""
    g = Game(exe, out, port, bios, disc, seed_saves=files)
    try:
        c = g.client
        if ref["players"] == 2:
            c.ok("set_input", port=2, buttons="FFFF", connected=1)
        wait_for(lambda: screen(c) == LANGUAGE, 300, 0.1)
        log["load"] = state_request(c, "load", entry[1])
        wait_frames(c, 10)
        start = log["start"] = c.sample()
        wait_frames(c, 110)
        end = log["end"] = c.sample()
        ok = same_scene(start, ref) and same_scene(end, ref)
        if ref["overlay"] == 2:
            ok = ok and end.get("tick", 0) > start.get("tick", 0)
        log["shot"] = str(shot(c, out, "verify"))
        wait_frames(c, 480)
        log["late"] = c.sample()
        log["freeze_check"] = c.call("freeze_check")
        log["alive"] = g.proc.poll() is None
        log["sha256"] = {f.name: hashlib.sha256(f.read_bytes()).hexdigest() for f in files}
        log["verified"] = bool(ok and log["alive"])
        return log["verified"]
    finally:
        log["verify_exit"] = g.close()


def entries(only):
    allx = [("set1", i) for i in range(len(TRACKS))] + [("set2", i) for i in range(len(EXTRAS))]
    if not only:
        return allx
    picked = []
    for o in only:
        setname, _, n = o.rpartition("-") if "-" in o else ("set1", "", o)
        e = (setname, int(n))
        if e not in allx:
            raise SystemExit(f"unknown entry {o}: use 0-11 (tracks) or set2-0..set2-2")
        picked.append(e)
    return picked


def name_of(entry):
    setname, i = entry
    return f"{setname}-{i:02}-{(TRACKS if setname == 'set1' else EXTRAS)[i]}"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", required=True)
    ap.add_argument("--only", nargs="*", default=[], help="track list entries 0-11 and/or set2-0, set2-1, set2-2")
    ap.add_argument("--library", default=str(ROOT / "analysis" / "tracksaves" / "library"))
    ap.add_argument("--out", default=str(ROOT / "analysis" / "tracksaves" / "runs"))
    ap.add_argument("--port", type=int, default=4710)
    ap.add_argument("--bios", default=str(ROOT / "bios" / "SCPH1001.BIN"))
    ap.add_argument("--disc", default=str(ROOT / "disc" / "Porsche Challenge (USA) (En,Fr,Es).cue"))
    ap.add_argument("--verify-only", action="store_true")
    a = ap.parse_args()
    # The runtime starts in the exe's folder, so hand it absolute paths.
    a.exe, a.bios, a.disc = (str(Path(p).resolve()) for p in (a.exe, a.bios, a.disc))
    library = Path(a.library).resolve()
    failed = False
    for entry in entries(a.only):
        name = name_of(entry)
        setname, slot = entry
        out = Path(a.out).resolve() / f"{name}-{time.strftime('%H%M%S')}"
        log = {"entry": name, "set": setname, "file_slot": slot, "ui_slot": slot + 1}
        g = None
        try:
            ref_path = library / "shots" / f"{name}.json"
            if not a.verify_only:
                g = Game(a.exe, out / "capture", a.port, a.bios, a.disc)
                if setname == "set2" and slot == 2:
                    g.client.ok("set_input", port=2, buttons="FFFF", connected=1)
                log["pid"] = g.proc.pid
                capture(g.client, entry, log, out / "capture")
                log["capture_exit"] = g.close()
                g = None
                made = save_files(out / "capture" / "saves", slot)
                if len(made) < 2 or not all(f.stat().st_size for f in made):
                    raise RuntimeError(f"save files missing: {made}")
                dest_dir = library / setname / "scph1001"
                dest_dir.mkdir(parents=True, exist_ok=True)
                for old in save_files(library / setname, slot):
                    old.unlink()
                for src in made:
                    shutil.copyfile(src, dest_dir / src.name)
                (library / "shots").mkdir(parents=True, exist_ok=True)
                shutil.copyfile(out / "capture" / "capture.png", library / "shots" / f"{name}.png")
                ref_path.write_text(json.dumps(log["at_save"], indent=1))
                print(name, "captured", log["at_save"], flush=True)
            files = save_files(library / setname, slot)
            ref = json.loads(ref_path.read_text())
            vlog = log["verify"] = {}
            okv = verify(a.exe, files, entry, ref, out / "verify", a.port, a.bios, a.disc, vlog)
            if (out / "verify" / "verify.png").is_file():
                shutil.copyfile(out / "verify" / "verify.png", library / "shots" / f"{name}-after-120.png")
            print(name, "verified" if okv else "VERIFY FAILED", vlog.get("start"), vlog.get("end"), flush=True)
            failed |= not okv
        except Exception:
            log["error"] = traceback.format_exc()
            print(name, "FAILED", log["error"], flush=True)
            failed = True
        finally:
            if g:
                log["exit"] = g.close()
            out.mkdir(parents=True, exist_ok=True)
            (out / "log.json").write_text(json.dumps(log, indent=1, default=str))
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
