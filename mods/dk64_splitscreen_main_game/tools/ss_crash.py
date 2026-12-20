#!/usr/bin/env python3
"""Resolve the crash recorder's stack frames to function names.

WHY THIS EXISTS
---------------
Windows Error Reporting only says "access violation in VCRUNTIME140.dll at 0x10e4b" (memcpy) - not
which recompiled N64 function made the bad copy. The engine's crash recorder (src/main/main.cpp,
dk64_crash_veh) writes the fault and the call stack as module+offset frames to
%LOCALAPPDATA%\\DK64Recompiled\\dk64_crash.log. This maps the DK64Recompiled.exe frames to names
using the linker map (build-cmake/DK64Recompiled.map, from /MAP in CMakeLists.txt). Recompiled
functions keep their N64 names (func_global_asm_806E225C), so the result points straight at the
decomp.

USAGE
-----
    python tools/ss_crash.py            # the most recent recorded access violation(s)
    python tools/ss_crash.py --all      # every session in the file

The map must come from the same build as the exe that crashed: ss_deploy.py rebuilds both together,
and this warns if the exe is newer than the map.
"""
import os
import re
import sys
import time
import bisect


def find_repo():
    cur = os.path.abspath(os.path.dirname(__file__))
    for _ in range(6):
        if os.path.isfile(os.path.join(cur, "us.toml")) and os.path.isdir(os.path.join(cur, "build-cmake")):
            return cur
        parent = os.path.dirname(cur)
        if parent == cur:
            break
        cur = parent
    print("could not locate the repo root", file=sys.stderr)
    sys.exit(2)


def load_map(path):
    """(sorted rvas, names) from an lld-link /MAP: ' 0001:xxxxxxxx  name  VVVVVVVVVVVVVVVV  obj'."""
    base = 0x140000000
    line_re = re.compile(r"^\s*[0-9A-Fa-f]{4}:[0-9A-Fa-f]{8}\s+(\S+)\s+([0-9A-Fa-f]{16})\b")
    entries = []
    with open(path, "r", encoding="utf-8", errors="ignore") as f:
        for line in f:
            m = re.search(r"Preferred load address is ([0-9A-Fa-f]+)", line)
            if m:
                base = int(m.group(1), 16)
                continue
            m = line_re.match(line)
            if m:
                va = int(m.group(2), 16)
                if va >= base:
                    entries.append((va - base, m.group(1)))
    entries.sort()
    return [e[0] for e in entries], [e[1] for e in entries]


def resolve(rvas, names, rva):
    i = bisect.bisect_right(rvas, rva) - 1
    if i < 0:
        return "?"
    return "%s+0x%X" % (names[i], rva - rvas[i])


def session_time(header):
    """The recorder stamps each session in hex local time: '7EA-B-4 13:D' is 2026-11-04 19:13.
    Returns a POSIX timestamp, or None if the header does not parse."""
    m = re.search(r"([0-9A-Fa-f]+)-([0-9A-Fa-f]+)-([0-9A-Fa-f]+) ([0-9A-Fa-f]+):([0-9A-Fa-f]+)", header)
    if not m:
        return None
    y, mo, d, h, mi = (int(g, 16) for g in m.groups())
    try:
        return time.mktime((y, mo, d, h, mi, 0, 0, 0, -1))
    except (OverflowError, ValueError):
        return None


def main():
    repo = find_repo()
    # A path argument (the autotest runner passes its run's own crash log), else DK64_CRASH_LOG,
    # else the shared log every ordinary launch appends to.
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    log = (args[0] if args else os.environ.get("DK64_CRASH_LOG") or
           os.path.join(os.environ.get("LOCALAPPDATA", ""), "DK64Recompiled", "dk64_crash.log"))
    mapf = os.path.join(repo, "build-cmake", "DK64Recompiled.map")
    exe = os.path.join(repo, "build-cmake", "DK64Recompiled.exe")
    if not os.path.isfile(log):
        print("no crash log at %s (the recorder has not run, or nothing crashed)" % log)
        return 2
    if not os.path.isfile(mapf):
        print("no map at %s - rebuild with ss_deploy.py" % mapf)
        return 2
    if os.path.isfile(exe) and os.path.getmtime(exe) > os.path.getmtime(mapf) + 5:
        print("WARNING: the exe is newer than the map; names may be wrong")

    rvas, names = load_map(mapf)
    text = open(log, "r", encoding="utf-8", errors="ignore").read()
    sessions = text.split("=== session start")
    if "--all" not in sys.argv:
        # A HANG record (2026-12-19, autotest watchdog -> dk64_crash_record_hang) is a stack too.
        with_av = [s for s in sessions if "AV thread=" in s or "HANG thread=" in s]
        sessions = with_av[-1:] if with_av else []
    if not sessions:
        print("no access violation or hang recorded")
        return 0

    frame_re = re.compile(r"DK64Recompiled\.exe\+0x([0-9A-Fa-f]+)")
    map_built = os.path.getmtime(mapf)
    for s in sessions:
        header = s.split("\n", 1)[0]
        print("=== session start" + header)
        # Names come from the CURRENT map, so they are only right for a crash of the current
        # build. On 2026-12-13 this printed confident names for a 2026-11-04 crash against a
        # 2026-12-09 map, and one named caller could be shown never to call the named callee.
        started = session_time(header)
        stale = started is not None and started < map_built - 120
        if stale and "--force" not in sys.argv:
            print("  (names omitted: this crash is from %s, older than the map built %s,"
                  " so they would be wrong; --force prints them anyway)"
                  % (time.strftime("%Y-%m-%d %H:%M", time.localtime(started)),
                     time.strftime("%Y-%m-%d %H:%M", time.localtime(map_built))))
        for line in s.split("\n")[1:]:
            line = line.rstrip("\r")
            if not line:
                continue
            m = frame_re.search(line)
            if m and (not stale or "--force" in sys.argv):
                line += "    " + resolve(rvas, names, int(m.group(1), 16))
            print(line)
    return 0


if __name__ == "__main__":
    sys.exit(main())
