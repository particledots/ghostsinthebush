# Ghost Bush

An original AU effect (also built as VST3) for Logic Pro: four lo-fi samplers in a circle. Each one records what the one
before it plays, so a sound that goes round and round wears down a little more on every trip. Inspired by the Djupviks
Elektronik DE-8 "Beneath the Bush of Ghosts", a module built on the ISD1820 answering-machine chip. It is not a copy,
contains nothing of the maker's, and is not affiliated with Djupviks Elektronik. The build guide and the chip's datasheets
were used only to understand how the module behaves.

In Logic: **Audio FX > Audio Units > particledots > Ghost Bush** (mono, stereo or mono-to-stereo). To play it from notes: a
Software Instrument track, instrument slot, **AU MIDI-controlled Effects > particledots > Ghost Bush** (see Notes).

Status: **0.1.0, finished. Tested in Logic on both Macs on 25 December 2026: works.**

## First sound

1. Put Ghost Bush on a track with something to play and press Play in Logic.
2. Press **GO ROUND**. From the next bar sampler 1 records two bars. Then the track steps aside and you hear the copy, then
   the copy of the copy, and so on, wearing down by itself.
3. Turn **WEAR** for more or less loss. Press **GO ROUND** again: the newest copy goes on as a loop.
4. **UNDO** brings back what was there before.

## The controls

Each of the four samplers has the same controls.

| Control | What it does |
|---|---|
| **REC** | Press to start, press again to stop. It stops by itself when LENGTH is reached or the memory is full. With LOOP on the recording plays at once. The lamp blinks while it waits for the bar; another press calls it off. REC wins over PLAY and HOLD, as on the chip. |
| **PLAY** | From the beginning to the end (round and round with LOOP on). |
| **HOLD** | From the beginning, only while held. A tap on HOLD stops a loop. |
| **LOOP** | Round and round. Off: a loop that plays runs to its end and stops. |
| **IN** | What it records: **TRACK**, **CIRCLE** (the sampler before it; sampler 4 for sampler 1), or **BOTH**. |
| **PITCH** | The chip's clock, for recording as well as playing, -12 to +12 semitones. The memory always has 64,000 cells: in the middle that is 8 seconds with sound up to 3.4 kHz, at -12 it is 16 seconds up to 1.7 kHz, at +12 it is 4 seconds up to 6.8 kHz. Moved after recording, speed and pitch change together. |
| **FILTER** | Left of the middle low-pass (down to 170 Hz), right of it high-pass (up to 1.5 kHz). It is in what the next sampler records too. |
| **MOD** | How far the partner's sound bends this sampler's clock, while recording too. 1 and 2 are partners, 3 and 4 are partners. |
| **LEVEL** | Only what is heard. What the next sampler records and what bends the partner stay the same. |

| THE CIRCLE | What it does |
|---|---|
| **WEAR** | How much every copy loses: top and bottom, more noise and distortion, a slight wobble, short weak places where cells have given up. At 0% next to nothing is lost. |
| **GO ROUND** | Hands-off: 1 records the track for one LENGTH, 2 records 1, 3 records 2, 4 records 3, 1 records 4 ... Only the newest finished copy is heard. Samplers with IN at BOTH add the track to every copy. While it is on it runs the samplers: REC, PLAY, HOLD and keys do nothing. Every time Logic starts with GO ROUND on it begins again with the track. |
| **LENGTH** | Until full, 1 or 2 beats, 1, 2 or 4 bars. If that does not fit the memory: half of it, and half again, so loops stay in time. GO ROUND uses one length that fits all four. |
| **REC STARTS** | At once, on the next beat, on the next bar. For REC and for GO ROUND. |
| **EACH COPY PLAYS** | How often a copy is heard before the next one is made (it is recorded the last time round). |
| **TRACK MEANWHILE** | While copies are heard the track steps aside, or plays on. |
| **UNDO** | One step, all four samplers: back to before the last REC press or GO ROUND. It ends GO ROUND. Pressed again: forward. |

| CHIPS, MIX | What it does |
|---|---|
| **CLICKS** | At the end of a loop the chip switches off and on again: a short gap (inside the loop's length, so it stays in time) and a pop. Also a pop when a sampler starts or is cut short. Heard, but not passed on to the next sampler. |
| **SPREAD** | Places the samplers: 1 left, 2 right, 3 and 4 half as far. Nothing in mono. |
| **INPUT** | How loud the samplers record: silent to +12 dB. The track itself is not changed. |
| **SNAP, SCALE, KEY** | See Scales. |
| **MIX** | Track only, both (middle), samplers only. |
| **OUTPUT** | Silent to +6 dB. After it a safety limiter at full scale that cannot be switched off. |
| **KEYS PLAY, HELD / FULL, ROOT NOTE** | See Notes. |

Double-click a knob to return it to its default; hold Shift while dragging for finer moves. **Zoom** is 75 to 200% and is
saved with the project.

**Logic's Stop and Play**: everything stops with Logic. A sampler that was set going (by REC, PLAY or GO ROUND) starts from its
beginning when Logic plays, while its LOOP is on, until it is stopped with HOLD. A recording that runs when Logic stops is kept.
A sampler chosen in KEYS PLAY waits for its keys instead.

**On the panel**: the picture of what each sampler holds, the blue line where it plays or records, and "trip 2" for how often
the sound has been round. The gold lines show only connections that are in use; the others are dimmed.

## Scales

SNAP, SCALE and KEY act on the shift that is heard: PITCH now against PITCH when the recording was made.

- **SNAP**: Off, Semitones, Steps (octaves and fifths).
- **SCALE**: Off or one of 28 scales, in **KEY**. The recording is taken to be in ROOT NOTE; the shift lands only where root
  note + shift is in the scale. No shift and whole octaves are always allowed, so an unshifted recording is never moved. With
  a scale on and SNAP off PITCH still moves in whole notes; with SNAP on Steps both rules hold.
- A note from the keyboard is never moved itself: it is the base, and PITCH shifts from it in the scale. MOD bends on top and
  is not snapped. The number under PITCH shows where the shift has landed.

## Notes

**Logic sends no notes to an Audio FX slot.** Make a Software Instrument track, put Ghost Bush in its instrument slot, and
choose the track to record from in the **Side Chain** menu at the top right of its window.

| Notes (C3 = middle C) | What they do |
|---|---|
| C1, C#1, D1, D#1 | PLAY 1 to 4 |
| E1, F1, F#1, G1 | HOLD 1 to 4 |
| G#1, A1, A#1, B1 | REC 1 to 4 |
| C2 and up | play the samplers chosen in **KEYS PLAY** (one, all four, or in turn) at the note's pitch, against **ROOT NOTE** |

**HELD**: while the key is down. **FULL**: to the end, with LOOP on round and round until HOLD is tapped. One sampler plays one
note at a time; In turn gives chords of up to four. Notes too high or low for the chip (two octaves from its middle clock) are
played in another octave. Velocity, pitch bend and pedals are not used.

## Presets

They set LOOP, IN, PITCH, FILTER, MOD, LEVEL, WEAR, LENGTH, REC STARTS, EACH COPY PLAYS, TRACK MEANWHILE, CLICKS, SPREAD, KEYS
PLAY and HELD / FULL. They never touch a recording, REC, GO ROUND, INPUT, MIX, OUTPUT, SNAP, SCALE, KEY or ROOT NOTE. All are
within 1.5 dB of Init.

| Preset | What it is for |
|---|---|
| **Init** | The settings of a fresh plugin. |
| **Wearing Down** | GO ROUND: gone after a few trips, moving from side to side. |
| **Slow Fade** | GO ROUND: 4 bars, each copy twice, little wear. |
| **Falling Apart** | GO ROUND: 1 bar, heavy wear, loud clicks, a little bending. |
| **Answering Machine** | Messages by hand: each sampler records the track at once until full and plays it once, thin and dull. |
| **Four Ghosts** | Four pitches: recordings made at PITCH 0 become a chord. Press PLAY on each. |
| **Quarrel** | Both pairs bend each other. |
| **Haunted Keys** | Chords from your recordings while keys are held. |

## Recordings, bounces

- Recordings are kept inside the Logic project itself (about 0.7 MB when all four are full). No files, no folder.
- An offline bounce leaves the recordings as they were before it, and the same settings on the same sound and notes give the
  same bounce, to the last bit. All chance (noise, weak places) is repeatable.
- UNDO's step is not saved with the project.

## The module and this version

| Module | Ghost Bush |
|---|---|
| Input jack, fed by the previous output when nothing is plugged in | IN |
| Pitch | PITCH |
| CV knob, fed by the partner channel when nothing is plugged in | MOD |
| CV jack | Logic automation, notes |
| Filter, Loop switch | FILTER, LOOP |
| Record, full play, momentary play: a button and a trigger jack each | REC, PLAY, HOLD; automation; notes C1 to B1 |
| Single outputs | LEVEL |
| Mix output (dry inputs plus samplers) | MIX in the middle |

**Confirmed**: the controls and jacks (panel photo in the build guide; the parts list has 25 jacks = 4 x 6 + Mix, so each
sampler has three trigger jacks); the circle 1-2-3-4-1; the pairs 1-2 and 3-4; the mix output (build guide). REC wins over
playing, PLAY runs to the end mark, HOLD plays while held, sound kept as analogue levels, 84 ms power-down time (datasheet of
the sister chips ISD1806 and ISD1810). Speed, length and tone tied together, 8 s / 8 kHz / 3.4 kHz to 20 s / 3.2 kHz / 1.3 kHz
(Joy-IT's ISD1820 sheet). Pops at the start and end of loops (an owner on the lines forum, seen only as a search result).

**This version's own choices, not the module's**: PITCH's range (its upper half runs faster than the ISD1820 table goes); the
filter's slope and range; how strongly the pairs bend each other; the length of the loop gap; pops not passed on to the next
sampler; everything WEAR does; the levellers and limiters; REC as press / press again; mono samplers with SPREAD; BOTH; GO ROUND
and its settings; LENGTH in bars; SNAP, SCALE, KEY; UNDO; INPUT, MIX, OUTPUT; the notes. Decided while building: a tap on HOLD
stops a loop; samplers chosen in KEYS PLAY wait for a key; a recording shorter than 10 ms is taken for a slip and dropped; GO
ROUND switched off drops the copy being made and keeps the newest finished one; a sampler's first round straight after recording
has no pop.

**Could not be read**: the maker's video, the forum threads, a schematic (none found).

## How it is built and checked

Every push runs the **Build Ghost Bush** workflow (GitHub Actions). Nothing is compiled on a Mac at home. Any failure makes the
build red, and then there is no package.

1. **Engine test** (Linux; macOS on Apple Silicon and Intel): it sounds like the samples approved on 25 December 2026 (the
   simulation they were made with runs beside it: `engine/tests/approved`; measured difference in GO ROUND -148 dB); REC, LENGTH and
   GO ROUND on the sample at any block size and tempo, loops still in time a minute later; WEAR grows evenly, 20 trips at random
   settings neither die nor blow up; nothing above full scale; no clicks from any moved control; bounces identical; 44.1 to
   192 kHz; all 28 scales in 12 keys against a separate search; buttons, notes, UNDO, saving; random use of everything; memory
   and thread checkers.
2. **CPU**: the build fails above 6% of one core with all four samplers recording or playing, filtering and bending, every knob
   moving. Measured: 1.8% (GitHub's Linux).
3. **Plugin-layer check** (`GhostBushCheck`): the control list against `check/golden/layout-0.1.0.txt`, saved projects with
   their recordings, presets and their levels, the first-load run, notes, side chain, mono / mono to stereo / stereo, bounces,
   the panel (every text fits at every zoom, every control works, drawing cost, and the picture beside the approved one in
   `check/approved`). It uploads **panel-pictures**.
4. **macOS build**: AU and VST3, universal, ad-hoc signed, Apple's **auval** and **pluginval** (strictness 5), then the package
   with the shared installer and INSTALL.txt, also as a private draft release.

## Reused code (all from particledots repos, none of them changed)

- **KIOKUITO**: repo layout, workflow, check program, panel controls and drawing method, reading Logic's position, the side
  chain standing in for a silent track, notes, the preset menu, the installer. `Style.h` (first from **Anamnesis** 0.3.1) is
  unchanged except for its name, the panel's height and the title.
- **COMPLICATOR**: `Scales.h` and the rules of `Pitch.h`.
- **New**: the chip, WEAR, the circle, GO ROUND, UNDO for four samplers, recordings inside the project, the pictures of the sound.

## Folders

| Folder | What it is |
|---|---|
| `engine/` | The sound. Plain C++, no plugin code. |
| `plugin/` | The plugin wrapper: what Logic sees, the list of controls (`Parameters`), and the panel. |
| `check/` | `GhostBushCheck`, its stored references (`golden/`) and the approved pictures (`approved/`). |
| `tools/install/` | The same installer as the other particledots plugins (unchanged). |
| `.github/workflows/` | The automatic build. |

## Notes on the plugin

- Universal binary (Apple Silicon and Intel), macOS 11 or newer, signed ad-hoc. Test machines: M4 Mac mini (macOS Tahoe,
  Logic Pro 11.2.2) and an Intel Mac (macOS 12.7.8, Logic Pro 10.7.8).
- Fixed identifiers (never to be changed): name Ghost Bush, bundle id `com.particledots.ghostbush`, manufacturer code `Pdot`,
  plugin code `Gbsh`, AU type `aumf`. Internal name `GhostBush`.
- The 54 controls are fixed from 0.1.0; new ones can only be added at the end.

## Later (ideas, not built unless asked)

- Separate outputs (Logic could offer them only in the instrument slot).
- Hearing all four copies at once in GO ROUND.
- Stereo samplers.
- A pitch shift on every trip.
- WAV export and import.
- GO ROUND taking a fresh recording every so many trips.

## Test results

### 0.1.0 (the whole plugin, the only milestone), 25 December 2026: works

Tested by Bryn in Logic on both Macs: "on both macs. everything works". The build tested is Actions run 51800440520 (commit
8d47272), built on one of GitHub's Apple Silicon Macs; the automatic tests on macOS covered both halves.

The test, the same on both Macs: GO ROUND on a loop for about a minute; WEAR, FILTER and SPREAD turned while it runs; GO ROUND
off, UNDO and UNDO again; PITCH and MOD on the sampler that plays; the project saved, closed and opened again; the same 8 bars
bounced offline twice; in the instrument slot with a side chain, a chord held with the preset Haunted Keys.
