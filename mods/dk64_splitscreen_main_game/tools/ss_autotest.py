#!/usr/bin/env python3
"""Run one automated play-test scenario and report the verdict.

WHY THIS EXISTS
---------------
Every fix used to need a human play-test: build, ask the user to play the exact situation, read
the log. This runs a scenario written in the mod (src/ss_autotest.c) against the real game, with
virtual controllers, and turns what happened into PASS/FAIL. The engine half is
src/game/autotest.cpp, whose header comment describes the environment contract.

WHAT A RUN DOES
---------------
1. Refuses if DK64Recompiled is already running. That instance is the user's; this script never
   touches a process it did not start.
2. Builds and deploys whatever is stale (ss_deploy.py --keep-log), unless --no-build.
3. Builds a throwaway app folder under autotest_runs\\<run>\\home in the repo (gitignored):
   the ROM, copies of the user's config files (sound muted), the freshly built .nrm, and the
   pinned fixture save.
   The user's own saves, config and mods are only ever read.
4. Starts the exe from the repo root (assets load relative to the working directory) with
   --game dk64 and the DK64_AUTOTEST* variables, and waits.
5. Reads the result file, the scenario's `ev=test` records and the telemetry invariants.

The game ends itself: the engine watchdog turns every outcome (finished, timed out, hung, never
started) into a result and exits. Only if that watchdog has itself failed does this script end
the process - and only the one it started, by its own handle, never by name.

USAGE
-----
    python tools/ss_autotest.py coop_smoke            # 2 players by default
    python tools/ss_autotest.py coop_smoke --players 3
    python tools/ss_autotest.py --all --players 2     # every scenario, one build, a summary
    python tools/ss_autotest.py --list                # scenarios the mod defines
    python tools/ss_autotest.py coop_smoke --no-build --save path\\to\\DK64.bin
    python tools/ss_autotest.py --launcher --capture 20   # launcher UI only, window grab at 20 s

--launcher starts the exe WITHOUT --game dk64, so it stays on the launcher and no scenario ever
runs. It is for launcher-side UI such as the update prompt (README base change 12): set
DK64_UPDATE_CHECK=force in this shell, since the check is otherwise off in autotest runs. The
engine watchdog ends the run as NO_MOD at its 120 s boot limit; in this mode that is the expected
end and exits 0. --capture N saves autotest_runs/<run>/window.png N seconds after launch, taken
with PrintWindow on the game's own window handle, so nothing else on the screen can appear in it.

The save: on first use the user's current save is copied to autotest_runs/fixture_DK64.bin and
every later run starts from that copy, so a verdict cannot change because the user played on.
--refresh-save re-pins it; --save uses another file.

Exit codes: 0 PASS, 1 FAIL, 2 the run produced no verdict (crash, hang, timeout, never started).
"""

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time

MOD_ID = "dk64_splitscreen_main_game"
KEEP_RUNS = 10
HERE = os.path.dirname(os.path.abspath(__file__))

VERDICT_HELP = {
    "PASS": "the scenario finished and every check passed",
    "FAIL": "the scenario finished with failed checks (the ev=test lines below say which)",
    "TIMEOUT": "the scenario was still running at the timeout (phase= says where it stopped)",
    "NO_MOD": "the mod never ticked: the game did not start, or the mod did not load "
              "(see stdout.txt / stderr.txt in the run folder)",
    "HANG": "the mod ticked, then stopped: the game thread is stuck (phase= says where)",
    "ERROR": "the runtime raised an error dialog (message= has its text)",
}


def find_repo():
    cur = HERE
    for _ in range(6):
        if os.path.isfile(os.path.join(cur, "us.toml")) and os.path.isdir(os.path.join(cur, "RecompiledFuncs")):
            return cur
        cur = os.path.dirname(cur)
    sys.exit("could not locate the repo root above %s" % HERE)


def game_running():
    try:
        out = subprocess.run(["tasklist"], capture_output=True, text=True, timeout=30).stdout
    except (OSError, subprocess.SubprocessError):
        return False
    return "DK64Recompiled" in out


def md5(path):
    h = hashlib.md5()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 16), b""):
            h.update(chunk)
    return h.hexdigest()


def list_scenarios(repo):
    """Scenario names straight from the mod source, so this list cannot drift from it."""
    src = os.path.join(repo, "mods", MOD_ID, "src", "ss_autotest.c")
    text = open(src, "r", encoding="utf-8").read()
    return re.findall(r'^\s*\{\s*"([a-z0-9_]+)"\s*,\s*([A-Za-z0-9_]+)\s*,\s*"([^"]*)"', text, re.M)


def link_or_copy(src, dst):
    try:
        os.link(src, dst)          # the ROM is 32 MB; a hard link costs nothing
    except OSError:
        shutil.copy2(src, dst)


KEEP_FAILED_RUNS = 30


def run_passed(path):
    try:
        with open(os.path.join(path, "result.txt"), "r", encoding="utf-8", errors="replace") as f:
            return "result=PASS" in f.read()
    except OSError:
        return False


def prune_runs(base):
    # Keep the newest KEEP_RUNS runs, and beyond that every run that did not PASS (up to
    # KEEP_FAILED_RUNS of them): a batch of 17 scenarios once pruned its own two failures before they
    # could be read (2026-12-19), which is exactly the evidence a batch exists to produce.
    runs = sorted(d for d in os.listdir(base) if os.path.isdir(os.path.join(base, d))
                  and d[:8].isdigit())
    old = runs[:-KEEP_RUNS]
    failed = [d for d in old if not run_passed(os.path.join(base, d))]
    keep = set(failed[-KEEP_FAILED_RUNS:])
    for d in old:
        if d not in keep:
            shutil.rmtree(os.path.join(base, d), ignore_errors=True)


def build_home(home, user_dir, nrm, save):
    os.makedirs(os.path.join(home, "mods"))
    os.makedirs(os.path.join(home, "saves"))
    rom = os.path.join(user_dir, "DK64.z64")
    if not os.path.isfile(rom):
        sys.exit("no ROM at %s - start the game once normally and select the ROM" % rom)
    link_or_copy(rom, os.path.join(home, "DK64.z64"))
    for name in ("general.json", "graphics.json", "controls.json", "technical.json"):
        p = os.path.join(user_dir, name)
        if os.path.isfile(p):
            shutil.copy2(p, os.path.join(home, name))
    # Muted: a run should not blare through the user's speakers.
    with open(os.path.join(home, "sound.json"), "w", newline="\n") as f:
        json.dump({"bgm_volume": 0, "main_volume": 0, "sfx_volume": 0}, f, indent=4)
    with open(os.path.join(home, "mods.json"), "w", newline="\n") as f:
        json.dump({"enabled_mods": [MOD_ID], "latest_game_mode": "", "mod_order": [MOD_ID]}, f, indent=4)
    shutil.copy2(nrm, os.path.join(home, "mods", MOD_ID + ".nrm"))
    if save:
        shutil.copy2(save, os.path.join(home, "saves", "DK64.bin"))


def read_result(path):
    out = {}
    if os.path.isfile(path):
        for line in open(path, "r", encoding="utf-8", errors="replace"):
            if "=" in line:
                k, v = line.rstrip("\n").split("=", 1)
                out[k] = v
    return out


def resolve_save(repo, user_dir, explicit, refresh):
    """The save a run starts from. Pinned in autotest_runs/fixture_DK64.bin on first use, so a
    verdict does not change because the user played on. --save overrides it; --refresh-save
    re-pins it from the user's current save."""
    if explicit:
        return explicit
    pinned = os.path.join(repo, "autotest_runs", "fixture_DK64.bin")
    live = os.path.join(user_dir, "saves", "DK64.bin")
    if (refresh or not os.path.isfile(pinned)) and os.path.isfile(live):
        os.makedirs(os.path.dirname(pinned), exist_ok=True)
        shutil.copy2(live, pinned)
        print("pinned the user's current save as the fixture: %s" % pinned)
    return pinned if os.path.isfile(pinned) else None


def capture_window(pid, path):
    """Save the game's window as a PNG, via PrintWindow(PW_CLIENTONLY | PW_RENDERFULLCONTENT) on
    the process's own top-level window: it renders that window's content into a bitmap, so other
    windows on the screen can never end up in the image (a screen grab of the window's rectangle
    could). Returns a short status string."""
    import ctypes
    import struct
    import zlib
    from ctypes import wintypes

    user32 = ctypes.WinDLL("user32", use_last_error=True)
    gdi32 = ctypes.WinDLL("gdi32", use_last_error=True)
    try:
        user32.SetProcessDPIAware()   # real pixel sizes, not DPI-virtualised ones
    except AttributeError:
        pass
    # Handles are 64-bit: without these, ctypes truncates them to int.
    WNDENUMPROC = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    user32.EnumWindows.argtypes = [WNDENUMPROC, wintypes.LPARAM]
    user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
    user32.IsWindowVisible.argtypes = [wintypes.HWND]
    user32.GetClientRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
    user32.GetDC.argtypes = [wintypes.HWND]
    user32.GetDC.restype = wintypes.HDC
    user32.ReleaseDC.argtypes = [wintypes.HWND, wintypes.HDC]
    user32.PrintWindow.argtypes = [wintypes.HWND, wintypes.HDC, wintypes.UINT]
    gdi32.CreateCompatibleDC.argtypes = [wintypes.HDC]
    gdi32.CreateCompatibleDC.restype = wintypes.HDC
    gdi32.CreateCompatibleBitmap.argtypes = [wintypes.HDC, ctypes.c_int, ctypes.c_int]
    gdi32.CreateCompatibleBitmap.restype = wintypes.HBITMAP
    gdi32.SelectObject.argtypes = [wintypes.HDC, wintypes.HGDIOBJ]
    gdi32.SelectObject.restype = wintypes.HGDIOBJ
    gdi32.GetDIBits.argtypes = [wintypes.HDC, wintypes.HBITMAP, wintypes.UINT, wintypes.UINT,
                                ctypes.c_void_p, ctypes.c_void_p, wintypes.UINT]
    gdi32.DeleteObject.argtypes = [wintypes.HGDIOBJ]
    gdi32.DeleteDC.argtypes = [wintypes.HDC]

    found = []

    def on_window(hwnd, _lparam):
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == pid and user32.IsWindowVisible(hwnd):
            found.append(hwnd)
        return True

    user32.EnumWindows(WNDENUMPROC(on_window), 0)

    def client_size(hwnd):
        r = wintypes.RECT()
        user32.GetClientRect(hwnd, ctypes.byref(r))
        return r.right - r.left, r.bottom - r.top

    if not found:
        return "no visible window for pid %d" % pid
    hwnd = max(found, key=lambda h: client_size(h)[0] * client_size(h)[1])
    w, h = client_size(hwnd)
    if w <= 0 or h <= 0:
        return "window has an empty client area"

    class BITMAPINFOHEADER(ctypes.Structure):
        _fields_ = [("biSize", wintypes.DWORD), ("biWidth", wintypes.LONG), ("biHeight", wintypes.LONG),
                    ("biPlanes", wintypes.WORD), ("biBitCount", wintypes.WORD),
                    ("biCompression", wintypes.DWORD), ("biSizeImage", wintypes.DWORD),
                    ("biXPelsPerMeter", wintypes.LONG), ("biYPelsPerMeter", wintypes.LONG),
                    ("biClrUsed", wintypes.DWORD), ("biClrImportant", wintypes.DWORD)]

    win_dc = user32.GetDC(hwnd)
    mem_dc = gdi32.CreateCompatibleDC(win_dc)
    bitmap = gdi32.CreateCompatibleBitmap(win_dc, w, h)
    previous = gdi32.SelectObject(mem_dc, bitmap)
    printed = user32.PrintWindow(hwnd, mem_dc, 0x1 | 0x2)
    header = BITMAPINFOHEADER(ctypes.sizeof(BITMAPINFOHEADER), w, -h, 1, 32, 0, 0, 0, 0, 0, 0)  # top-down BGRA
    pixels = ctypes.create_string_buffer(w * h * 4)
    rows = gdi32.GetDIBits(mem_dc, bitmap, 0, h, pixels, ctypes.byref(header), 0)
    gdi32.SelectObject(mem_dc, previous)
    gdi32.DeleteObject(bitmap)
    gdi32.DeleteDC(mem_dc)
    user32.ReleaseDC(hwnd, win_dc)
    if not printed or rows != h:
        return "PrintWindow failed (printed=%d rows=%d)" % (printed, rows)

    data = pixels.raw
    raw = bytearray()
    for y in range(h):
        row = data[y * w * 4:(y + 1) * w * 4]
        rgb = bytearray(w * 3)
        rgb[0::3] = row[2::4]
        rgb[1::3] = row[1::4]
        rgb[2::3] = row[0::4]
        raw.append(0)       # PNG filter type: none
        raw += rgb

    def chunk(kind, body):
        return (struct.pack(">I", len(body)) + kind + body +
                struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF))

    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
           chunk(b"IDAT", zlib.compress(bytes(raw), 6)) + chunk(b"IEND", b""))
    with open(path, "wb") as f:
        f.write(png)
    return "saved %dx%d to %s" % (w, h, path)


def run_one(repo, scenario, players, timeout, exe, nrm, save, user_dir, launcher=False, capture=None):
    """One launch of one scenario. Returns (verdict, result dict, log path)."""
    # In the repo, NOT under %LOCALAPPDATA%: `python` here is the Microsoft Store build, an MSIX
    # package, and Windows silently redirects a packaged app's NEW folders under AppData\Local
    # into its private Packages\...\LocalCache. The first run (2026-12-13) wrote the ROM, save and
    # .nrm there, the game looked in the real folder, found no ROM, never started, and the run
    # ended NO_MOD. (Writing into a folder that already exists, as ss_deploy.py does, is not
    # redirected.)
    base = os.path.join(repo, "autotest_runs")
    os.makedirs(base, exist_ok=True)
    prune_runs(base)
    run_id = "%s_%s_%dp" % (time.strftime("%Y%m%d-%H%M%S"), scenario, players)
    run_dir = os.path.join(base, run_id)
    home = os.path.join(run_dir, "home")
    build_home(home, user_dir, nrm, save)

    log = os.path.join(run_dir, "dk64_input_debug.log")
    result_path = os.path.join(run_dir, "result.txt")
    crash_log = os.path.join(run_dir, "dk64_crash.log")
    env = dict(os.environ)
    env.update({
        "APP_FOLDER_PATH": home,
        "DK64_INPUT_LOG": log,
        "DK64_CRASH_LOG": crash_log,
        "DK64_AUTOTEST": scenario,
        "DK64_AUTOTEST_PLAYERS": str(players),
        "DK64_AUTOTEST_TIMEOUT": str(timeout),
        "DK64_AUTOTEST_RESULT": result_path,
    })

    print("run      : %s" % run_dir)
    print("scenario : %s, %d player(s), timeout %ds" % (scenario, players, timeout))
    print("exe      : %s (md5 %s)" % (exe, md5(exe)[:12]))
    print("mod      : %s (md5 %s)" % (nrm, md5(nrm)[:12]))
    print("save     : %s" % (("%s (md5 %s)" % (save, md5(save)[:12])) if save else "none (new file)"))
    print()

    t0 = time.time()
    with open(os.path.join(run_dir, "stdout.txt"), "wb") as so, open(os.path.join(run_dir, "stderr.txt"), "wb") as se:
        args = [exe] if launcher else [exe, "--game", "dk64"]
        proc = subprocess.Popen(args, cwd=repo, env=env, stdout=so, stderr=se)
        # The engine watchdog ends the run itself at the timeout at the latest; this grace only
        # covers that watchdog failing. Terminating here is the one place this script ends a
        # process, and it is the child it started, by its handle.
        grace = timeout + 90
        if capture is not None:
            try:
                proc.wait(timeout=capture)
            except subprocess.TimeoutExpired:
                try:
                    status = capture_window(proc.pid, os.path.join(run_dir, "window.png"))
                except Exception as e:      # a failed grab must not lose the run's verdict
                    status = "capture failed: %s" % e
                print("capture  : %s" % status)
        try:
            code = proc.wait(timeout=grace)
            killed = False
        except subprocess.TimeoutExpired:
            proc.terminate()
            code = proc.wait(timeout=30)
            killed = True
    elapsed = time.time() - t0

    res = read_result(result_path)
    verdict = res.get("result")
    if killed:
        verdict = "RUNNER_TIMEOUT"
    elif verdict is None:
        verdict = "CRASH" if code not in (0, 1) else "NO_RESULT"

    print("process exited with %d (0x%08X) after %.0fs" % (code, code & 0xFFFFFFFF, elapsed))
    print()
    tests = []
    if os.path.isfile(log):
        for line in open(log, "r", encoding="utf-8", errors="replace"):
            if " ev=test" in line or line.startswith("[autotest]"):
                tests.append(line.rstrip())
    print("---- scenario records ----")
    for line in tests[-80:] if tests else ["(none - the scenario never logged a check)"]:
        print(line)
    print()

    if os.path.isfile(log):
        updates = [l.rstrip() for l in open(log, "r", encoding="utf-8", errors="replace")
                   if l.startswith("[update]")]
        if updates:
            print("---- update checker ----")
            for line in updates:
                print(line)
            print()

    if verdict not in ("PASS", "FAIL"):
        # The game's own last words: a missing ROM, a mod that failed to load, an SDL error.
        for name in ("stderr.txt", "stdout.txt"):
            p = os.path.join(run_dir, name)
            if os.path.isfile(p):
                lines = [l.rstrip() for l in open(p, "r", encoding="utf-8", errors="replace")
                         if not l.startswith("[snap]")]
                print("---- %s (last lines) ----" % name)
                for l in lines[-15:] or ["(empty)"]:
                    print(l)
                print()

    if verdict == "CRASH" and os.path.isfile(crash_log):
        print("---- crash ----")
        subprocess.run([sys.executable, os.path.join(HERE, "ss_crash.py"), crash_log], cwd=repo)
        print()

    if os.path.isfile(log):
        print("---- telemetry invariants (ss_logcheck.py check) ----")
        subprocess.run([sys.executable, os.path.join(HERE, "ss_logcheck.py"), "check", log], cwd=repo)
        print()

    print("=" * 72)
    print("VERDICT: %s - %s" % (verdict, VERDICT_HELP.get(verdict, {
        "CRASH": "the process died without a result (see the crash section)",
        "NO_RESULT": "the process exited without writing a result",
        "RUNNER_TIMEOUT": "the engine watchdog did not end the run; the runner ended its own child",
    }.get(verdict, ""))))
    for k in ("failed", "phase", "ticks", "elapsed_ms", "message"):
        if res.get(k):
            print("  %s=%s" % (k, res[k]))
    print("  log: %s" % log)
    print("=" * 72)
    return verdict, res, log


def main():
    ap = argparse.ArgumentParser(description="Run automated play-test scenarios.")
    ap.add_argument("scenario", nargs="?")
    ap.add_argument("--all", action="store_true", help="run every scenario the mod defines, one build")
    ap.add_argument("--players", type=int, default=2, help="virtual controllers, 1-4 (default 2)")
    ap.add_argument("--timeout", type=int, default=600, help="scenario timeout in seconds (default 600)")
    ap.add_argument("--save", help="save file to start from (default: the pinned fixture)")
    ap.add_argument("--refresh-save", action="store_true",
                    help="re-pin the fixture from the user's current save")
    ap.add_argument("--no-build", action="store_true", help="run the current build as it is")
    ap.add_argument("--list", action="store_true", help="list the scenarios the mod defines")
    ap.add_argument("--launcher", action="store_true",
                    help="stay on the launcher (no --game): for launcher UI such as the update prompt")
    ap.add_argument("--capture", type=float, metavar="SECONDS",
                    help="save the game window to <run>/window.png this many seconds after launch")
    args = ap.parse_args()
    # The subprocesses below (ss_deploy, ss_logcheck, ss_crash) write straight to the console;
    # without line buffering their output lands above this script's own buffered lines.
    sys.stdout.reconfigure(line_buffering=True)

    repo = find_repo()
    known = [s[0] for s in list_scenarios(repo)]
    if args.list:
        for name, _fn, desc in list_scenarios(repo):
            print("  %-24s %s" % (name, desc))
        return 0
    if args.launcher:
        # No scenario ever runs on the launcher; the name only labels the run folder.
        scenarios = [args.scenario or "launcher"]
    elif args.all:
        scenarios = known
    elif args.scenario:
        if args.scenario not in known:
            print("unknown scenario %r; the mod defines: %s" % (args.scenario, ", ".join(known)))
            return 2
        scenarios = [args.scenario]
    else:
        ap.error("name a scenario, or --all, or --list")

    if game_running():
        print("DK64Recompiled is already running. Close it and re-run.")
        print("(Not touching it - an instance this script did not start is the user's.)")
        return 2

    if not args.no_build:
        r = subprocess.run([sys.executable, os.path.join(HERE, "ss_deploy.py"), "--keep-log"], cwd=repo)
        if r.returncode != 0:
            print("build/deploy failed (exit %d) - not running." % r.returncode)
            return 2

    user_dir = os.path.join(os.environ.get("LOCALAPPDATA"), "DK64Recompiled")
    exe = os.path.join(repo, "build-cmake", "DK64Recompiled.exe")
    nrm = os.path.join(repo, "mods_out", MOD_ID + ".nrm")
    save = resolve_save(repo, user_dir, args.save, args.refresh_save)

    results = []
    for sc in scenarios:
        if len(scenarios) > 1:
            print()
            print("#" * 72)
            print("# %s" % sc)
            print("#" * 72)
        verdict, res, log = run_one(repo, sc, args.players, args.timeout, exe, nrm, save, user_dir,
                                    launcher=args.launcher, capture=args.capture)
        results.append((sc, verdict, res, log))

    if args.launcher:
        # The watchdog's 120 s boot limit is the expected end on the launcher.
        ok = all(v == "NO_MOD" for _s, v, _r, _l in results)
        print("launcher mode: %s" % ("ended NO_MOD at the boot limit, as expected" if ok else
                                     "did NOT end as NO_MOD - read the output above"))
        return 0 if ok else 2

    if len(results) > 1:
        print()
        print("SUMMARY (%d player(s))" % args.players)
        for sc, verdict, res, _log in results:
            print("  %-24s %-14s failed=%s" % (sc, verdict, res.get("failed", "-")))
    codes = [0 if v == "PASS" else (1 if v == "FAIL" else 2) for _s, v, _r, _l in results]
    return max(codes)


if __name__ == "__main__":
    sys.exit(main())
