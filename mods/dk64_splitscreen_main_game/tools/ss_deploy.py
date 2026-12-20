#!/usr/bin/env python3
"""Build, deploy and verify the splitscreen mod (and the engine when needed).

WHY THIS EXISTS
---------------
The manual loop has a specific, repeated failure mode: deploying a stale
artifact and then play-testing it. That has cost at least two full test cycles.
Two things caused it:

  * `us.toml` was edited but `N64Recomp.exe us.toml` was not re-run. CMake
    *globs* RecompiledFuncs/ (CMakeLists.txt:87) rather than generating it, so
    a us.toml edit alone silently has no effect on the build.
  * The copy to %LOCALAPPDATA% failed (commonly "Device or resource busy"
    because the game was open) and the test ran against the previous .nrm.

This script makes both impossible: it derives what needs rebuilding from file
timestamps, and it refuses to report success unless the deployed bytes actually
match what was just built.

It deliberately does NOT launch or kill the game. The user runs the tests; a
running instance is theirs to close.

USAGE
-----
    python tools/ss_deploy.py              # build what's stale, deploy, verify
    python tools/ss_deploy.py --mod-only   # skip the engine even if stale
    python tools/ss_deploy.py --keep-log   # don't clear the debug log
    python tools/ss_deploy.py --check      # report staleness, change nothing

Run from the mod directory or the repo root - it locates the repo itself.
"""

import argparse
import hashlib
import os
import shutil
import subprocess
import sys

MOD_ID = "dk64_splitscreen_main_game"
LLVM_BIN = os.path.join("portable-llvm", "LLVM-19.1.3-Windows-X64", "bin")


def find_repo():
    """Walk up until we find the repo markers, so the script works from either
    the mod directory or the root."""
    here = os.path.abspath(os.path.dirname(__file__))
    cur = here
    for _ in range(6):
        if (os.path.isfile(os.path.join(cur, "us.toml")) and
                os.path.isdir(os.path.join(cur, "RecompiledFuncs"))):
            return cur
        parent = os.path.dirname(cur)
        if parent == cur:
            break
        cur = parent
    print("could not locate the repo root (looked for us.toml + "
          "RecompiledFuncs/ above %s)" % here, file=sys.stderr)
    sys.exit(2)


def md5(path):
    h = hashlib.md5()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 16), b""):
            h.update(chunk)
    return h.hexdigest()


def newest(paths):
    best = 0.0
    for p in paths:
        if os.path.isfile(p):
            best = max(best, os.path.getmtime(p))
        elif os.path.isdir(p):
            for root, _dirs, files in os.walk(p):
                for f in files:
                    best = max(best, os.path.getmtime(os.path.join(root, f)))
    return best


def mtime(path):
    return os.path.getmtime(path) if os.path.exists(path) else 0.0


def submodule_changed_files(repo, sub):
    """The files a submodule's working tree changes against its commit: the splitscreen edits
    kept in engine-patches/*.patch. Walking the whole submodule (RmlUi included) would be slow."""
    try:
        out = subprocess.run(["git", "-C", os.path.join(repo, sub), "diff", "--name-only"],
                             capture_output=True, text=True, timeout=60).stdout
    except (OSError, subprocess.SubprocessError):
        return []
    return [os.path.join(repo, sub, line.strip()) for line in out.splitlines() if line.strip()]


def game_running():
    """True if DK64Recompiled appears to be running. Used only to refuse a
    deploy - never to terminate anything."""
    try:
        out = subprocess.run(["tasklist"], capture_output=True, text=True,
                             timeout=30).stdout
    except (OSError, subprocess.SubprocessError):
        return False
    return "DK64Recompiled" in out


def run(cmd, cwd, what):
    print("  $ %s" % (" ".join(cmd) if isinstance(cmd, list) else cmd))
    r = subprocess.run(cmd, cwd=cwd, shell=isinstance(cmd, str))
    if r.returncode != 0:
        print("FAILED: %s (exit %d)" % (what, r.returncode), file=sys.stderr)
        sys.exit(1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mod-only", action="store_true",
                    help="never rebuild the engine, even if us.toml is newer")
    ap.add_argument("--keep-log", action="store_true",
                    help="keep the existing debug log instead of clearing it")
    ap.add_argument("--check", action="store_true",
                    help="report what is stale and exit without building")
    args = ap.parse_args()

    repo = find_repo()
    moddir = os.path.join(repo, "mods", MOD_ID)
    recomp_tool = os.path.join(repo, "N64Recomp.exe")
    modtool = os.path.join(repo, "RecompModTool.exe")
    us_toml = os.path.join(repo, "us.toml")
    gen_dir = os.path.join(repo, "RecompiledFuncs")
    exe = os.path.join(repo, "build-cmake", "DK64Recompiled.exe")
    nrm_built = os.path.join(repo, "mods_out", MOD_ID + ".nrm")

    local = os.environ.get("LOCALAPPDATA")
    if not local:
        print("LOCALAPPDATA is not set - cannot find the deploy target.",
              file=sys.stderr)
        return 2
    deploy_dir = os.path.join(local, "DK64Recompiled", "mods")
    nrm_deployed = os.path.join(deploy_dir, MOD_ID + ".nrm")
    log_path = os.environ.get("DK64_INPUT_LOG") or os.path.join(
        local, "DK64Recompiled", "dk64_input_debug.log")

    # --- what is stale? -----------------------------------------------------
    # us.toml newer than the generated sources means N64Recomp must re-run;
    # this is the check whose absence has burned us before.
    need_recomp = mtime(us_toml) > newest([gen_dir])
    # include/, CMakeLists.txt and the patched RecompFrontend files build into the exe too.
    # Until 2026-12-13 only src/, patches/ and RecompiledFuncs/ were checked, so a change to a
    # header or to the submodule (autotest.h, the APP_FOLDER_PATH and dbg_flush patches) left the
    # engine reported up to date.
    engine_src = [os.path.join(repo, "src"), os.path.join(repo, "patches"),
                  os.path.join(repo, "include"), os.path.join(repo, "CMakeLists.txt"),
                  gen_dir] + submodule_changed_files(repo, "lib/RecompFrontend")
    need_engine = newest(engine_src) > mtime(exe) or need_recomp
    # A patches/ change needs TWO engine builds (CMakeLists.txt: "modifying patches requires two
    # builds to take"): the first regenerates RecompiledPatches/ (patches.c, recomp_overlays.inl)
    # part-way through, after ninja has already decided register_patches.cpp is up to date, so the
    # exe links the previous export table. Measured 2026-12-19: a new RECOMP_EXPORT was in
    # recomp_overlays.inl (14:32:57) but not in the exe linked at 14:33:04, whose
    # register_patches.cpp.obj was a day old; the mod then failed to load with "Imported function
    # not found". The second build is incremental and picks the regenerated files up.
    patches_changed = newest([os.path.join(repo, "patches")]) > mtime(exe)
    mod_src = [os.path.join(moddir, "src"), os.path.join(moddir, "mod.toml"),
               os.path.join(moddir, "mod.ld")]
    need_mod = newest(mod_src) > mtime(nrm_built)
    need_deploy = (not os.path.exists(nrm_deployed) or
                   md5(nrm_built) != md5(nrm_deployed)
                   if os.path.exists(nrm_built) else True)

    print("repo: %s" % repo)
    print()
    print("staleness:")
    print("  regenerate RecompiledFuncs : %s" % ("YES" if need_recomp else "no"))
    print("  rebuild engine exe         : %s" % ("YES" if need_engine else "no"))
    print("  rebuild mod                : %s" % ("YES" if need_mod else "no"))
    print("  redeploy .nrm              : %s" % ("YES" if need_deploy else "no"))

    if args.check:
        return 0

    if args.mod_only and (need_recomp or need_engine):
        print()
        print("NOTE: --mod-only given, but the engine is stale. The test will")
        print("      run against an engine that does NOT include your us.toml")
        print("      or patches/ changes.")
        need_recomp = need_engine = False

    # --- the game must not be running if we are replacing its files ---------
    # need_mod belongs in here: it is evaluated BEFORE the rebuild, so when only
    # the mod is stale, need_deploy is still False (the old built .nrm matches
    # the deployed one) even though the rebuild below is about to change it and
    # the copy at the end always runs. Leaving it out skipped the running-game
    # check entirely and the copy then failed with "Permission denied".
    replacing = need_engine or need_deploy or need_mod
    if replacing and game_running():
        print()
        print("DK64Recompiled is RUNNING. Close it and re-run this script.")
        print("(Not terminating it - a running instance is yours to close.)")
        return 3

    print()
    # A RECOMP_PATCH must reproduce its vanilla body exactly, and one of the patched functions
    # runs for every actor every frame - a dropped statement there breaks the whole game with no
    # diagnostic. Verify before building rather than after play-testing. This runs for an ENGINE
    # rebuild as well as a mod one: most registered patches live in patches/*.c, which build into
    # the engine. Until 2026-11-28 it ran only when the mod was stale, so an engine-only rebuild
    # (a patches_ui.c change on its own) skipped the check without saying so.
    if need_engine or need_mod:
        print("verifying patched function bodies against the decomp ...")
        verifier = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                "ss_verify_patch.py")
        r = subprocess.run([sys.executable, verifier], cwd=repo)
        if r.returncode != 0:
            print("PATCH VERIFICATION FAILED - refusing to build.",
                  file=sys.stderr)
            print("Fix the mismatch above, or wrap added code in "
                  "/* SS-INSTR BEGIN */ ... /* SS-INSTR END */.", file=sys.stderr)
            return 1
        print()

    if need_recomp:
        print("regenerating RecompiledFuncs from us.toml ...")
        run([recomp_tool, "us.toml"], repo, "N64Recomp")

    if need_engine:
        print("building the engine (needs the MSVC environment) ...")
        bat = os.path.join(repo, "build_game.bat")
        if not os.path.isfile(bat):
            print("build_game.bat is missing - it wraps vcvarsall, without "
                  "which every unit fails on 'stdlib.h' not found.",
                  file=sys.stderr)
            return 1
        if patches_changed:
            # The first pass may also FAIL to link, on `undefined symbol: <static_fn>_<old
            # address>` (CLAUDE.md; again 2026-12-19, five symbols after functions moved in
            # patches_ui.c): same cause, an object compiled against the previous RecompiledPatches.
            # So the first pass is allowed to fail; the second decides.
            print("  $ %s   (first pass: regenerates RecompiledPatches/, may fail to link)" % bat)
            r = subprocess.run([bat], cwd=repo)
            print("first pass exit %d; building the engine again (patches/ changed) ..." % r.returncode)
            run([bat], repo, "engine build, second pass")
        else:
            run([bat], repo, "engine build")

    if need_mod:
        # (Patch verification already ran above, before any build.)
        print("building the mod ...")
        cc = os.path.join(repo, LLVM_BIN, "clang.exe")
        ld = os.path.join(repo, LLVM_BIN, "ld.lld.exe")
        for tool in (cc, ld):
            if not os.path.isfile(tool):
                print("missing toolchain: %s" % tool, file=sys.stderr)
                return 1
        run(["make", "CC=" + cc, "LD=" + ld], moddir, "mod build")
        print("packaging the mod ...")
        run([modtool, os.path.join("mods", MOD_ID, "mod.toml"), "mods_out"],
            repo, "RecompModTool")

    # --- deploy, then PROVE it landed --------------------------------------
    if not os.path.isfile(nrm_built):
        print("no built .nrm at %s" % nrm_built, file=sys.stderr)
        return 1

    os.makedirs(deploy_dir, exist_ok=True)
    print()
    print("deploying ...")
    try:
        shutil.copy2(nrm_built, nrm_deployed)
    except OSError as e:
        print("copy FAILED: %s" % e, file=sys.stderr)
        print("If this says the file is busy, the game still has it open.",
              file=sys.stderr)
        return 1

    built, deployed = md5(nrm_built), md5(nrm_deployed)
    print("  built    %s  %s" % (built, nrm_built))
    print("  deployed %s  %s" % (deployed, nrm_deployed))
    if built != deployed:
        print("CHECKSUM MISMATCH - do NOT play-test this.", file=sys.stderr)
        return 1
    print("  checksums match.")

    if not args.keep_log:
        try:
            if os.path.exists(log_path):
                os.remove(log_path)
            print("  cleared %s" % log_path)
        except OSError as e:
            print("  could not clear the log (%s) - old records will be mixed "
                  "into the next capture." % e)

    print()
    print("=" * 68)
    print("READY TO TEST")
    print("=" * 68)
    if need_engine:
        print("The ENGINE changed as well as the mod, so restart the game")
        print("even if you had it open earlier.")
    print("After the play-test, read the result with:")
    print("  python %s report"
          % os.path.join("mods", MOD_ID, "tools", "ss_logcheck.py"))
    print("and, if you have a single-player baseline captured:")
    print("  python %s diff <baseline.json>"
          % os.path.join("mods", MOD_ID, "tools", "ss_logcheck.py"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
