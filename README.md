# UnzTable

A macOS VST3 MIDI generator for Ableton Live 12: an endless, always-changing stream of notes
from a *mood* (weighted rhythmic values and notes, double hits, velocity, timing and length
variation), with a memory that can freeze the stream into a loop. See [PLAN.md](PLAN.md).

![UnzTable's window, playing the Glass Arpeggio mood: the Time and Pitch pools as weight bars, Bichords, Process, Memory with its loop, and the trace of live and memory notes](docs/screenshot.png)

**Version 1.1.0** ([CHANGELOG.md](CHANGELOG.md)). The plug-in plays the stream with Live's
transport, and the Standalone app on its own clock. It has 77 parameters, Keys Input, Thru, moods and Export, and its window has every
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

## Re-sync

With Ratio off 1x, or uneven values, the stream drifts off the bar: that's the point. *Re-sync*
(in the Time panel's header) brings it back every 1, 2, 4, 8 or 16 bars: the note that would
cross the downbeat is cut short and the next one lands on it. The notes themselves are the same as
without it. It belongs to the mood, and Export renders it too. Off by default.

In a set saved with 1.0, Live keeps the parameter list it saved (76), so Re-sync isn't in Live's
list for that UnzTable: set it in the plug-in window, where it works and is saved with the set. To
automate it, put a new UnzTable on the track (load a mood to carry the settings over).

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

The Standalone app (`UnzTable.app`) has no transport, so it plays on its own clock, in 4/4: set
the tempo in the top bar (drag it up or down, double-click for 120 bpm), and Play starts the
stream from bar 1. Pick its MIDI output in *Options → Audio/MIDI Settings*. The tempo is saved
with the app's state. In Live, the tempo control doesn't appear: the stream always follows Live's
transport.

## Tests

```bash
Tests/run_tests.sh
```

```bash
Tests/run_snapshot.sh
```

- `run_tests.sh`: the core tests (plain C++, no JUCE).
- `run_snapshot.sh`: the processor and editor in a console app (editor images, MIDI thru,
  layouts, state, no allocation on the audio thread, Export, moods, Re-sync, the Standalone's
  clock). `--update` rewrites the reference images in `Tests/fixtures/snapshot` after a deliberate
  UI change; `--readme` also copies the README's picture to `docs/screenshot.png`.
- `run_validation.sh`: `pluginval` on the installed VST3 (`install.sh --validate` runs it).
