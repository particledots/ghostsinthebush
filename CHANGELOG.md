# Changelog

## 0.1.0 — the whole plugin

Tested in Logic on both Macs, 25 December 2026: works (Actions run 51800440520, commit 8d47272).

- Four samplers of 64,000 cells each: REC, PLAY, HOLD, LOOP, IN (track, circle, both), PITCH, FILTER, MOD, LEVEL.
- The circle with WEAR, and GO ROUND, which keeps re-recording by itself. LENGTH, REC STARTS, EACH COPY PLAYS, TRACK MEANWHILE,
  UNDO.
- CLICKS, SPREAD, INPUT, SNAP, 28 scales in any KEY, MIX, OUTPUT, a safety limiter that is always on.
- Notes: C1 to B1 are the module's twelve buttons, C2 and up play the samplers in tune. Side chain in the instrument slot.
- Recordings are kept inside the Logic project. An offline bounce leaves them alone.
- Eight presets, level matched.
- The complete control list (54 controls) is fixed from this version: `check/golden/layout-0.1.0.txt`. A project saved by 0.1.0
  is stored in `check/golden/state-0.1.0.xml` and restored by every later version's check.
