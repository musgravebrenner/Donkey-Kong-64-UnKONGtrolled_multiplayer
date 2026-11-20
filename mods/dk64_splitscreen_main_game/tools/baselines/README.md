# Single-player baselines

Captured reference profiles of how the game behaves in **single player**, used as the regression
target for multiplayer runs. See `docs/splitscreen/DEBUGGING_PLAYBOOK.md` § Establishing the
single-player baseline.

Capture:

    python ../ss_logcheck.py baseline -o japes.json

Compare a later multiplayer play-test against it:

    python ../ss_logcheck.py diff tools/baselines/japes.json

Keep one file per area (`japes.json`, `isles.json`, ...) rather than a single global baseline.
The diff reports anything the baseline could do that a player in the multiplayer run could not,
and a broader baseline produces more false "missing capability" noise — a control_state that only
exists on a map the multiplayer run never visited is not a regression.

These are small JSON files and are worth committing: they are the accumulated definition of
"working", and re-capturing one requires a play-test.
