# UnzTable

A macOS VST3 MIDI generator for Ableton Live 12: an endless, always-changing stream of notes
from a *mood* (weighted rhythmic values and notes, double hits, velocity, timing and length
variation), with a memory that can freeze the stream into a loop. See [PLAN.md](PLAN.md).

**Version 1.0.0** ([CHANGELOG.md](CHANGELOG.md)). The plug-in plays the stream with Live's
transport. It has 76 parameters, Keys Input, Thru, moods and Export, and its window has every
control: the time and note pools as weight bars, Bichords, Process, Memory with Liv-Mem and the
loop, a trace of the last 4 bars, dark and light skins, and an Info View strip that explains
whatever is under the mouse. Live's device panel lists a plug-in's parameters only up to 64, so
UnzTable's opens empty: use the plug-in window, or *Configure* to add the ones you want.

## Moods

A mood is everything that shapes the stream: the Time pool and Ratio, the Notes pool,
Bichords and Process. Click the mood's name in the top bar for the list, or step through it with
the arrows. A star after the name means you've changed something since loading it.

- **Factory moods:** Init (the defaults) and twelve more, from *Sparse Ambient* to *Two-Note
  Comping*. Point at the name to read what the loaded one does.
- **Your moods:** *Save as a mood...* in the same menu writes `~/Music/UnzTable/Moods/<Name>.xml`.
  *Show the moods folder* opens it in the Finder, where you can rename, delete or share moods.
  Moods you copy in appear the next time you open the menu.
- **Loading a mood** leaves Play, Thru, Keys Input, Latch, Buffer Length, Liv-Mem and the memory
  alone, so a frozen loop keeps playing while you change mood. The loop keeps its notes, but it
  plays through the current Less and Delay Dry: raise Less to thin it, and set Less to 0 % to hear
  all of it.
- Export names its files and clips after the mood: *UnzTable Dub Stabs 4 bars*.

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
else; `--help` lists the options. After reinstalling, restart Live.

**From the release zip** (`UnzTable-1.0.0-macOS.zip`): copy `UnzTable.vst3` to
`~/Library/Audio/Plug-Ins/VST3/` (and `UnzTable.app` to Applications, if you want the
Standalone). The bundles are signed ad hoc, not notarized, so macOS blocks a downloaded copy until
you clear its quarantine:

```bash
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/UnzTable.vst3
```

`Tools/release.sh` builds, installs, validates and makes that zip in `dist/`.

## In Live

1. *Settings → Plug-Ins*: turn on *Use VST3 Plug-In System Folders* (once), then *Rescan*.
2. Put UnzTable (*Plug-Ins → VST3 → Alistair Rutherford*) on a MIDI track.
3. On an instrument track, set *MIDI From* to that track, then *UnzTable*, and *Monitor* to *In*.

Live has no slot for third-party MIDI effects, so UnzTable loads as an instrument with a silent
audio output and sends its notes to the other track (PLAN.md §2).

The Standalone app (`UnzTable.app`) has no transport, so in 1.0 it doesn't play the stream: it
only passes MIDI through with Thru. Version 1.1 will add an internal clock for it (PLAN.md §10).

## Tests

```bash
Tests/run_tests.sh
```

```bash
Tests/run_snapshot.sh
```

- `run_tests.sh`: the core tests (plain C++, no JUCE).
- `run_snapshot.sh`: the processor and editor in a console app (editor images, MIDI thru,
  layouts, state, no allocation on the audio thread, Export, moods). `--update` rewrites the reference images
  in `Tests/fixtures/snapshot` after a deliberate UI change.
- `run_validation.sh`: `pluginval` on the installed VST3 (`install.sh --validate` runs it).
