# UnzTable

A macOS VST3 MIDI generator for Ableton Live 12: an endless, always-changing stream of notes
from a *mood* (weighted rhythmic values and notes, double hits, velocity, timing and length
variation), with a memory that can freeze the stream into a loop. See [PLAN.md](PLAN.md).

**Status: Phase 4 (plug-in integration) done.** The plug-in plays the stream with Live's
transport, with its 76 parameters, Keys Input, Thru and state; the controls arrive in Phase 5.
Live's device panel lists a plug-in's parameters only up to 64, so UnzTable's opens empty: use
*Configure* to add the ones you want. After reinstalling, restart Live.

## Build and install

You need macOS, Xcode (open it once after installing), and JUCE 8.0.14:

```bash
git clone --branch 8.0.14 https://github.com/juce-framework/JUCE.git ~/Development/JUCE
```

```bash
Tools/install.sh --validate
```

This builds the VST3 and the Standalone (Release, universal), signs them ad hoc, installs them to
`~/Library/Audio/Plug-Ins/VST3/UnzTable.vst3` and `~/Applications/UnzTable.app`, and runs
`pluginval` (found on PATH or in `/Applications`). `--juce DIR` builds against JUCE somewhere
else; `--help` lists the options.

## In Live

1. *Settings → Plug-Ins*: turn on *Use VST3 Plug-In System Folders* (once), then *Rescan*.
2. Put UnzTable (*Plug-Ins → VST3 → Alistair Rutherford*) on a MIDI track.
3. On an instrument track, set *MIDI From* to that track, then *UnzTable*, and *Monitor* to *In*.

Live has no slot for third-party MIDI effects, so UnzTable loads as an instrument with a silent
audio output and sends its notes to the other track (PLAN.md §2).

## Tests

```bash
Tests/run_tests.sh
```

```bash
Tests/run_snapshot.sh
```

- `run_tests.sh`: the core tests (plain C++, no JUCE).
- `run_snapshot.sh`: the processor and editor in a console app (editor images, MIDI thru,
  layouts, state, no allocation on the audio thread). `--update` rewrites the reference images
  in `Tests/fixtures/snapshot` after a deliberate UI change.
- `run_validation.sh`: `pluginval` on the installed VST3 (`install.sh --validate` runs it).
