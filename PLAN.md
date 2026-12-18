# UnzTable: Project Plan

A macOS VST3 MIDI generator for Ableton Live 12. It plays an endless, always-changing stream of
notes from a **mood**: a pool of rhythmic values and a pool of notes, each with its own chance,
plus double hits, velocity, timing and length variation. A memory section can freeze the stream
into a loop and blend between the loop and the live stream. Any number of fresh variations of the
mood can be dragged out as MIDI clips.

The behaviour is modelled on **TATAT** by K-Devices (an "OOG" MIDI tool, VST3/AU/AAX and
Max for Live). UnzTable is a **clean-room, original plugin**: it reproduces published behaviour
only, from the product page's parameter list. The name, UI, artwork, presets and manual text are
our own. "TATAT" and "K-Devices" do not appear in the product name, the bundle ID or the UI. The
manufacturer string is Alistair Rutherford. *UnzTable* is a working name (open question 1).

**Sources (2026-12-17):** the TATAT product page (VST3/AU/AAX) and the Max for Live product
page, which lists the parameters by section. The linked manual (`midi_tools.pdf`) was not
readable, so where the page gives no ranges or curves, this plan defines them (§4) and versions
them.

---

## 1. Goals

| # | Requirement | Acceptance criterion |
|---|-------------|----------------------|
| G1 | Loads in Live 12 as a VST3 and sends MIDI to an instrument on another track | `pluginval` strictness 10 passes. An instrument with *MIDI From: UnzTable* plays and records the stream, sample-accurately. |
| G2 | **Time pool:** up to 8 rhythmic values (n/d of a whole note, tuplets included), each with a chance | Over 100,000 events the share of each value matches its weight (chi-square, p > 0.01). A zero-weight value never occurs. |
| G3 | **Ratio** scales every rhythmic value together | Ratio 2 doubles every gap; Ratio 0.5 halves it. Ratio changes are smooth while playing (no lost or doubled event). |
| G4 | **Note pool:** up to 16 notes, each with a chance; **Keys Input** sets the pool from up to 4 held notes | Weighted pitch shares as G2. With Keys on, only the held notes (or the last held set, if latched) play. |
| G5 | **Double hits (bichords)** with chance, two intervals and a choice between them | Bichord rate and interval split match their settings within tolerance; out-of-range second notes are dropped, not wrapped. |
| G6 | **Process:** velocity base and variation, Less (mute chance), Delay (fixed or random, dry note kept or muted), Length (fixed or random) | Each parameter's statistical and bounds tests in §8 pass. |
| G7 | **Memory:** a buffer of 1–16 bars. Liv-Mem 0% records and plays live; above 0% the buffer freezes and Liv-Mem is the chance of buffer over live; 100% loops the buffer exactly | At 100% two consecutive buffer cycles are identical note for note. At 50% about half the onsets come from each source. |
| G8 | **Export:** drag a handle to get a new N-bar variation of the current mood as a `.mid` | Each drag gives a different clip (new seed) that obeys the mood. Dropped on a Live clip slot or the Arrangement it makes a clip. |
| G9 | **Thru** and **Play** toggles | Thru passes incoming notes to the output alongside the stream; Play off stops the stream and releases every sounding note. |
| G10 | Deterministic | Same seed + same parameters + same host timeline = same output, at any buffer size from 32 to 2048. |
| G11 | Saves and recalls everything with the set | Parameters, note pool, memory buffer contents and seed survive save, reopen and track duplicate. |
| G12 | Real-time safe and never leaves stuck notes | No allocation, locks or I/O on the audio thread (malloc-hook test). Every note-on gets its note-off across stop, loop, bypass, Play off, pool change and plugin removal (fuzz test). |

**Out of scope for v1:** Windows, AU, AAX, MPE/multi-channel output, CC or modulation output, a
built-in sound (open question 2), and writing clips into Live directly (Phase 9 candidate).

---

## 2. Ableton constraints that shape the design

From ChordChimp, DrumChimp and NoteCap:

1. **VST3, loaded as an instrument that produces MIDI.** Live has no slot for third-party MIDI
   effects, and routes a plug-in's MIDI output (*MIDI From → track → plug-in*) only for VST.
   Same `.jucer` characteristics as ChordChimp: `pluginIsSynth, pluginWantsMidiIn,
   pluginProducesMidiOut`; formats VST3 + Standalone.
2. **The stream plays on another track.** Put UnzTable on a MIDI track; set an instrument
   track's input to *MIDI From: UnzTable track → UnzTable*, monitor In. Recording happens on that
   instrument track.
3. **Keys Input comes from UnzTable's own track input.** A MIDI clip on its track, or a keyboard
   with the track armed/monitored, sets the pool. Only one MIDI input reaches a track's devices.
4. **Drag-out works.** Live accepts a `.mid` dragged from a plug-in window onto a clip slot or
   the Arrangement (ChordChimp Phase 6). Live sizes the clip to the last note-off, so the export
   writes an end-of-track at the bar length.
5. **Live keeps a plug-in's parameter list in the set.** Adding a parameter later doesn't show
   up in old instances. Freeze the parameter list in Phase 4 and only append after that.
6. **No CoreMIDI virtual port** (NoteCap, 2026-10-21: late by a buffer and leaks into *All Ins*).
7. **Live's device panel shows a plug-in's parameters only up to 64** (Live manual, "Plug-Ins in
   the Device View"). UnzTable has 76, so its panel opens empty: the user adds the ones to
   automate with the device's *Configure* button, or uses UnzTable's own window (Phase 5). Live's
   API (and so the MCP bridge) still sees and sets all 76. Live shows a parameter as "<text>
   <label>", so the texts carry the units and no parameter has a label. Found in Phase 4.
8. **Live keeps a loaded plug-in binary until it quits.** After reinstalling UnzTable, restart
   Live: a new instance in the same session runs the old code (Phase 4: Live had the Phase 0
   binary mapped, and the stream stayed silent).

---

## 3. Functional design

### 3.1 The stream

The stream is a sequence of **onsets** on its own timeline, measured in beats.

At each onset the generator:

1. **Time:** picks a rhythmic value *r* from the Time pool by weight. The gap to the next onset
   is `4 · num/den · Ratio` beats.
2. **Pitch:** picks a note from the active pool by weight (the Notes pool, or the Keys pool).
3. **Bichord:** with *Bichords Chance*, adds a second note at interval A or B (*Selection* is
   the chance of B).
4. **Process:** draws velocity, delay and length (§3.3).
5. Writes the event into the **memory** buffer if recording (§3.4).
6. Decides **live vs buffer** and applies **Less** at the output (§3.4).

**Host sync.** The stream runs while the host transport plays. On start it anchors to the bar
line at or before the start position, so with Ratio 1 and grid values it lines up with Live's
grid. A loop or jump (a ppq discontinuity beyond half a block) re-anchors at the new position and
releases sounding notes. Ratio is free (0.25–4, log scale), so non-unit ratios drift against the
grid by design: that is the accelerando/ritardando feel. *Re-sync* (v1.1, §10 question 3) brings
it back every N bars: a gap that would end within 1/64 beat of the next N-bar downbeat, or cross
it, is made to end on it. The draws are the same as without it. A Ratio change or Re-sync turned on
in mid-gap re-checks the pending onset against the next downbeat.

**No transport (v1.1).** When the host gives no position at all (the Standalone app), the stream
runs on an internal clock: 4/4 at the tempo in the top bar (40–240 bpm, 120 by default, saved in
the state), from bar 1 whenever Play turns on. In a plug-in host this never happens.

**Randomness.** One `Pcg32` per stream, seeded from the stored seed. Each draw site has its own
sub-stream (time, pitch, bichord, velocity, delay, length, less, liv-mem), so changing one
parameter doesn't reshuffle every other decision. *Reseed* is a button (not automatable).

### 3.2 Pools

**Time pool:** 8 slots. Each slot has a numerator (1–16), a denominator (1, 2, 3, 4, 5, 6, 7, 8,
12, 16, 24, 32) and a weight (0–100%). Default mood: 1/16 (100), 1/8 (60), 3/16 (30), 1/12 (20),
1/4 (15), rest 0. Minimum gap is clamped to 1/64 of a beat to keep density bounded.

**Notes pool:** 16 slots, each a MIDI note (or Off) and a weight. *Fill from scale* sets the
slots from a root, scale and octave range (UI helper, not a parameter); *Clear* empties them.
Default mood: C minor pentatonic over two octaves from C3.

**Keys Input:** when on, the pool is the held incoming notes (up to 4; newest replaces oldest).
Each takes the weight of Notes slot 1–4 in held order. *Latch* (default on) keeps the last held
set after release; with Latch off, an empty pool is silence (open question 4).

### 3.3 Process

| Parameter | Range | Behaviour |
|---|---|---|
| Velocity | 1–127 | Base velocity |
| Velocity Variation Mode | Add / Subtract / Both | Direction of the variation |
| Velocity Variation | 0–127 | Uniform random amount in that direction; result clamped 1–127 |
| Less | 0–100% | Chance an onset is muted (both notes of a bichord together) |
| Delay | 0–100% of the gap | Pushes the note later |
| Delay Random | Off / On | On: the delay is uniform in 0..Delay |
| Delay Dry | Mute / Play | Play also sounds the undelayed note (a flam/double) |
| Length | 1–100% of the gap | Note length; floored at 5 ms |
| Length Random | Off / On | On: the length is uniform in 1%..Length |

Same-pitch overlap: a new note-on for a pitch already sounding sends that pitch's note-off first,
at the same sample, so receiving instruments never see two ons in a row.

### 3.4 Memory

- **Buffer Length:** 1, 2, 4, 8 or 16 bars of host time. The buffer is a fixed-capacity array
  (4,096 events) of processed events (time within the buffer, pitches, velocity, delay, length),
  before Less.
- **Liv-Mem = 0%:** the stream plays live and overwrites the buffer like a tape, so the buffer
  always holds the last N bars heard.
- **Liv-Mem > 0%:** recording stops and the buffer freezes. The live generator keeps running in
  parallel. Each live onset sounds with chance (1 − L); each buffer event sounds with chance L.
  Less then applies to whatever sounds.
- **Liv-Mem = 100%:** only the buffer plays, looped on the bar grid, identical every cycle (Less
  at 0%).
- A frozen loop keeps its notes, timing, velocities, delays and lengths whatever the mood, but
  the current Less and Delay Dry still apply as it plays (seen in Live, Phase 8: a loop recorded
  with Delay Dry *Play* lost its dry copies under a mood with *Mute*).
- Moving back to 0% resumes recording from the current position. The buffer is saved with the
  set, so a frozen pattern survives reopening.

### 3.5 Export

The Export handle shows *Export N bars* (N = 1–32, set beside it). Dragging it:

- renders a **new variation** offline: the same engine with the current mood and a fresh seed,
  N bars from a bar line, Liv-Mem treated as 0 unless *Export buffer* is chosen in the handle's
  menu (then the frozen buffer, looped to N bars);
- writes `UnzTable <mood name> <N> bars <seed>.mid` to the temp folder and hands it to the host.

As built (Phase 6): the handle is in the top bar (the Memory section has no room for it at 720
px); a click opens its menu (length 1-32, *A new variation* or *The memory, looped*). The buffer
export is the buffer exactly, as it plays at Liv-Mem 100% but without Less. The files are
`UnzTable <N> bars <seed>.mid` and `UnzTable memory <N> bars <seed>.mid` in JUCE's temp folder
for the plug-in, `$TMPDIR/UnzTable/UnzTable Exports` (`UnzTable <Mood> <N> bars <seed>.mid`; both tracks carry the name, so Live names the clip), cleared after a day. With Keys
Input on, the export plays the held notes, as the stream does.

The renderer runs on the message thread, never the audio thread. ChordChimp's `MidiFile.h` and
drag-out handle are reused.

### 3.6 Moods (presets)

A mood is every parameter plus the note pool. Factory set: about 12 moods (sparse ambient,
broken techno hats, 5-against-4 marimba, triplet trap rolls, slow ratio drift, drum-slice
shuffle on GM notes 36–51, and so on) plus Init. User moods save as XML in
`~/Music/UnzTable/Moods/`. Loading a mood leaves Play, Thru, Keys Input and the memory buffer
alone.

As built (Phase 8): a mood is the 70 parameters (71 with Re-sync in v1.1) that shape the stream, which is every one but
Play, Thru, Keys Input, Latch, Buffer Length and Liv-Mem. Buffer Length is left out because a
new length empties the buffer. Init and twelve factory moods are built in (`FactoryMoods.h`). A
user mood is `~/Music/UnzTable/Moods/<Name>.xml`, `<UnzTableMood name version>` with a `<PARAM
id value>` per parameter (plain values). Values missing from a file take their defaults,
out-of-range ones are clamped and unknown ids are ignored. A factory mood's name can't be used,
and a file cut short is refused. The list is the factory moods, then the files in name order. The
top bar's mood bar (◀ name ▶, click for the menu) marks a changed mood "Name *". The set stores
the mood's name and its loaded values (state version 3), so the star survives a reload. The moods
are not host programs: more than one program would add a program parameter to the VST3's frozen
list, changed from the audio thread. The one program takes the mood's name.

---

## 4. Parameters

Host-automatable, in this order (frozen after Phase 4, append-only afterwards):

| Group | Parameters | Count |
|---|---|---|
| Global | Play, Thru, Keys Input, Latch, Ratio | 5 |
| Time | Slot 1–8 numerator, denominator, weight | 24 |
| Pitch | Slot 1–16 note, weight | 32 |
| Bichords | Chance, Interval A, Interval B (±24 semitones), Selection | 4 |
| Process | Velocity, Var Mode, Var Amount, Less, Delay, Delay Random, Delay Dry, Length, Length Random | 9 |
| Memory | Buffer Length, Liv-Mem | 2 |
| Added in v1.1 (appended) | Re-sync (Off, 1, 2, 4, 8, 16 bars) | 1 |
| **Total** | | **77** |

Not parameters (saved in state): seed, memory buffer, export bars, export source, mood name, UI
size and skin, and (v1.1) the internal clock's tempo. Liv-Mem, Ratio and Less are smoothed per onset (they are read at each decision,
so no zipper concern).

---

## 5. Architecture

Copy ChordChimp's skeleton (as DrumChimp did), not a shared library: `.jucer`, `Tools/install.sh`,
`Tests/` harness, snapshot host app, `MidiFile.h`, export handle, `InfoView`.

```
Source/
  core/                 no JUCE; unit-tested on its own
   engine/
    Transport.h         the host transport for a block (from ChordChimp)
    Rng.h               Pcg32 + named sub-streams
    Mood.h              POD snapshot of every parameter
    WeightedPick.h      cumulative pick over ≤16 weights
    MidiEvents.h        fixed-capacity event list, sorted offs-first
    StreamClock.h       beats ↔ samples, anchor, start/stop/jump detection
    StreamGenerator.h   time, pitch (then bichord, process) draws → Onset
    NoteScheduler.h     one pending off per note, same-pitch retrigger, all-off
    StreamEngine.h      one block: transport → onsets → notes
    MemoryBuffer.h      fixed-capacity tape: record, freeze, read by position; saved as text
                        (the live/buffer choice and Less live in StreamEngine.h; the Thru
                        merge goes in the processor, Phase 4)
    OfflineRenderer.h   export: runs StreamEngine offline for N bars into a MIDI song
    midiio/MidiFile.h   (from ChordChimp)
  plugin/
    PluginProcessor.*   APVTS, state, transport, Keys Input, block loop
  ui/                   (as built in Phase 5)
    UnzTableEditor.*    layout, size and skin in state, Info View hover, 30 Hz refresh
    Sections.*          TopBar · TIME · PITCH (+ Fill) · BICHORDS · PROCESS · MEMORY (+ loop
                        with playhead and record dot) · OUTPUT trace
    Controls.*          Bindings, ParamControl, SlotRow (weight bars + n/d or note labels), Stepper
    Skin.*              dark and light skins, LookAndFeel
    InfoView.*          (as ChordChimp's)
                        ExportHandle (in Sections; from ChordChimp's)
```

**Block loop (audio thread):** read the transport → re-anchor if needed → collect Keys Input and
Thru from the incoming buffer → step the generator through every onset that falls before block end
→ push events into the `NoteScheduler` → emit all ons and offs due in this block at their sample
offsets. Onsets per block are capped (256) as a guard against absurd settings.

---

## 6. UI

One resizable window (default 860×560, minimum 720×480), dark and light skins. Five sections, as
the parameter groups (built in two rows, Time and Pitch above, the other three below: the pools'
bars and note names need the width): **Time** (8 weight bars, each labelled with its n/d, click a
label to change it; Ratio knob), **Pitch** (16 weight bars labelled with note names; Keys and
Latch toggles; Fill from scale), **Bichords** (chance, two interval steppers, A/B balance),
**Process** (velocity, less, delay, length, each with its mode toggle), **Memory** (buffer length,
the large Liv-Mem slider with the buffer's playhead, Play and Thru; the Export handle went in the
top bar). A strip along
the bottom shows the last 4 bars of output as a piano-roll trace, live notes and buffer notes in
two colours. The Info View strip explains whatever is under the pointer, as in ChordChimp.

---

## 7. Milestones

| Phase | Effort | Scope | Done when |
|---|---|---|---|
| **0. Scaffold** | ½ day | Copy ChordChimp's skeleton, rename, new IDs (`Unzt`), empty processor passes MIDI Thru | Builds; `pluginval` 10 passes; loads in Live and routes Thru via *MIDI From* |
| **1. Core stream** | 1½ days | `Rng`, `WeightedPick`, `StreamClock`, `StreamGenerator` (time + pitch), `NoteScheduler` | Distribution, determinism, ratio and block-size tests (§8) |
| **2. Bichords + Process** | 1 day | Bichords, velocity, Less, Delay, Length, retrigger rule | Each parameter's tests; stuck-note fuzz |
| **3. Memory** | 1 day | `MemoryBuffer`, the live/buffer mix (in `StreamEngine`), Liv-Mem behaviour, buffer save format | 100% loop identity; mix ratio; freeze/unfreeze; save/restore |
| **4. Plugin integration** | 1 day | APVTS (freeze the list), transport/loop handling, Keys Input + Latch, Thru, Play, state | Snapshot host tests; **parameter list frozen** |
| **5. UI** | 2 days | All sections, multisliders, piano-roll trace, skins, Info View | Snapshot images; every parameter reachable at min size |
| **6. Export** | ½ day | `OfflineRenderer`, handle, file naming, Export buffer | Export tests; drop into Live makes the clip |
| **7. Live check** | ½ day | Full check in Live 12 via the Ableton MCP bridge + computer use | §8 Live checklist passes |
| **8. Moods + v1.0** | 1 day | Factory moods, user moods, README, CHANGELOG, release zip | Tag `v1.0.0`; installed VST3 reports 1.0.0 |
| **v1.1** | 1 day | Re-sync (parameter 77) and the Standalone's internal clock (§10, questions 3 and 5) | Tests for both; pluginval 10; Re-sync seen in Live; the Standalone plays |
| *9. Later* | – | Clip writing via the LiveBridge Remote Script; Windows; CC lane | – |

About 9 working days to v1.0.

---

## 8. Testing

**Core (`Tests/run_tests.sh`, no JUCE):**

- *Distributions:* time-value, pitch, bichord interval and Less shares over 100k onsets, chi-square.
- *Bounds:* delay always in [0, Delay·gap]; length in [1%, Length]·gap and ≥ 5 ms; velocity 1–127;
  bichord notes in 0–127 or dropped.
- *Ratio:* gaps scale exactly; a ratio change mid-gap neither drops nor doubles an onset.
- *Determinism:* identical output at block sizes 32, 64, 441, 512, 2048 and across sample rates
  (in beats).
- *Memory:* at 100% consecutive cycles identical; at L the buffer share is L ± 2%; 0% → >0% → 0%
  resumes recording at the right position; the buffer round-trips through state.
- *Keys Input:* pool follows held notes, newest-of-4, latch on/off.
- *Transport:* start mid-bar anchors to the bar; loop and jump re-anchor and release notes.
- *Stuck notes:* a 1M-event fuzz of random parameters, Play/Thru/Keys toggles, loops, stops and
  block sizes ends with every note off.
- *Export:* `.mid` write/read round trip; N bars exact; two drags differ; Export buffer equals the
  buffer.

**Plugin (`Tests/run_snapshot.sh`):** the processor and editor in a console host: parameter count
and order, state round trip, editor size restore, snapshot images, malloc hook on `processBlock`,
benchmark (target < 0.2% CPU per instance).

**`Tools/install.sh --validate`:** `pluginval` strictness 10.

**In Live 12** (via the Ableton MCP bridge, `get_clip_notes` on the recorded clip):

1. UnzTable on a MIDI track; Drift on another with *MIDI From: UnzTable*; record 8 bars at
   Ratio 1, 1/16 only, Less 0, no bichords → 16 notes per bar (128 in all), every onset on the
   grid.
2. Liv-Mem 100% with a 2-bar buffer: bars 1–2 = 3–4 = 5–6 in the recorded clip.
3. Automate Liv-Mem from 0 to 100% over 8 bars; the recording settles into a repeat.
4. Keys Input from a clip on UnzTable's track: only those notes come out.
5. Export drag onto a clip slot and onto the Arrangement.
6. Save, quit, reopen: parameters, mood name and frozen buffer restored.

---

## 9. Risks

| Risk | Mitigation |
|---|---|
| Users expect it in Live's MIDI-effect slot | README and Info View explain the *MIDI From* setup; a 3-step diagram in the UI's empty state |
| Ratio ≠ 1 drifts against Live's grid and recordings look "off" | It is the feature; the re-sync option (Phase 9) for those who want bars to realign |
| Dense settings (1/32 × Ratio 0.25 × bichords × delay-dry) flood the instrument | Min-gap clamp, per-block cap, scheduler capacity with drop-oldest and a test for it |
| Parameter list changes after users save sets | Freeze at Phase 4; append only (§2, point 5) |
| Clean-room / trade dress | Own name, layout, skins and moods; no copied text or graphics; behaviour from the public parameter list only |

---

## 10. Open questions (answered 2026-12-17)

Answered after v1.0 shipped with the plan's defaults. Four keep v1.0 as it is; two (3 and 5) are
work for v1.1, built on 2026-12-18 (§3.1, §11).

1. **Name.** Keep *UnzTable* (the folder name) or choose another?
   **Answer: keep UnzTable.** It is public now: the GitHub repository and release, the bundle ID
   `com.alistairrutherford.unztable`, the moods folder and every saved set. A new name would
   break all of them, and it is UnzTable's own name, not the original's.
2. **Built-in sound.** Add a simple preview voice (pluck/sine) so UnzTable is audible on its own
   track without routing, or stay MIDI-only like ChordChimp?
   **Answer: stay MIDI-only.** The *MIDI From* routing worked in every Live check, and it lets
   the stream play any instrument, as ChordChimp and DrumChimp do. A voice would mean audio DSP
   and more parameters on the end of the frozen list, for a sound nobody would keep. The
   Standalone can send its MIDI to a synth instead (see 5).
3. **Re-sync.** Add "re-sync every N bars" for Ratio ≠ 1 in v1, or leave it for later?
   **Answer: add it in v1.1.** v1.0 doesn't have it. Away from 1x the stream drifts off the grid
   for good. Re-sync would restart the gap count at every N bars' downbeat, so the drift makes
   phrases that start on the bar. It would be parameter 77, *Re-sync*, a choice of Off, 1, 2, 4,
   8 or 16 bars (default Off, so existing sets don't change), appended to the frozen list.
   Export renders it too, because it runs the same engine.
4. **Keys Input when nothing is held** with Latch off: silence (this plan) or fall back to the
   Notes pool?
   **Answer: silence, as built.** With Latch off the keys play the stream like an arpeggiator,
   and letting go has to stop it. Falling back to the pool would play other notes the moment
   you let go. To keep notes going, turn Latch on (the default).
5. **Stopped transport.** Run the stream on an internal clock when Live is stopped (useful for
   auditioning moods), or play only with the transport (this plan)?
   **Answer: in a host, only with the transport, as built; with no transport at all, an
   internal clock (v1.1).** In Live, playing while stopped would put notes outside the
   Arrangement's time, and would break Liv-Mem's bar grid and Export's match with what plays.
   But the Standalone app has no transport, so in v1.0 it never plays (it only passes MIDI
   through with Thru). v1.1: when the host gives no position (the Standalone), run an internal
   clock in 4/4 at a tempo set in the top bar (120 bpm by default, saved in the state, not a
   parameter), started and stopped by Play. Nothing changes in Live.
6. **Buffer before Less.** The buffer stores events before Less, so Less still thins a frozen loop
   (this plan). Or store after Less, so the frozen loop is exactly what was heard?
   **Answer: before Less, as built.** With the loop frozen, Less becomes a live thinning control:
   0 % plays the whole loop, including the notes Less dropped while it was recording. Delay Dry
   works the same way at playback (seen in Live in Phase 8). Storing after Less would throw
   those notes away for good. The README says that a frozen loop plays through the current Less
   and Delay Dry.

---

## 11. Status

| Phase | Status | Notes |
|---|---|---|
| Plan | **Done (2026-12-17)** | §10 answered after v1.0: keep the name, MIDI-only, Keys silence and the buffer before Less; v1.1 to add Re-sync (parameter 77) and an internal clock when there is no transport (the Standalone) |
| 0. Scaffold | **Done (2026-12-17)** | **From ChordChimp:** `.gitignore`, `Tools/install.sh` (moods folder `~/Music/UnzTable/Moods`), `Tests/run_tests.sh`, `run_snapshot.sh`, `run_validation.sh`, `TestUtil.h`, the snapshot app's harness (malloc hook, image compare), `core/midiio/MidiFile.h` and `core/engine/Transport.h` (namespace `unztable`). **New:** `UnzTable.jucer` (VST3 + Standalone; instrument that takes and produces MIDI; plug-in code `Unzt`, manufacturer `ARut`, bundle `com.alistairrutherford.unztable`, version 0.1.0); `UnzTableProcessor` (silent stereo or mono out, no input bus; every MIDI event passes through unchanged, bypassed too; one program "Init"; state `<UnzTable version="1"/>`, ignoring empty, damaged or foreign data); `UnzTableEditor` (placeholder: name, version, transport and Thru light, the five section panels, the *MIDI From* hint; resizable 720×480 to 1800×1200, default 860×560; size not saved yet). **Tests:** `test_midifile` (round trip, garbage refused, Transport); snapshot app: 3 editor images, thru of notes/CC/pitch bend/SysEx at their sample positions, silent audio, layouts, state round trip, no allocation in 200 blocks, 64 instances. **Checks:** `Tests/run_tests.sh` all passed; `Tests/run_snapshot.sh` all passed; `Tools/install.sh --validate`: installed universal (arm64 + x86_64), ad-hoc signed, **pluginval strictness 10 PASS**. **In Live** (12.4.17, after a plug-in rescan; set `~/Music/Ableton/Projects/UnzTable Phase 0 Project`, driven through the ClaudeLiveBridge Remote Script): UnzTable listed under VST3 › Alistair Rutherford and loaded on a MIDI track (1 device parameter: Device On). The bridge can't launch clips, so the source was ChordChimp's Test pattern on a *Source* track. Chain: *Source* (ChordChimp) → UnzTable's track (*MIDI From: Source → ChordChimp*, armed, Monitor In) → *Drift* (*MIDI From: UnzTable → UnzTable*, armed, Monitor In). A 25-beat arrangement take recorded both UnzTable's input and Drift's input: **identical note for note**, 78 notes (C-major triads, one per beat, an eighth long, velocity 100), same start times, lengths and velocities. Drift sounded while recording. All meters at 0 after the stop. **Not checked:** the editor window in Live, and saving and reopening the set. |
| 1. Core stream | **Done (2026-12-17)** | **Core** (`Source/core/engine`, plain C++, no allocation): `Rng.h` (PCG32, checked against the reference sequence; `StreamRng` with one sequence per draw site: Time, Pitch, Bichord, BichordInterval, Velocity, Delay, Length, Less, LivMem), `WeightedPick.h`, `Mood.h` (8 time slots n/d + weight, Ratio clamped 0.25-4 (NaN → 1), 16 note slots, the §3.2 default mood; fixed velocity 100, channel 1 and length 100% of the gap until Phase 2; minimum gap 1/64 beat), `MidiEvents.h` (1,024-event list; at one sample, offs first), `StreamClock.h` (BlockSpan: start, samples per beat, started/stopped/jumped, the anchor bar; a beat's sample is `floor ((beat − start) · spb + 1e-6)`, so a beat lands on the same absolute sample at any block size; a jump is a ppq discontinuity beyond half the last block), `StreamGenerator.h` (one Time and one Pitch draw per onset, used or not; `setRatio` rescales the rest of the current gap; `holdUntil`), `NoteScheduler.h` (one sounding note and one pending off per channel × note; a note-on for a sounding note ends it on the same sample and drops its old off), `StreamEngine.h` (the block loop: start or jump → all notes off at sample 0 and restart from the bar at or before, drawing the onsets before the block without playing them; stop → all off; no weighted rhythmic value → hold, resuming at the next block's first sample; no weighted note → rests; ≤ 256 onsets a block; `requestReseed`, `requestReset` from any thread). The random sequences carry on over loops and restarts (the stream doesn't repeat); only a reseed starts them over. **Tests** (`Tests/test_stream.cpp`, 47 checks): PCG reference values; `below` and `weightedPick` uniform and weighted (chi-square, p > 0.01); 100,000 onsets follow the time and note weights (chi-square 2.8 at df 4, 6.8 at df 10), zero weights and off slots never play; note weights don't move the rhythm; Ratio 2 and 0.5 scale every gap; a Ratio change mid-gap rescales the rest of it, nothing lost or repeated; identical output at blocks of 32, 64, 441, 512, 1000 and 2048 at 44.1, 48 and 96 kHz, and the same beats across rates; reseed; start mid-bar (with and without the host's bar start) plays the bar's stream; stop, restart after a relocation, a 4-beat loop (4 wraps, offs first, passes differ), hold, rests, back-to-back retrigger, a tempo change; a fuzz of 40 runs × 1,500 random blocks (sizes 1-2048, rates, tempos, meters, ratios, pools, lengths, channels, stops, relocations, resets, reseeds): no event errors, nothing left sounding. **Checks:** `Tests/run_tests.sh` all passed, no warnings; `test_stream` also clean under ASan + UBSan. The headers are listed in `UnzTable.jucer` (not compiled into the plug-in until Phase 4). |
| 2. Bichords + Process | **Done (2026-12-17)** | **Mood:** Bichords (chance, intervals A and B clamped to ±24, Selection = chance of B; a second note outside 0-127 or at interval 0 is dropped), Velocity (1-127), Variation mode (Add / Subtract / Both) and amount (0-127; every whole step equally likely; clamped 1-127), Less, Delay (fraction of the gap; Random: uniform in 0..Delay; Dry: Mute / Play), Length (1-100% of the gap; Random: uniform in 1%..Length). Chances and fractions are 0-1 in the core (NaN → 0). **Generator:** one draw per onset from each of Bichord, BichordInterval, Velocity, Delay, Length and Less, used or not; a bichord shares its onset's velocity, delay and length; Less mutes an onset whole. **Engine:** onsets and delayed notes play in time order (a delayed note first, of equals), at most 256 a block; Dry Play sounds the onset and its delayed copy (same note: the copy retriggers it); a delay under a sample is no delay; notes last at least 5 ms (and a sample); after an anchor, the delayed notes of skipped onsets that fall in or after the block still play (so a mid-bar start matches the bar's stream). **Scheduler:** a queue of up to 256 pending note-ons, dropped on stop, jump and restart. **Two fixes found by the tests:** (1) at one sample, note-offs are now sorted by channel and note (a bichord's two offs came out in an order that depended on which block they fell due in, so block sizes differed); (2) each draw site's PCG state and sequence now come from SplitMix64 over the seed: PCG sequences sharing a state and differing only in increment showed a Pitch/Less correlation of about 3 standard errors (Less 50% let 12 of 41 onsets through); now every pair is within about 1 (n = 1,000,000). This changes every seed's stream. **Tests:** `Tests/FakeHost.h` (the fake host and chi-square helpers, moved out of `test_stream.cpp`; critical values to df 20); `test_stream.cpp` + a site-correlation check (36 pairs, |r| < 0.007); `Tests/test_process.cpp` (33 checks): bichord chance 29.9% at 30%, B 25.1% at 25%, intervals and edge cases, both notes on one sample with one velocity and one end; every velocity range and clamp, uniform at Both ±10 (chi-square 28.1, df 20); Less 40.0% at 40%, 100% silent with the rhythm running, only removes onsets, mutes bichords whole; Delay 50% exact, Random spread 0.2-49.4%, Dry Play doubles each onset and ends the dry note at the copy, 0% with Dry Play is plain, 100% lands on the next onset, a stop drops waiting notes; Length 50% exact, Random spread 1.8-49.4%, the 5 ms floor (240 samples at 48 kHz); no Process setting moves an onset's beat or note; identical output with everything on at blocks of 32, 441, 512 and 2048; a mid-bar start with delays; a fuzz over every parameter (40 runs × 1,500 blocks): no event errors, nothing left sounding. **Checks:** `Tests/run_tests.sh` all 88 passed, no warnings; `test_stream` and `test_process` clean under ASan + UBSan. |
| 3. Memory | **Done (2026-12-17)** | **`MemoryBuffer.h`:** up to 4,096 events (position in the loop, note, bichord note, velocity, delay, length) in position order; erasing a stretch of time wraps at the loop end; a new loop length empties it; `copyFrom` copies only the events in use; saved as text (`UZMEM 1 <length> <count>`, then a line per event, doubles to 17 digits, so it reads back exactly); `parse` refuses a bad header, version, length or count, any event out of range or NaN, and trailing data, leaving the buffer alone. A `SpinLock` the audio thread only tries (64 times) and the message thread waits on. **Mood:** Buffer Length (1, 2, 4, 8, 16 bars) and Liv-Mem. **Generator:** a Liv-Mem draw per onset; a new `Buffer` site draws twice per buffer event (sounds? Less?), so the live stream's draws never depend on the buffer. **Engine:** at Liv-Mem 0 the playhead erases the stretch it passes and writes the block's onsets in, before Less (so the buffer is the last N bars like a tape); above 0 the buffer freezes and plays on the bar grid alongside the live stream, live onsets sounding with chance 1 − L and buffer events with chance L, then Less on either; the order is delayed note, buffer event, live onset, of equals. Unfreezing resumes recording from the playhead; the rest of the loop keeps the frozen take. A new Buffer Length while recording starts the buffer afresh; frozen, the buffer loops at the shorter of its own length and Buffer Length (a shorter one plays its start, a longer one repeats it, rather than leaving silent bars). `copyMemory` / `restoreMemory` for the processor's state (Phase 4 wires them in). A block that can't have the lock doesn't play the frozen buffer, and while recording keeps its onsets (up to 256) and stretches (up to 16) for the next block that can, so contention loses nothing from a recording. Decisions on §10's open question 6: the buffer stores onsets before Less (as §3.4 says), and Less thins a frozen loop afresh each pass. **Fixes found by the tests:** (1) the scheduler now merges two note-ons for one note on one sample into one note lasting the longer: a live onset and a buffer event (or a delayed note) on the same pitch and sample used to give on, off, on, and the off went to a note that wasn't sounding (the lock test found it; a new collision fuzz finds it in under 100 blocks without the fix); (2) copies took all 4,096 slots (128 KB) under the lock; now only the events in use. **Tests:** `Tests/test_memory.cpp` (34 checks): the buffer's order, wrapping erase, capacity, length change; the text round-trip (300 random events exactly) and 15 kinds of bad input; a 1-bar buffer after 10 beats holds exactly beats 6-10's onsets, including those Less muted; at 100% frozen passes are identical note for note (also with bichords, velocity, random delays with Dry Play and random lengths, offs included) and no live onset sounds while the stream runs on; Liv-Mem 50% and 25% give each source its share (52.0 / 52.2%, 76.4 / 26.8%); Less 30% thins the frozen loop to 67.0%; freeze and unfreeze keep exactly the right stretches; Buffer Length shorter, longer and while recording; a buffer saved as text and restored into an instance with another seed plays the same loop; about 2 million copies and restores from another thread while playing, every copy whole; recording with a thread copying non-stop matches a run alone, buffer and output; the same-sample merge; identical output at blocks of 32, 64, 480 and 1000 with Liv-Mem moving; a fuzz over every parameter with Liv-Mem, Buffer Length, copies and restores (30 runs × 1,500 blocks) and a collision fuzz (20 × 1,500): no event errors, nothing left sounding. **Checks:** `Tests/run_tests.sh` all 122 passed, no warnings; every test binary clean under ASan + UBSan, and `test_memory` under TSan. |
| 4. Plugin integration | **Done (2026-12-17)** | **Parameters** (`Source/plugin/Parameters.{h,cpp}`): the 76 of §4 in its order, IDs `play`, `thru`, `keysInput`, `latch`, `ratio`, `time<n>Num/Den/Weight`, `note<n>`, `note<n>Weight`, `bichordChance`, `intervalA/B`, `bichordSelection`, `velocity`, `varMode`, `varAmount`, `less`, `delay`, `delayRandom`, `delayDry`, `length`, `lengthRandom`, `bufferLength`, `livMem` (version hint 1); defaults are the default mood; Ratio 0.25x-4x on a log scale (1x in the middle); weights 0-100 in whole steps; notes −1 (Off) to 127, named as Live does (C3 = 60); denominators and Buffer Length as choices; percentages 0-100 (0-1 in the Mood). Thru defaults to Off (the input feeds Keys Input; on, it is merged with the stream), Play and Latch to On. **Frozen:** `Tests/fixtures/parameters.txt` lists each parameter (index, ID, name, steps, default, range); the snapshot test fails on any change but an append (`--update-parameters` rewrites it, for appends only; checked: renaming one fails). `ParameterReader` reads them lock-free into a Mood each block. **Keys Input** (`core/engine/KeysInput.h`): up to 4 held notes, newest replacing the oldest; Latch keeps the pool after release, a key pressed with none held starts a new one, keys pressed together join it; Latch off: the newest 4 held, none held = silence (open question 4 as planned); all-notes-off releases the keys; slot i's weight goes to pool note i. **Processor:** parameters → Mood, the input → Keys Input, the host transport (ppq, tempo, meter, bar start, loop) → the engine, stopped when Play is off or bypassed (notes end); the output is the stream plus the input when Thru is on (bypassed: the input always passes). State version 2: `<UnzTable version="2" seed="…">` with the parameters and `<Memory>` (the buffer as text); a version 1 state gives the defaults; parameters missing from a state take their defaults; a damaged buffer or seed alone is skipped. `reseed()` / `setSeed()` for the UI. No transport (the Standalone app): nothing plays (open question 5). **Editor:** still the placeholder, now "Phase 4 engine", an Out light for notes sent and a hint that the parameters are in the host's list. **Tests:** `Tests/test_keys.cpp` (20 checks); the snapshot app (46 checks): 76 parameters matching the frozen list, defaults = default mood, texts as Live shows them, every parameter at 0 and 1 gives a mood in range; the processor's notes equal the core engine's event for event over 400 blocks of 64-2048 samples; Play off, a stopped transport and bypass end every note; Thru off consumes the input, on passes every event at its position (also merged with the stream); Keys Input plays the held notes, latched and not; state round trip (parameters, seed, buffer) saves back identically, and a restored frozen buffer plays the same notes; no allocation in 400 blocks with everything running; 3,000 blocks of random automation, stops, jumps, tempos, keys and bypass: no event errors, nothing left sounding. **Fixes:** JUCE's first value of a stepped float parameter isn't snapped (60 came out as 60.0000038), so weights became whole-number parameters; Live showed percentages as "0.0 % %" (the text's % plus the label), so the parameters have no labels (a snapshot check keeps it so; the frozen list is unchanged, labels aren't in it). **Checks:** `Tests/run_tests.sh` all 142 passed, no warnings (`test_keys` also clean under ASan + UBSan); `Tests/run_snapshot.sh` all 47 passed (new reference images for the editor's text); `Tools/install.sh --validate`: pluginval strictness 10 PASS. **Live 12.4.17:** project "UnzTable Phase 4" (UnzTable on a MIDI track; Drift with MIDI From UnzTable → UnzTable, armed, Monitor In). The first try was silent: Live still had the Phase 0 binary loaded (§2, point 8). After a restart, Live lists all 76 parameters (plus Device On) with the right texts. A 29-beat take on Drift from beat 0: 67 notes, all C minor pentatonic at velocity 100 on the default time pool's values, and the 66 that ended before the stop equal the core engine's notes at 44.1 kHz with the default seed in pitch, start and length to the sample. Buffer Length 1 bar, Liv-Mem set to 100% about 1½ bars into a take from beat 32: bars 36-56 (five passes) identical note for note, lengths included, the note across each bar line flowing into the next pass. Drift silent after stopping. Not checked in Live: the "% %" fix (needs another Live restart), the panel's Configure mode, Keys Input from a clip, save and reopen. |
| 5. UI | **Done (2026-12-17)** | **Layout** (`Source/ui`): a top bar (name, version, the stream's state with the Out light, Reseed, the skin), then TIME and PITCH in the upper row and BICHORDS, PROCESS and MEMORY in the lower (two rows rather than §6's one, so Pitch's 16 note names fit at 720 px), the OUTPUT trace, and the Info View. Resizable 720×480 to 1800×1200; the size and skin are saved in the state's `<UI>` (not parameters; opening the editor stores nothing). **Controls** (`Controls.*`): `Bindings` (every control's parameter recorded, set as host gestures); `ParamControl` (a choice is a menu, a bool a toggle, a number a bar showing the parameter's own text, or the Ratio knob; double-click resets); `SlotRow` (weight bars: click or draw across, one gesture a bar; double-click resets; Time's labels are the value as a stacked n/d, its numerator and denominator each a menu; Pitch's are note names, a menu by octave; with Keys on, slots 1-4 show the held notes and the rest dim); `Stepper` (− value +, or drag) for the intervals. **Sections** (`Sections.*`): Fill from scale (14 scales, `core/engine/Scales.h`, two octaves from Note 1, also by root, Octave up/down, Clear; C minor pentatonic from C3 is the default pool); Process in four columns (velocity with variation and mode, less, delay with random and dry, length with random); Memory with Buffer, Play, Thru, a large Liv-Mem bar in the buffer's colour and the loop (its bars, its notes, the playhead, a red dot recording and a hollow one frozen). **Trace:** the processor tags each note-on live or buffer (`MidiEvent::source`, through the scheduler and delays) and queues the notes it sends lock-free (`AbstractFifo`, 4,096) for the editor, which draws the last 4 bars by pitch, live in teal and buffer in violet; a jump back clears it. The engine publishes the memory loop's length and event count; the processor the beat, the bar length and Keys Input's held notes. **Skins:** dark and light, switched live. **Info View:** an entry for every parameter (by family: `time3Weight` → `timeWeight`), button and display; a parameter's title is its name and value now. The Export handle is Phase 6's. **Tests:** `test_keys` + 5 checks (Fill), `test_memory` + 1 (the live/buffer tag); the snapshot app (87 checks): 5 images (default, 720×480, 1200×800, light, playing with both colours); all 76 parameters bound; at 720×480, 860×560 and 1400×900 every parameter's control is inside the window, clear of the Info View, at least 10×10 px, overlapping no other, and found by the mouse at its centre (the Info View then names it); every button and display with an entry is found; drawing a weight, the steppers, Fill, Octave, Clear, Reseed; size and skin round-trip through the state, defaults without; the trace holds the last 4 bars' notes, all live while recording and all buffer at 100%; Keys Input's notes published. **Fixes:** the slider value boxes kept JUCE's default colours (the look and feel was set before the children were added); the interval steppers cut "+12 st" at 720 px. **Checks:** `Tests/run_tests.sh` all 148 passed, no warnings; `Tests/run_snapshot.sh` all 87 passed; `Tools/install.sh --validate`: pluginval strictness 10 PASS. **Not checked yet:** the editor in Live (needs a Live restart to load the new build). |
| 6. Export | **Done (2026-12-17)** | **Renderer** (`core/engine/OfflineRenderer.h`, plain C++, message thread): `renderExport (mood, request)` runs the plug-in's own `StreamEngine` from beat 0 at 48 kHz with the host's tempo and meter and a seed, in 512-sample blocks, then stops it; notes are paired per channel and pitch, converted to ticks (960 a quarter), cut at the end and kept to 1-32 bars. Live source: Liv-Mem treated as 0. Buffer source: the buffer restored into the engine, Liv-Mem 100% and Less 0, so it is the buffer looped. **`MidiFile.h`:** `lengthTicks` (the end of track at the bars exported, so Live sizes the clip to them; the reader returns it). **Processor:** `writeExport` (a fresh seed each time; the mood now with Keys Input's held notes when on, `playingMood`; the host's last tempo and meter, published each block; the memory copied under its lock; an error if it is empty), writes `$TMPDIR/UnzTable/UnzTable Exports/UnzTable [memory ]<N> bar(s) <seed>.mid` (JUCE's temp folder is named for the plug-in) and clears files over a day old. Export length and source in the state (`<Export bars="4" source="live"/>`; without it, 4 bars live). **Editor:** the Export handle in the top bar (grip, *Export N bars* or *Memory N bars*, in the live or buffer colour; drag: renders and hands the file to the host with `performExternalDragDropOfFiles`, once per drag; click: a menu with the length 1-32 and the source); its Info View title says what it exports, or why the last drag gave nothing. **Tests:** `Tests/test_export.cpp` (20 checks): 8 bars of 1/16 = 128 notes on the grid; Ratio 2 halves them; exact lengths in 4/4, 3/4, 7/8, 6/8 at 1-32 bars; an export equals the engine playing in real time with that seed, for the default mood and 40 random moods, tempos and meters (every note inside the clip, none overlapping its pitch); same seed same export, new seed new variation; Liv-Mem ignored; the buffer export is three identical passes of a 2-bar buffer, equals the buffer playing at 100% whatever Less and the seed say, and holds every buffer event; an empty buffer gives an empty clip of the bars; the .mid round trip (notes, length, tempo, meter, name). The snapshot app (102 checks, +15): the file's name, folder and bytes (the renderer's song for its seed at the host's 100 bpm and 3/4); old files cleared; each export new; Keys Input's notes only; the empty memory refused with a reason, a recorded one exported as identical passes; length and source saved, clamped, defaulted; the handle's title, its refusal and a 1-bar drag file. **Fixes:** none in the plug-in; in the tests, `File::loadFileAsData` appends to the block (each read had parsed the first file). **Checks:** `Tests/run_tests.sh` all 168 passed, no warnings; `Tests/run_snapshot.sh` all 102 passed (new reference images for the top bar); `Tools/install.sh --validate`: pluginval strictness 10 PASS. **Live 12.4.17** (after a restart; a new unsaved set: UnzTable on track 1, Drift on track 2 with MIDI From UnzTable → UnzTable, armed, Monitor In): 77 parameters (76 + Device On), percentages now "0.0 %" (Phase 4's "% %" fix confirmed); a 15.5-beat take on Drift: 35 notes, C minor pentatonic, velocity 100, as Phase 4. The plug-in window opens from the device's title bar; the Info View names what is under the mouse ("Export: 4 bars of a new variation"); the memory strip showed the take's notes. Three drags of the Export handle (driven by computer use) each wrote a new file, and each is byte for byte the renderer's song for the seed in its name at Live's 120 bpm and 4/4 (36, 40 and 43 notes, 4 bars exactly). Live didn't take a drop made of synthesized mouse events (no clip, no track). **By hand:** a drag onto Drift's first clip slot made a looping MIDI clip exactly 16 beats long (the end of track honoured), whose 35 notes equal the file's note for note (pitch, start and length to the tick, velocity 100), and the file is byte for byte the renderer's song for its seed. Live names the clip "Track 1" (the notes track has no name). **Arrangement, by hand:** a drop on Drift at bar 5 made a clip from beat 16 to 32 (16 beats, looping); its 35 notes equal the file's note for note, the last one cut at the bar line (80 ticks long). Note 1 Weight was 90 and Liv-Mem 18.6 % by then: the file is byte for byte the renderer's at Note 1 Weight 86.1–90.1 and differs from the default mood in three notes (C → D♯), so the export follows the settings as they stand, and Liv-Mem doesn't touch a new variation. Export is done in Live. |
| 7. Live check | **Done (2026-12-17)** | Live 12.4.17, 44.1 kHz, 120 bpm, UnzTable on a MIDI track, Drift on another with *MIDI From: UnzTable*, armed; takes read with `get_clip_notes` through the bridge. **1. Grid:** Ratio 1, 1/16 only, Less 0, no bichords: 128 notes in 8 bars, one on every 16th, velocity 100, all from the pool; even 16ths exactly on the grid, odd ones half a sample early (0.749977 = sample 16537 of 16537.5: the floor rule at 44.1 kHz). Pass. **2. Frozen loop:** Buffer 2 bars filled by 3 bars of play, then Liv-Mem 100 %: bars 1-2 = 3-4 = 5-6 = 7-8, pitches and onsets to 1e-4 beat, 16 a bar. Pass. **3. Liv-Mem rising:** stepped 0 → 100 % by 12.5 % a bar from a script during the take (the bridge cannot draw automation; each step landed about ½ beat late): the share of each bar taken from the frozen loop 38, 19, 44, 31, 69, 88, 88 %, then 100 % with bars 9-10 = 11-12; bar 1 (Liv-Mem 0) is the loop's first bar, as it was being recorded into it. Bars hold 12-18 notes because buffer events and live onsets are drawn apart (§3.4). Pass. **4. Keys Input:** a held D3-F♯3-A3 clip (none of them in the pool) on a track feeding UnzTable's input, Latch off: 142 notes over 35.4 beats, one on every 16th, only those three notes; the chord's re-strike at each bar (a 1-tick gap) dropped nothing. Pass (a first take mixed in the frozen loop: Live had recorded check 3's Liv-Mem steps as arrangement automation; overriding it fixed the second take). **5. Export:** see Phase 6 (a clip slot and the Arrangement). Pass. **6. Save and reopen:** in a fresh project, `UnzTable Phase 7 Check` (the test set kept check 3's automation): 22 parameters away from their defaults (Thru, Latch off, Ratio 1.32x, time and note slots, bichords, Velocity 77 Add 13, Delay 20 % random with the dry note, Length 70 % random, Buffer 2 bars), a 2-bar buffer filled and frozen at Liv-Mem 100 % with the transport stopped (so no automation), and a reference take (14 events every 2 bars: bichord pairs, delayed notes with their dry copies, velocities 80-88). Saved with Cmd-S, Live quit and reopened: all 77 parameters read back the same (five stepped ones now hold the exact step, as saved), Drift's routing and arm restored, and a new take with nothing changed plays the same 14 events in every pass, to 1e-4 beat. Pass. The mood name is Phase 8's. **Bridge notes:** `start_recording` and `start_transport` ignore `from_beat` and start where Live's insert marker is; parameter changes during arrangement recording are written as automation; `load_clip_file` only works with Session view in front. |
| 8. Moods + v1.0 | **Done (2026-12-17)**, tagged `v1.0.0` | **Core:** `FactoryMoods.h` holds Init and twelve moods: Sparse Ambient, Broken Techno Hats (GM 42/44/46), Five Against Four (Ratio 0.8), Triplet Trap Rolls (24th grid), Slow Ratio Drift (Ratio 1.06), Drum Slice Shuffle (36-51), Glass Arpeggio, Dub Stabs (Delay 50 %, Dry Play), Low Wander (≤ C3), Odd Tuplets (1/5, 1/7), Rain on Glass (Less 75 %) and Two-Note Comping (Bichord 100 %, thirds). `writeMidiFile` names track 2 as well. **Plugin:** `Parameters::isMoodParameter` / `moodValues`; `MoodLibrary` (list, load, step, save, readFile, factoryTree; user folder overridable for tests); the processor's `applyMood` (`setValueNotifyingHost` for each changed mood parameter, then `updateHostDisplay` with a program change), `currentMoodTree`, `moodEdited`, `getMoodAbout`; state version 3 adds `<Mood name><PARAM…/></Mood>`, and a state without it reads as Init. **UI:** `MoodBar` in the top bar holds ◀, the name (with a star when edited) and ▶. Its menu has the factory moods, your moods, *Save as a mood...* (overwriting a file asks first) and *Show the moods folder*. The version label hides below 816 px. The Info View shows a factory mood's own line. **Export:** `UnzTable <Mood> [memory] <N> bars <seed>.mid`. **v1.0:** version 1.0.0 (`.jucer`, snapshot defines), `CHANGELOG.md`, README *Moods* and release-zip sections, and `Tools/release.sh` (runs `install.sh --validate`, checks each bundle's version and signature, and zips the VST3, the app, README and CHANGELOG without extended attributes into `dist/UnzTable-1.0.0-macOS.zip`; both bundles verify after unzipping). **Tests:** `test_moods` (31 checks: ranges and steps, distinct, each plays only its pool and intervals and repeats, and each does what its name says); snapshot *moods* (26 checks: each factory mood loads exactly and leaves Play, Thru, Keys, Latch, Buffer Length, Liv-Mem and the buffer alone with the stream playing on; edited and stepping; saving, a refused factory name, legal file names, round trip, partial, clamped and cut-short files; the state; the mood bar at 720 px and its Info View; the export name in both tracks). The random-automation test now seeds Reseed from its own generator (it used the system's, so it varied from run to run and once fell to 98 events, under its 100). Reference images updated (mood bar, v1.0.0). **Checks:** `run_tests.sh` all passed (199); `run_snapshot.sh` all passed (128); `install.sh --validate`: installed 1.0.0, **pluginval strictness 10 PASS**. **In Live** (12.4.17, the Phase 7 check set, after a restart): the set saved by Phase 7 (state version 2) opened with all 77 parameters as before and the mood bar read *Init \** (the plug-in window shows v1.0.0). The menu listed Init and the twelve. Loading *Triplet Trap Rolls* with the loop frozen (Liv-Mem 100 %) set the pool to F♯1/A♯1 and the triplet values, and left Play, Thru, Latch, Buffer Length, Liv-Mem and the loop alone. A take was the Phase 7 loop's notes at the same onsets, lengths and velocities, but without the dry copies of the delayed notes (the new mood's Delay Dry is *Mute*; §3.4). With Liv-Mem at 0, a take held 25 notes, all hi-hats (24 × 42, 1 × 46), every one on the 24th grid. Changing Velocity through the bridge showed *Triplet Trap Rolls \**. *Save as a mood...* named *Live Check Hats* wrote the file (70 PARAMs, Velocity 64); loading Init and then *Your moods → Live Check Hats* brought back every value. **Found and fixed:** the Info View lost a factory mood's own line within a frame, because the editor's timer re-showed the hovered entry with its title but its default text. It now passes the text too, and the snapshot test runs the timer after hovering. Reinstalled, pluginval PASS, zip remade. **After the fix, a save and a restart:** the set reopened on *Live Check Hats* with no star and every parameter as saved. With *Dub Stabs* loaded, hovering on the name kept its own line in the Info View for 3 s (about 90 refreshes). A drag of the Export handle wrote `UnzTable Dub Stabs 4 bars 17810256ca4c29b1.mid`, byte-identical to `renderExport` for Dub Stabs at that seed: 46 notes in 15,360 ticks, with the name in both tracks. As in Phase 6, Live ignored the synthesized drop. **By hand:** a drop on Drift's Arrangement lane made the clip *UnzTable Dub Stabs 4 bars* (beats 32-48; before Phase 8, Live named it "Track 1"), its 36 notes the same as the file's (`11f9ee509cb7b694`), which is byte-identical to the renderer. Committed on `main` (on top of the repository's first commit, a README) and tagged `v1.0.0`; not pushed. §10's questions are unanswered, so v1.0 follows the plan's defaults. |
| v1.1 | **Done (2026-12-18), tagged `v1.1.0`** (checked in Live and the Standalone; merged in pull request #1) | **Re-sync:** `Mood::resyncBars`, `StreamGenerator::setResync` (cuts the gap that would cross the next N-bar downbeat, or end within `minGapBeats` of it; re-checked on Ratio and Re-sync changes), parameter 77 `resync` (Choice, version hint 2, appended; `parameters.txt` has 77 lines, the first 76 unchanged), a mood parameter (71), in the Time panel's header, Info View entry. **Internal clock:** `UnzTableProcessor` runs it only when the playhead gives no position and the wrapper is the Standalone; 4/4 from bar 1 on Play; `clockBpm` 40–240 in `<Clock bpm/>`; a tempo slider in the top bar only while it runs. **Tests:** `test_resync` (12 checks: drift off, every 1/2/4 bars and 3/4, exact positions, same draws, block sizes, mid-gap changes, note lengths, Export); snapshot: Re-sync parameter and moods, the clock (nothing in a host without transport, same notes as a host at 120 and 90 bpm, Play off/on from bar 1, host transport wins, tempo range and state, the top bar at 720 and 860 px), `editor-standalone.png`, and the README picture (`--readme` → `docs/screenshot.png`). pluginval 10 PASS. **Standalone** (`~/Applications/UnzTable.app`): at first it stayed *Stopped*. JUCE 8's `AudioProcessorPlayer` gives a playhead whose position has only the time in samples (no ppq, no tempo, never playing), so a position now counts as a transport only if it has a ppq; a snapshot test plays through such a playhead. After that: *Playing* at once, the tempo (120 bpm) in the top bar, notes in the trace and the buffer; Play off → *Stopped*, Play on → *Playing* again with a fresh trace. **In Live** (12.4.17, restarted with 1.1.0): the Phase 7 check set reopened with every parameter as saved, but Live listed only the 76 parameters it had saved with the set, not Re-sync (Live keeps a set's parameter list; the README says to use the plug-in window there). A new UnzTable in a new set (`UnzTable 1.1 Check`, Drift on *MIDI From: UnzTable*) lists 77, Re-sync last (Off). Takes of about 7 bars at Ratio 1.06 with the default time pool, Less 0, Length 50 %: Re-sync Off, 62 notes, a note on 1 of 8 downbeats (bar 1 only), 4 notes held over one; 1 bar, 69 notes, 8 of 8; 2 bars, 59 notes, 4 of 4 two-bar downbeats; with Re-sync on, no onset within 1/64 beat before a downbeat and no note held over one. |
