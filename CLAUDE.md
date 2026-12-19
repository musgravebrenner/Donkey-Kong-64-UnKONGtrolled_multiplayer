# DK64 Recompiled — Splitscreen Multiplayer Fork

This is a fork of Donkey Kong 64 Recompiled that adds **local splitscreen multiplayer to Adventure
Mode** (the main campaign), scaling with the number of unlocked Kongs: 1 Kong → single player, 2 →
2P, up to 4P. Engine-level native changes are authorised.

The deliverable is a downloadable `.nrm` mod plus the engine changes it depends on.

---

## Hard rules — these override default behaviour

1. **Launch the game only through `tools/ss_autotest.py`, and never kill an instance you did not
   start.** The user authorised agent-run automated play-tests on 2026-12-13. The runner refuses
   if the game is already running (that instance is the user's), keeps saves, config and mods in
   a throwaway `autotest_runs/<run>/home`, and the game ends itself. Ask the user to play only for
   what a scenario cannot judge: feel, and anything visual. The old "renderer init `0xC0000409`"
   death was never environmental: those launches ran from `build-cmake/`, which has no `assets/`
   folder, and `abort()` exits with `0xC0000409`. From the repo root it boots fine.
2. **Before replacing `build-cmake/DK64Recompiled.exe` or the deployed `.nrm`, check whether the
   game is running and ask the user to close it.** `tools/ss_deploy.py` does this for you and
   refuses rather than terminating anything.
3. **Read results from the log file, not from screenshots.** Ask for a screenshot only when the
   problem is genuinely visual (a rendering artefact) and the log cannot show it.
4. **Never conclude anything from a probe's silence until you have proved the probe fires.** Three
   separate probes have produced wrong conclusions this way. The telemetry heartbeat exists
   specifically so that silence is unambiguous — `ss_logcheck.py check` reports `NO DATA` rather
   than letting you infer.
5. **Verify the deployed artefact matches what you built** before asking for a test. A stale deploy
   has cost a full cycle. `ss_deploy.py` enforces this with an md5 comparison.
6. **Kong Battle / Monkey Smash is the working baseline — instrument both modes.** Gate probes on
   `cc_number_of_players >= 2`, never on "are we in Adventure": gating on the latter instruments
   only the broken case and makes the comparison impossible. That mistake has been made four times
   here. `ss_logcheck.py compare` prints the contrast and names the stage where Adventure diverges.
7. **A `RECOMP_PATCH` must reproduce its vanilla body exactly.** Wrap added code in
   `/* SS-INSTR BEGIN */ ... /* SS-INSTR END */` and run `tools/ss_verify_patch.py`; `ss_deploy.py`
   runs it automatically and refuses to build on a mismatch.

---

## The test cycle

**Automated first.** If a scenario can check the change, run it yourself. It builds whatever is
stale, plays the situation with virtual controllers, and prints PASS/FAIL with the evidence (about
45 s per run). Write a scenario for the change if none covers it.
[docs/splitscreen/AUTOTEST.md](docs/splitscreen/AUTOTEST.md) describes how.

```bash
python mods/dk64_splitscreen_main_game/tools/ss_autotest.py --list
python mods/dk64_splitscreen_main_game/tools/ss_autotest.py coop_smoke --players 2
```

Exit codes: `0` PASS, `1` FAIL, `2` no verdict (crash, hang, timeout, never started). Only a PASS
from a run whose calibration checks also passed means anything.

**Manual, for what a scenario cannot judge:**

```bash
# 1. build exactly what is stale, deploy, verify checksums, clear the log
python mods/dk64_splitscreen_main_game/tools/ss_deploy.py

# 2. the USER plays. Ask them to exercise the specific thing you changed.

# 3. read the verdict — not the raw log
python mods/dk64_splitscreen_main_game/tools/ss_logcheck.py report

# 3b. contrast the broken mode against the working one
python mods/dk64_splitscreen_main_game/tools/ss_logcheck.py compare

# 4. is it still behaving like single player?
python mods/dk64_splitscreen_main_game/tools/ss_logcheck.py diff \
    mods/dk64_splitscreen_main_game/tools/baselines/singleplayer.json
```

`ss_deploy.py --check` reports staleness without building.

**If the game crashed:** `python mods/dk64_splitscreen_main_game/tools/ss_crash.py [crash-log]` (an
autotest run keeps its own crash log in its run folder). It omits names for a crash older than the
current map, because they would be wrong. The engine's crash
recorder (`dk64_crash_veh`, `src/main/main.cpp`) appends the fault and call stack to
`%LOCALAPPDATA%\DK64Recompiled\dk64_crash.log`, and this names the frames, recompiled N64
functions included, through `build-cmake/DK64Recompiled.map`. Windows Error Reporting alone only
names the DLL.

After a change that moves functions inside `patches/`, the first engine build can fail to link with
`undefined symbol: <static_fn>_<old address>`: one object still refers to a static helper at its
previous address. Re-running `ss_deploy.py` once has cleared it every time so far (2026-11-01, twice). Exit codes from `ss_logcheck.py` are
`0` pass, `1` checks failed, `2` no usable data.

Runtime diagnostics land in `%LOCALAPPDATA%\DK64Recompiled\dk64_input_debug.log` (override with
`DK64_INPUT_LOG`). Shell redirection does **not** work — `--show-console` reopens stdout to
`CONOUT$`.

---

## Documentation map

| Read this | When |
|---|---|
| [docs/splitscreen/ARCHITECTURE.md](docs/splitscreen/ARCHITECTURE.md) | Understanding *why* a bug exists. The shared-state map, and the subsystem status table. |
| [docs/splitscreen/DEBUGGING_PLAYBOOK.md](docs/splitscreen/DEBUGGING_PLAYBOOK.md) | A symptom needs diagnosing. Symptom → likely cause, plus the investigation rules. |
| [docs/splitscreen/TELEMETRY.md](docs/splitscreen/TELEMETRY.md) | Adding or reading instrumentation. Record format, invariants, verbosity. |
| [docs/splitscreen/AUTOTEST.md](docs/splitscreen/AUTOTEST.md) | Running or writing an automated play-test scenario. |
| [README.md](README.md) § Local Splitscreen Multiplayer | The user-facing account of every base-engine change and why it was unavoidable. |

---

## Patching constraints

**`RECOMP_HOOK` / `RECOMP_HOOK_RETURN` never work here.** They need mod-load-time live
recompilation, which fails *silently* — the mod just refuses to load, and the live recompiler's
error output is discarded in `lib/N64ModernRuntime/librecomp/src/mods.cpp`. Do not reach for them.

**`RECOMP_PATCH`** (whole-function replacement) works, but only for small *matched* functions, since
the body must be reproduced by hand from the decomp. Measured calibration, sizes from
`DK64Syms/dump.toml`:

| Size | Result |
|---|---|
| 27 instr (`spawnActor`) | works |
| 33 instr | works |
| 65 instr | works |
| 233 instr | judged too risky |
| 418 instr | **crashed** |

**For unmatched or oversized targets, use a `us.toml` `[[patches.hook]]`.** Its `text` is arbitrary
C injected into the recompiled body at `before_vram`, with `ctx` and `rdram` in scope — it can
declare locals, loop, and call `extern "C"` host functions. That makes it viable at any size and the
only option when the value you need to correct is a register live at one instruction. Address
globals with a **sign-extended** literal: `MEM_W(0x0, (int32_t)0x807FC924)`. `MEM_B`/`MEM_BU`/`MEM_H`
apply the endian XOR for you.

**A `us.toml` edit does nothing until `N64Recomp.exe us.toml` is re-run** — CMake *globs*
`RecompiledFuncs/` (`CMakeLists.txt:87`) rather than generating it. The engine build also needs the
MSVC environment or every unit fails on `'stdlib.h' file not found`; `build_game.bat` wraps that.
`ss_deploy.py` handles both.

---

## Where ground truth lives

- **`RecompiledFuncs/*.c`** — the actual recompiled output. **Authoritative** whenever the decomp C
  is unmatched (`#pragma GLOBAL_ASM`, or sitting inside a `/* */` block) or looks wrong. Several
  root causes were only visible here.
- **`lib/dk64_decomp/`** — the decomp. Matched C is readable and reliable; commented-out C next to a
  `GLOBAL_ASM` pragma is *usually* accurate and is excellent for finding logic, but must be
  cross-checked against `RecompiledFuncs/` before you depend on an offset or a register.
- **`DK64Syms/dump.toml`** (functions, with sizes) and **`data_dump.toml`** (data symbols).
- **`patches/`** — base-game patches, build-validated by `strict_patch_mode`, so a wrong symbol is a
  compile error rather than silent runtime corruption. The safest place for a large change.

Confirm any address or offset against generated code that uses the same symbol, rather than
trusting a symbol dump alone.

---

## Writing code here

Match the surrounding style: these files carry unusually dense explanatory comments, and that is
deliberate — the reasoning behind a fix is the expensive part, and a comment that records *why*
(including what was tried and rejected) is what stops the next session re-deriving it. Keep that up.

When a fix rests on a measurement, record the measurement next to the code, not just the conclusion.

Mod-side C is MIPS, `-nostdinc`, no stdlib. Avoid `%f` in `recomp_printf`; log floats as truncated
integers. Anything callable from the game thread must be stack-trivial — that thread's stack is
sized from the original N64 `osCreateThread` call, and real stdio there trips
`STATUS_STACK_BUFFER_OVERRUN` during boot.
